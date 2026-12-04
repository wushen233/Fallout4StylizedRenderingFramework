#include "Render/CharacterInspector.h"

#include "FaceSdfCommandBuffer.h"
#include "Render/Annotation.h"
#include "Render/Engine.h"
#include "Render/EnmsMaterialDeclaration.h"
#include "Render/PrepassTechnique.h"
#include "Utils/F4SEUserDirectory.h"

#include "RE/A/Actor.h"
#include "RE/B/BSLightingShaderMaterialBase.h"
#include "RE/B/BSLightingShaderProperty.h"
#include "RE/B/BSRenderPass.h"
#include "RE/B/BSTriShape.h"
#include "RE/N/NiStringExtraData.h"
#include "RE/P/PlayerCharacter.h"
#include "RE/T/TESObjectREFR.h"

#include <DearModdingUI/UI.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <d3d11.h>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <winrt/base.h>

namespace cs::engine::character_inspector
{
	namespace
	{
		using Json = nlohmann::json;
		namespace records = features::face_sdf;
		using Clock = std::chrono::steady_clock;
		constexpr unsigned kObservationLimit = 8192;
		constexpr std::size_t kShapeLimit = 64;
		constexpr std::size_t kSubmissionLimit = 32;
		constexpr unsigned kBackgroundSubmissionLimit = 8;
		std::mutex g_mutex;
		std::atomic_bool g_active = false;
		Clock::time_point g_deadline;
		unsigned g_observations = 0;
		unsigned g_backgroundSubmissions = 0;
		Json g_shapes = Json::array();
		Json g_submissions = Json::array();
		struct RecordEvidence
		{
			records::CommandRecordFingerprint fingerprint;
			unsigned frame;
			std::size_t row;
		};
		std::unordered_map<std::uintptr_t, std::optional<RecordEvidence>> g_recordEvidence;
		std::string g_exportStatus;

		std::uintptr_t Identity(const void* a_pointer) noexcept
		{
			return reinterpret_cast<std::uintptr_t>(a_pointer);
		}

		bool ConsumeObservation()
		{
			if (!g_active.load(std::memory_order_relaxed))
				return false;
			if (Clock::now() >= g_deadline || g_observations >= kObservationLimit) {
				g_active.store(false, std::memory_order_relaxed);
				return false;
			}
			++g_observations;
			return true;
		}
	}

	void ObservePrepass(RE::BSRenderPass* a_pass, bool a_recorded, const void* a_record) noexcept
	{
		if (!g_active.load(std::memory_order_relaxed) || !a_pass || !a_pass->geometry)
			return;
		try {
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock || !ConsumeObservation())
				return;
			auto* geometry = a_pass->geometry;
			auto* property = netimmerse_cast<RE::BSLightingShaderProperty*>(a_pass->GetShaderProperty());
			auto* material = property ? static_cast<RE::BSLightingShaderMaterialBase*>(property->material) : nullptr;
			auto* reference = property && material ? RE::TESObjectREFR::FindReferenceFor3D(geometry) : nullptr;
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!reference || reference != player || !property || !material) {
				if (const auto found = g_recordEvidence.find(Identity(a_record)); found != g_recordEvidence.end())
					found->second.reset();
				return;
			}

			const auto descriptor = a_pass->passEnum;
			const auto* graphics = GetGraphicsState();
			const unsigned frame = graphics ? graphics->frameCount : 0;
			auto row = std::ranges::find_if(g_shapes, [&](const Json& a_row) {
				return a_row["shape_instance"] == Identity(geometry) &&
				       a_row["property_instance"] == Identity(property) &&
				       a_row["material_instance"] == Identity(material) &&
				       a_row["descriptor"] == descriptor && a_row["command_recorded"] == a_recorded &&
				       a_row["renderer_geometry"] == Identity(geometry->rendererData);
			});
			const auto rememberRecord = [&](std::size_t a_row) {
				if (!a_record)
					return;
				const auto fingerprint = records::DescribeCommandRecord(static_cast<const std::byte*>(a_record));
				if (const auto found = g_recordEvidence.find(Identity(a_record)); found != g_recordEvidence.end()) {
					// Any rebuild at the same address makes this sampling window ambiguous.
					found->second.reset();
				} else if (fingerprint && g_recordEvidence.size() < kShapeLimit) {
					g_recordEvidence.emplace(Identity(a_record), RecordEvidence{ *fingerprint, frame, a_row });
				}
			};
			if (row != g_shapes.end()) {
				rememberRecord(static_cast<std::size_t>(row - g_shapes.begin()));
				(*row)["last_frame"] = frame;
				(*row)["observations"] = (*row)["observations"].get<unsigned>() + 1;
				return;
			}
			if (g_shapes.size() >= kShapeLimit)
				return;

			static const RE::BSFixedString key{ "ENMS.Profile" };
			auto* extra = geometry->GetExtraData(key);
			auto* declaration = extra ? netimmerse_cast<RE::NiStringExtraData*>(extra) : nullptr;
			const std::string_view value = declaration ? std::string_view(declaration->GetValue()) : std::string_view{};
			const auto resolution = enms::Resolve(value);
			namespace pt = prepass_technique;
			const bool test = (descriptor & pt::kAlphaTest) != 0;
			const bool blend = (descriptor & pt::kBlend) != 0;
			constexpr auto special = pt::kFace | pt::kHair | pt::kSkinTint | pt::kEye;
			const bool shortlist = !test && !blend && (descriptor & pt::kTexture) && !(descriptor & special) && geometry->rendererData;
			const char* part = (descriptor & pt::kFace)     ? "face" :
			                   (descriptor & pt::kHair)     ? "hair" :
			                   (descriptor & pt::kEye)      ? "eye" :
			                   (descriptor & pt::kSkinTint) ? "skin tint" :
			                                                  "unclassified";
			const char* name = geometry->name.c_str();
			g_shapes.push_back({ { "actor_ownership", "player" }, { "actor_instance", Identity(reference) },
				{ "actor_form_id", player->GetFormID() }, { "shape", name ? name : "" },
				{ "shape_instance", Identity(geometry) }, { "property_instance", Identity(property) },
				{ "material_instance", Identity(material) }, { "material_feature", static_cast<unsigned>(material->GetFeature()) },
				{ "last_frame", frame }, { "renderer_geometry", Identity(geometry->rendererData) }, { "vertex_descriptor", geometry->vertexDesc.desc }, { "descriptor", descriptor },
				{ "property_flags", property->flags.underlying() }, { "native_part", part },
				{ "alpha_test_descriptor", test }, { "alpha_blend_descriptor", blend }, { "plain_opaque_candidate", shortlist },
				{ "render_queue_evidence", blend ? "blend descriptor" : test ? "alpha test descriptor" :
																			   "opaque candidate" },
				{ "enms_profile", value }, { "enms_status", !extra ? "missing" : !declaration                                           ? "wrong extra data type" :
																			 resolution.status == enms::DeclarationStatus::kMatched     ? "matched" :
																			 resolution.status == enms::DeclarationStatus::kUnsupported ? "unsupported" :
																																		  "invalid" },
				{ "enms_role", static_cast<unsigned>(resolution.role) },
				{ "command_recorded", a_recorded }, { "first_record", Identity(a_record) }, { "observations", 1 },
				{ "equipment", "UNKNOWN" }, { "armor_addon", "UNKNOWN" }, { "nif_path", "UNKNOWN" }, { "bgsm_path", "UNKNOWN" },
				{ "depth_state", "UNKNOWN" }, { "gpu_pixel_ownership", "UNKNOWN" }, { "draw_count", nullptr },
				{ "npr_admission", test || blend ? "denied: alpha technique" : "denied: native pixel ownership unverified" } });
			rememberRecord(g_shapes.size() - 1);
		} catch (...) {
			g_active.store(false, std::memory_order_relaxed);
		}
	}

	void ObserveSubmission(ID3D11DeviceContext* a_context, unsigned a_frame, unsigned a_ordinal, char* const* a_records) noexcept
	{
		if (!g_active.load(std::memory_order_relaxed) || !a_context)
			return;
		try {
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock || g_submissions.size() >= kSubmissionLimit || !ConsumeObservation())
				return;
			Json candidate = nullptr;
			if (a_records && a_ordinal > 0 && a_ordinal <= kSubmissionLimit) {
				for (unsigned i = 0; i < a_ordinal; ++i) {
					const auto* record = reinterpret_cast<const std::byte*>(a_records[i]);
					const auto fingerprint = records::DescribeCommandRecord(record);
					if (!fingerprint)
						break;
					if (i + 1 != a_ordinal)
						continue;
					const auto found = g_recordEvidence.find(Identity(record));
					if (found != g_recordEvidence.end() && found->second && found->second->frame == a_frame &&
						found->second->fingerprint == *fingerprint)
						candidate = found->second->row;
				}
			}
			if (candidate.is_null()) {
				if (g_backgroundSubmissions >= kBackgroundSubmissionLimit)
					return;
				++g_backgroundSubmissions;
			}
			winrt::com_ptr<ID3D11VertexShader> vs;
			winrt::com_ptr<ID3D11PixelShader> ps;
			winrt::com_ptr<ID3D11RenderTargetView> rt;
			winrt::com_ptr<ID3D11DepthStencilView> dsv;
			winrt::com_ptr<ID3D11DepthStencilState> depth;
			winrt::com_ptr<ID3D11RasterizerState> raster;
			winrt::com_ptr<ID3D11BlendState> blend;
			winrt::com_ptr<ID3D11Buffer> vertex, index;
			winrt::com_ptr<ID3D11InputLayout> layout;
			UINT stencilRef = 0, sampleMask = 0, stride = 0, vertexOffset = 0, indexOffset = 0;
			float blendFactor[4]{};
			DXGI_FORMAT indexFormat = DXGI_FORMAT_UNKNOWN;
			a_context->VSGetShader(vs.put(), nullptr, nullptr);
			a_context->PSGetShader(ps.put(), nullptr, nullptr);
			a_context->OMGetRenderTargets(1, rt.put(), dsv.put());
			a_context->OMGetDepthStencilState(depth.put(), &stencilRef);
			a_context->RSGetState(raster.put());
			a_context->OMGetBlendState(blend.put(), blendFactor, &sampleMask);
			a_context->IAGetInputLayout(layout.put());
			a_context->IAGetVertexBuffers(0, 1, vertex.put(), &stride, &vertexOffset);
			a_context->IAGetIndexBuffer(index.put(), &indexFormat, &indexOffset);
			D3D11_DEPTH_STENCIL_DESC depthDesc{};
			if (depth)
				depth->GetDesc(&depthDesc);
			else {
				depthDesc.DepthEnable = TRUE;
				depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
			}
			g_submissions.push_back({ { "frame", a_frame }, { "record_draw_ordinal", a_ordinal }, { "same_frame_record_candidate_row", candidate },
				{ "vs", Identity(vs.get()) }, { "ps", Identity(ps.get()) }, { "rtv0", Identity(rt.get()) },
				{ "dsv", Identity(dsv.get()) }, { "depth_state", Identity(depth.get()) },
				{ "depth_test", depthDesc.DepthEnable != FALSE }, { "depth_write_mask", depthDesc.DepthWriteMask },
				{ "stencil_enabled", depthDesc.StencilEnable != FALSE }, { "stencil_ref", stencilRef },
				{ "raster_state", Identity(raster.get()) }, { "blend_state", Identity(blend.get()) }, { "sample_mask", sampleMask },
				{ "input_layout", Identity(layout.get()) }, { "vertex_buffer_0", Identity(vertex.get()) },
				{ "vertex_stride", stride }, { "vertex_offset", vertexOffset }, { "index_buffer", Identity(index.get()) },
				{ "index_format", indexFormat }, { "index_offset", indexOffset } });
		} catch (...) {
			g_active.store(false, std::memory_order_relaxed);
		}
	}

	void MarkImmediateCandidate(const void* a_rendererGeometry, unsigned a_frame) noexcept
	{
		if (!a_rendererGeometry || !g_active.load(std::memory_order_relaxed) || !render::annotation::EventsConsumed())
			return;
		try {
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock || Clock::now() >= g_deadline)
				return;
			const Json* match = nullptr;
			for (const auto& row : g_shapes) {
				if (row["renderer_geometry"] != Identity(a_rendererGeometry) || row["last_frame"] != a_frame ||
					row["command_recorded"].get<bool>())
					continue;
				if (match)
					return;
				match = &row;
			}
			if (match)
				render::annotation::SetMarker(std::format("F4SRF player TriShape candidate {:X} frame {}",
					match->at("shape_instance").get<std::uintptr_t>(), a_frame));
		} catch (...) {
			g_active.store(false, std::memory_order_relaxed);
		}
	}

	void DrawSettings()
	{
		if (!dmui::ui::CollapsingHeader("Runtime Character Inspector (session only)"))
			return;
		if (dmui::ui::Button("Sample player prepass")) {
			std::scoped_lock lock(g_mutex);
			g_shapes = Json::array();
			g_submissions = Json::array();
			g_recordEvidence.clear();
			g_observations = 0;
			g_backgroundSubmissions = 0;
			g_deadline = Clock::now() + std::chrono::seconds(10);
			g_active.store(true, std::memory_order_relaxed);
		}
		dmui::ui::SameLine();
		if (dmui::ui::Button("Stop sampling"))
			g_active.store(false, std::memory_order_relaxed);

		const bool exportRequested = dmui::ui::Button("Export character report");
		Json shapes, submissions;
		unsigned observations = 0;
		{
			std::scoped_lock lock(g_mutex);
			if (g_active.load(std::memory_order_relaxed) && Clock::now() >= g_deadline)
				g_active.store(false, std::memory_order_relaxed);
			shapes = g_shapes;
			submissions = g_submissions;
			observations = g_observations;
		}
		dmui::ui::TextWrapped("%s | Observations: %u | Player rows: %zu | Replay draws: %zu",
			g_active.load(std::memory_order_relaxed) ? "Sampling" : "Stopped", observations, shapes.size(), submissions.size());
		if (exportRequested) {
			try {
				const auto directory = util::F4SEUserDirectory();
				if (directory.empty()) {
					g_exportStatus = "F4SE user directory unavailable";
					return;
				}
				const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
				const auto filename = std::format("F4SRF-CharacterInspector-{}.json", stamp);
				const auto file = directory / filename;
				const Json report{
					{ "schema", 1 }, { "prepass_observations", observations }, { "player_prepass", shapes },
					{ "command_replay_draws", submissions }
				};
				std::ofstream output(file);
				output << report.dump(2, ' ', false, Json::error_handler_t::replace);
				output.close();
				g_exportStatus = output ? "Saved " + filename + " in the F4SE user directory" : "Unable to write character report";
			} catch (...) {
				g_exportStatus = "Unable to write character report";
			}
		}
		if (!g_exportStatus.empty())
			dmui::ui::TextWrapped("%s", g_exportStatus.c_str());
		for (const auto& row : shapes) {
			dmui::ui::TextWrapped("%s | %s | ENMS %s | %s",
				row["shape"].get_ref<const std::string&>().c_str(), row["render_queue_evidence"].get_ref<const std::string&>().c_str(),
				row["enms_status"].get_ref<const std::string&>().c_str(), row["npr_admission"].get_ref<const std::string&>().c_str());
			dmui::ui::TextWrapped("Player %08X | Native part: %s | %s | Descriptor %08X | %u observations",
				row["actor_form_id"].get<unsigned>(), row["native_part"].get_ref<const std::string&>().c_str(),
				row["command_recorded"].get<bool>() ? "Command recording" : "Immediate setup",
				row["descriptor"].get<unsigned>(), row["observations"].get<unsigned>());
		}
	}
}
