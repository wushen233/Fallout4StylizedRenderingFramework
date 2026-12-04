#include "Render/CharacterInspector.h"
#include "Render/CharacterInspectorIdentity.h"

#include "FaceSdfCommandBuffer.h"
#include "Log.h"
#include "Render/Annotation.h"
#include "Render/Engine.h"
#include "Render/EnmsMaterialDeclaration.h"
#include "Render/PrepassTechnique.h"
#include "Render/RenderHooks.h"
#include "RenderDoc.h"
#include "Utils/F4SEUserDirectory.h"

#include "F4SE/API.h"
#include "F4SE/Interfaces.h"
#include "RE/A/Actor.h"
#include "RE/B/BSLightingShaderMaterialBase.h"
#include "RE/B/BSLightingShaderProperty.h"
#include "RE/B/BSRenderPass.h"
#include "RE/B/BSTriShape.h"
#include "RE/N/NiNode.h"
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
		constexpr unsigned kObservationLimit = 1048576;
		constexpr std::size_t kShapeLimit = 64;
		constexpr std::size_t kSubmissionLimit = 32;
		constexpr unsigned kBackgroundSubmissionLimit = 8;
		constexpr unsigned kMarkerLimit = 128;
		std::mutex g_mutex;
		std::atomic_bool g_active = false;
		RecordObservationLifetime g_lifetime;
		std::atomic_bool g_preflightPending = false;
		bool g_requestQueued = false;
		Clock::time_point g_preflightEnd;
		unsigned g_preflightLists = 0;
		std::uint64_t g_recordRevision = 0, g_preflightRevision = 0;
		Json g_preflightEvidence;
		std::string g_preflightStatus;
		unsigned g_firstReplayFrame = 0, g_lastReplayFrame = 0;
		unsigned g_observations = 0;
		unsigned g_player = 0, g_nonPlayer = 0, g_unknown = 0, g_invalid = 0, g_capacityDrops = 0;
		unsigned g_targetNameMatches = 0, g_countMismatch = 0, g_immediateTargets = 0, g_bakedTargets = 0;
		unsigned g_publishRejects = 0, g_fingerprintRejects = 0, g_addressInvalidations = 0;
		unsigned g_replayAttempts = 0, g_replayMatches = 0, g_replayFailures = 0, g_faceReplayMatches = 0;
		unsigned g_startFrame = 0, g_endFrame = 0;
		std::atomic_uint g_lockDrops = 0;
		Clock::time_point g_start, g_stop;
		const char* g_stopReason = "idle";
		std::uint64_t g_session = 0, g_captureRequest = 0;
		std::atomic_bool g_captureWindow = false;
		std::atomic_uint64_t g_watchedRecords = 0;
		CaptureReplayBudget g_captureReplayBudget{ 65536 };
		bool g_inventoryReady = false, g_inventoryAtCapture = false;
		const char* g_traceRetention = "not armed";
		Json g_validatedReplay = Json::array();
		Json g_captureResult;
		thread_local bool t_faceReplay = false;
		Json g_inventory = Json::array();
		Json g_previousTrace;
		unsigned g_inventoryFrame = 0;
		std::uint64_t g_inventoryGeneration = 0;
		bool g_refreshPending = false;
		unsigned g_inventoryRefreshes = 0;
		unsigned g_rejectTopology = 0, g_rejectRecord = 0, g_rejectInventory = 0;
		constexpr std::string_view kTargetName = "Shoes";
		constexpr unsigned kTargetTriangles = 10040;
		constexpr unsigned kTargetVertices = 5816;

		void Stop(const char* a_reason)
		{
			g_stopReason = a_reason;
			g_stop = Clock::now();
			g_active.store(false, std::memory_order_relaxed);
		}

		void Inventory(std::uint64_t a_session) noexcept
		{
			try {
				auto* player = RE::PlayerCharacter::GetSingleton();
				RE::NiPointer<RE::NiAVObject> root{ player ? player->Get3D(false) : nullptr };
				Json result = Json::array();
				unsigned remaining = 4096;
				const auto visit = [&](auto&& self, RE::NiAVObject* a_object, unsigned a_depth) -> void {
					if (!a_object || remaining == 0 || a_depth >= 64)
						return;
					--remaining;
					if (auto* geometry = netimmerse_cast<RE::BSGeometry*>(a_object)) {
						auto* property = netimmerse_cast<RE::BSLightingShaderProperty*>(geometry->properties[1].get());
						const auto* name = geometry->name.c_str();
						auto* material = property ? property->material : nullptr;
						static const RE::BSFixedString key{ "ENMS.Profile" };
						auto* extra = geometry->GetExtraData(key);
						auto* declaration = extra ? netimmerse_cast<RE::NiStringExtraData*>(extra) : nullptr;
						const auto value = declaration ? std::string_view(declaration->GetValue()) : std::string_view{};
						const auto role = enms::Resolve(value).role;
						result.push_back({ { "shape", name ? name : "" }, { "shape_instance", reinterpret_cast<std::uintptr_t>(geometry) },
							{ "property_instance", reinterpret_cast<std::uintptr_t>(property) },
							{ "material_instance", reinterpret_cast<std::uintptr_t>(material) },
							{ "renderer_geometry", reinterpret_cast<std::uintptr_t>(geometry->rendererData) },
							{ "enms_profile", value }, { "enms_role", static_cast<unsigned>(role) },
							{ "visibility", "UNKNOWN" }, { "npr_admission", "not evaluated" } });
					}
					if (auto* node = a_object->IsNode()) {
						for (const auto& child : node->children) {
							if (remaining == 0)
								break;
							self(self, child.get(), a_depth + 1);
						}
					}
				};
				visit(visit, root.get(), 0);
				std::scoped_lock lock(g_mutex);
				if (g_session == a_session) {
					g_inventory = std::move(result);
					g_inventoryReady = static_cast<bool>(root);
					const auto* state = GetGraphicsState();
					g_inventoryFrame = state ? state->frameCount : 0;
					++g_inventoryGeneration;
					g_refreshPending = false;
				}
			} catch (...) {
				// Inventory is advisory and does not stop Draw sampling.
			}
		}
		unsigned g_backgroundSubmissions = 0, g_markers = 0;
		Json g_shapes = Json::array();
		Json g_submissions = Json::array();
		std::unique_ptr<records::CommandBufferAssociationRegistry> g_registry;
		std::vector<Json> g_recordCandidates;
		std::uint64_t g_registrySession = 0;
		bool g_retainBakeTrace = false;

		InstanceIdentity ReadIdentity(const Json& a_row)
		{
			return { a_row.at("shape_instance").get<std::uint64_t>(), a_row.at("property_instance").get<std::uint64_t>(),
				a_row.at("material_instance").get<std::uint64_t>(), a_row.at("renderer_geometry").get<std::uint64_t>() };
		}
		std::string g_exportStatus;

		std::uintptr_t Identity(const void* a_pointer) noexcept
		{
			return reinterpret_cast<std::uintptr_t>(a_pointer);
		}

		bool ConsumeObservation()
		{
			if (!g_active.load(std::memory_order_relaxed))
				return false;
			if ((!g_captureWindow && g_lifetime.Expired(Clock::now())) || g_observations >= kObservationLimit) {
				Stop(g_lifetime.Expired(Clock::now()) ? "deadline" : "global safety budget");
				return false;
			}
			++g_observations;
			if (const auto* state = GetGraphicsState())
				g_endFrame = state->frameCount;
			return true;
		}
	}

	void ObservePrepass(RE::BSRenderPass* a_pass, bool a_recorded, const void* a_record) noexcept
	{
		if (!g_active.load(std::memory_order_relaxed) || !a_pass || !a_pass->geometry)
			return;
		auto* target = a_pass->geometry;
		const auto* name = target->name.c_str();
		const auto recordAddress = Identity(a_record);
		const bool watched = a_record && (g_watchedRecords.load(std::memory_order_acquire) & RecordWatchBit(recordAddress));
		if ((!name || kTargetName != name) && !watched)
			return;
		const auto* tri = target->IsTriShape();

		try {
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock) {
				++g_lockDrops;
				return;
			}
			if (!name || kTargetName != name) {
				if (g_registry && watched) {
					g_registry->Invalidate(static_cast<const std::byte*>(a_record));
					++g_addressInvalidations;
					++g_recordRevision;
				}
				return;
			}
			++g_targetNameMatches;
			const bool countMatches = tri && tri->numTriangles == kTargetTriangles && tri->numVertices == kTargetVertices;
			if (!countMatches)
				++g_countMismatch;
			if (!ConsumeObservation())
				return;
			auto* geometry = a_pass->geometry;
			auto* property = netimmerse_cast<RE::BSLightingShaderProperty*>(a_pass->GetShaderProperty());
			auto* material = property ? static_cast<RE::BSLightingShaderMaterialBase*>(property->material) : nullptr;
			auto* reference = property && material ? RE::TESObjectREFR::FindReferenceFor3D(geometry) : nullptr;
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!reference || reference != player || !property || !material) {
				if (!property || !material)
					++g_invalid;
				else if (!reference)
					++g_unknown;
				else
					++g_nonPlayer;
				if (g_registry)
					g_registry->Invalidate(static_cast<const std::byte*>(a_record));
				return;
			}

			if (++g_player > 8192) {
				Stop("player budget");
				return;
			}
			if (a_recorded)
				++g_bakedTargets;
			else
				++g_immediateTargets;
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
				if (!a_record || !g_registry || g_recordCandidates.size() >= kShapeLimit) {
					if (a_record && g_registry)
						g_registry->Invalidate(static_cast<const std::byte*>(a_record));
					return;
				}
				const auto* record = static_cast<const std::byte*>(a_record);
				if (const auto fingerprint = records::DescribeCommandRecord(record)) {
					const auto id = static_cast<std::uint16_t>(g_recordCandidates.size());
					// A unique candidate id makes an observed rebuild at the same address ambiguous.
					if (g_registry->Publish(record, *fingerprint, g_registrySession, id, id + 1u)) {
						g_watchedRecords.fetch_or(RecordWatchBit(recordAddress), std::memory_order_release);
						auto candidate = g_shapes[a_row];
						candidate["bake_frame"] = frame;
						candidate["record_generation"] = g_registrySession;
						if (g_inventoryRefreshes < 4 && !g_refreshPending) {
							if (const auto* tasks = F4SE::GetTaskInterface()) {
								g_refreshPending = true;
								++g_inventoryRefreshes;
								tasks->AddTask([session = g_session] { Inventory(session); });
							}
						}
						g_recordCandidates.push_back(std::move(candidate));
						++g_recordRevision;
						g_lifetime.Observe(Clock::now());
					} else {
						++g_publishRejects;
						++g_recordRevision;
					}
				} else {
					++g_fingerprintRejects;
				}
			};
			if (row != g_shapes.end()) {
				rememberRecord(static_cast<std::size_t>(row - g_shapes.begin()));
				(*row)["last_frame"] = frame;
				(*row)["observations"] = (*row)["observations"].get<unsigned>() + 1;
				return;
			}
			if (g_shapes.size() >= kShapeLimit) {
				++g_capacityDrops;
				return;
			}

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
				{ "runtime_geometry_type", static_cast<unsigned>(geometry->type) }, { "runtime_vertices", tri ? tri->numVertices : 0 },
				{ "runtime_triangles", tri ? tri->numTriangles : 0 }, { "runtime_counts_match_disk", countMatches },
				{ "npr_admission", test || blend ? "denied: alpha technique" : "denied: native pixel ownership unverified" } });
			rememberRecord(g_shapes.size() - 1);
		} catch (...) {
			g_active.store(false, std::memory_order_relaxed);
		}
	}

	namespace
	{
		void CheckCapturePreflight(char* const* a_records)
		{
			if (!g_preflightPending.load(std::memory_order_relaxed))
				return;
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock)
				return;
			if (++g_preflightLists > 16384 || Clock::now() >= g_preflightEnd || g_lifetime.Expired(Clock::now()) || g_lockDrops.load()) {
				g_preflightStatus = "Capture cancelled: no clean refreshed target record witnessed before preflight limit";
				g_preflightPending.store(false, std::memory_order_relaxed);
				return;
			}
			const auto* state = GetGraphicsState();
			if (!state || g_refreshPending || !g_inventoryReady || !InventoryFresh(g_inventoryFrame, state->frameCount) || !g_registry)
				return;

			std::optional<records::CommandRecordAssociation> validated;
			bool terminated = false;
			for (std::size_t i = 0; i < records::kMaxCommandBufferRecords; ++i) {
				const auto* record = reinterpret_cast<const std::byte*>(a_records[i]);
				if (!record) {
					terminated = true;
					break;
				}
				if (!(g_watchedRecords.load(std::memory_order_acquire) & RecordWatchBit(Identity(record))))
					continue;
				const auto fingerprint = records::DescribeCommandRecord(record);
				const auto match = fingerprint ? g_registry->Resolve(record, *fingerprint, g_registrySession) : std::nullopt;
				if (!match || match->profileIndex >= g_recordCandidates.size())
					continue;
				const auto identity = ReadIdentity(g_recordCandidates[match->profileIndex]);
				const bool inInventory = std::ranges::any_of(g_inventory, [&](const Json& a_row) {
					return MatchesInventory(identity, ReadIdentity(a_row));
				});
				if (!ValidateCaptureEvidence(true, inInventory, true, g_lockDrops.load()))
					continue;
				if (validated)
					return;  // The preflight selects one unambiguous observed record.
				validated = match;
			}
			if (!terminated || !validated)
				return;
			g_preflightRevision = g_recordRevision;
			g_preflightEvidence = { { "frame", state->frameCount }, { "record_generation", validated->generation },
				{ "registry_generation", g_registrySession }, { "inventory_generation", g_inventoryGeneration },
				{ "candidate_index", validated->profileIndex } };
			g_preflightStatus = "Live record verified; requesting diagnostic capture";
			g_preflightPending.store(false, std::memory_order_relaxed);
			const auto* tasks = F4SE::GetTaskInterface();
			if (!tasks) {
				g_preflightStatus = "Capture cancelled: F4SE task interface unavailable";
				return;
			}
			g_requestQueued = true;
			tasks->AddTask([session = g_session] {
				{
					std::scoped_lock taskLock(g_mutex);
					if (session != g_session || !g_requestQueued)
						return;
					const auto* state = GetGraphicsState();
					if (!state || g_lockDrops.load() || g_recordRevision != g_preflightRevision || !InventoryFresh(g_inventoryFrame, state->frameCount) ||
						!InventoryFresh(g_preflightEvidence.at("frame").get<unsigned>(), state->frameCount)) {
						g_requestQueued = false;
						g_preflightStatus = "Capture cancelled: preflight evidence became stale";
						return;
					}
				}
				auto queued = features::RenderDoc::GetSingleton()->RequestCapture({ .characterInspector = true });
				if (!queued) {
					std::scoped_lock taskLock(g_mutex);
					g_requestQueued = false;
					g_preflightStatus = queued.error().message;
				}
			});
		}
	}

	void ObserveReplayCompletion(char* const* a_records, unsigned a_draws, bool a_overflow) noexcept
	{
		if ((!g_captureWindow.load(std::memory_order_relaxed) && !g_preflightPending.load(std::memory_order_relaxed)) ||
			!g_active.load(std::memory_order_relaxed) || !a_records)
			return;
		try {
			if (!g_captureWindow.load(std::memory_order_relaxed)) {
				CheckCapturePreflight(a_records);
				return;
			}
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock) {
				++g_lockDrops;
				return;
			}
			if (!SingleRecordReplay(a_records[0] != nullptr, a_records[0] && a_records[1] == nullptr, a_draws, a_overflow)) {
				++g_rejectTopology;
				return;
			}
			if (!g_registry || g_lockDrops.load() || g_validatedReplay.size() >= kSubmissionLimit) {
				++g_rejectRecord;
				return;
			}
			const auto* record = reinterpret_cast<const std::byte*>(a_records[0]);
			const auto fingerprint = records::DescribeCommandRecord(record);
			const auto match = fingerprint ? g_registry->Resolve(record, *fingerprint, g_registrySession) : std::nullopt;
			if (!match || match->profileIndex >= g_recordCandidates.size()) {
				++g_rejectRecord;
				return;
			}
			const auto identity = ReadIdentity(g_recordCandidates[match->profileIndex]);
			if (!g_inventoryAtCapture || !std::ranges::any_of(g_inventory, [&](const Json& a_row) {
					return MatchesInventory(identity, ReadIdentity(a_row));
				})) {
				++g_rejectInventory;
				return;
			}
			const auto* state = GetGraphicsState();
			g_validatedReplay.push_back({ { "record_candidate_index", match->profileIndex }, { "record_generation", match->generation },
				{ "frame", state ? state->frameCount : 0 }, { "draw_count", a_draws } });
			++g_replayMatches;
		} catch (...) {
			g_active.store(false, std::memory_order_relaxed);
		}
	}

	void ObserveSubmission(ID3D11DeviceContext* a_context, unsigned a_frame, unsigned a_ordinal, unsigned a_elementCount, unsigned a_start, int a_baseVertex, bool a_indexed) noexcept
	{
		const bool faceProfile = std::exchange(t_faceReplay, false);
		if (!g_captureWindow.load(std::memory_order_relaxed) || !g_active.load(std::memory_order_relaxed) || !a_context)
			return;
		try {
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock) {
				++g_lockDrops;
				return;
			}
			if (g_submissions.size() >= kSubmissionLimit || !g_captureReplayBudget.Take(g_captureWindow.load(std::memory_order_relaxed)))
				return;
			++g_replayAttempts;
			if (g_replayAttempts == 1)
				g_firstReplayFrame = a_frame;
			g_lastReplayFrame = a_frame;

			const bool shoeTopology = a_indexed && a_elementCount == 3 * kTargetTriangles;
			if (!faceProfile && !shoeTopology) {
				++g_replayFailures;
				if (g_backgroundSubmissions >= kBackgroundSubmissionLimit)
					return;
				++g_backgroundSubmissions;
			} else {
				if (faceProfile)
					++g_faceReplayMatches;
				if (faceProfile && g_captureWindow && g_markers < kMarkerLimit && render::annotation::D3D11MarkersActive()) {
					++g_markers;
					render::annotation::SetMarker(std::format("F4SRF replay session {} frame {} ordinal {} face {}", g_session, a_frame, a_ordinal, faceProfile));
				}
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
			if (shoeTopology && stride == 40 && indexFormat == DXGI_FORMAT_R16_UINT && ps && g_markers < kMarkerLimit && render::annotation::D3D11MarkersActive()) {
				++g_markers;
				render::annotation::SetMarker(std::format("F4SRF Shoes index-count candidate session {} frame {} ordinal {}",
					g_session, a_frame, a_ordinal));
			}
			g_submissions.push_back({ { "frame", a_frame }, { "record_draw_ordinal", a_ordinal }, { "element_count", a_elementCount }, { "start_element", a_start }, { "base_vertex", a_baseVertex }, { "indexed", a_indexed },
				{ "shoes_index_count_candidate", shoeTopology }, { "existing_face_profile_match", faceProfile },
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

	void MarkImmediateCandidate(const void* a_rendererGeometry, unsigned a_frame, unsigned a_route) noexcept
	{
		if (!a_rendererGeometry || !g_active.load(std::memory_order_relaxed) || !render::annotation::D3D11MarkersActive())
			return;
		try {
			std::unique_lock lock(g_mutex, std::try_to_lock);
			if (!lock || !g_captureWindow || g_markers >= kMarkerLimit)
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
			if (match) {
				++g_markers;
				render::annotation::SetMarker(std::format("F4SRF player route {} session {} shape {:X} frame {}",
					a_route, g_session, match->at("shape_instance").get<std::uintptr_t>(), a_frame));
			}
		} catch (...) {
			g_active.store(false, std::memory_order_relaxed);
		}
	}

	void NoteFaceReplay(bool a_matched) noexcept
	{
		t_faceReplay = g_captureWindow.load(std::memory_order_relaxed) && g_active.load(std::memory_order_relaxed) && a_matched;
	}

	void ArmCapture(std::uint64_t request)
	{
		std::scoped_lock lock(g_mutex);
		g_shapes = Json::array();
		g_submissions = Json::array();
		const auto reason = TraceRetentionReason(request != 0, g_retainBakeTrace, g_active.load(),
			g_lifetime.Expired(Clock::now()), g_lockDrops.load(), g_recordCandidates.size());
		const bool retained = reason == TraceRetention::kRetained;
		g_traceRetention = TraceRetentionName(reason);
		if (request && g_retainBakeTrace) {
			const auto end = g_active.load() ? Clock::now() : g_stop;
			g_previousTrace = { { "trace_session_id", g_session },
				{ "trace_stop_reason", g_active.load() ? (g_lifetime.Expired(Clock::now()) ? "deadline" : "capture transfer") : g_stopReason },
				{ "trace_elapsed_ms", std::chrono::duration_cast<std::chrono::milliseconds>(end - g_start).count() },
				{ "trace_callbacks", g_observations }, { "trace_lock_drops", g_lockDrops.load() },
				{ "trace_target_matches", g_player }, { "trace_record_count", g_recordCandidates.size() },
				{ "trace_retention_rejection_reason", g_traceRetention }, { "record_candidates", g_recordCandidates },
				{ "target_inventory_generation", g_inventoryGeneration } };
		} else if (!request) {
			g_previousTrace = nullptr;
		}
		if (!retained) {
			g_registry = std::make_unique<records::CommandBufferAssociationRegistry>();
			g_recordCandidates.clear();
			g_watchedRecords.store(0, std::memory_order_release);
			++g_registrySession;
		}
		g_retainBakeTrace = !request;
		g_observations = 0;
		g_player = g_nonPlayer = g_unknown = g_invalid = g_capacityDrops = 0;
		g_replayAttempts = g_replayMatches = g_replayFailures = g_faceReplayMatches = 0;
		g_targetNameMatches = g_countMismatch = g_immediateTargets = g_bakedTargets = 0;
		g_publishRejects = g_fingerprintRejects = g_addressInvalidations = 0;
		g_captureReplayBudget.Reset();
		g_lockDrops = 0;
		g_rejectTopology = g_rejectRecord = g_rejectInventory = 0;
		g_refreshPending = false;
		g_inventoryRefreshes = 0;
		if (!retained) {
			g_inventory = Json::array();
			g_inventoryReady = false;
		}
		g_inventoryAtCapture = false;
		g_validatedReplay = Json::array();
		++g_session;
		const auto* state = GetGraphicsState();
		g_startFrame = g_endFrame = state ? state->frameCount : 0;
		g_start = Clock::now();
		g_stopReason = request ? "waiting for capture boundary" : "sampling";
		g_captureRequest = request;
		g_captureWindow = false;
		g_captureResult = nullptr;
		g_stop = g_start;
		if (const auto* tasks = F4SE::GetTaskInterface())
			tasks->AddTask([session = g_session] { Inventory(session); });
		g_backgroundSubmissions = g_markers = 0;
		if (!request) {
			g_lifetime.Arm(g_start);
			g_preflightEvidence = nullptr;
			g_preflightStatus.clear();
		}
		g_preflightPending.store(false, std::memory_order_relaxed);
		g_requestQueued = false;
		g_firstReplayFrame = g_lastReplayFrame = 0;
		g_active.store(!request, std::memory_order_relaxed);
	}

	void BeginCaptureFrame(std::uint64_t a_request) noexcept
	{
		std::scoped_lock lock(g_mutex);
		if (a_request == 0 || a_request != g_captureRequest)
			return;
		g_captureWindow = true;
		const auto* inventoryState = GetGraphicsState();
		g_inventoryAtCapture = inventoryState && g_inventoryReady && g_recordRevision == g_preflightRevision &&
		                       InventoryFresh(g_inventoryFrame, inventoryState->frameCount);
		g_start = Clock::now();
		g_stopReason = g_inventoryAtCapture ? "capturing" : "capturing without fresh target evidence";
		const auto* state = GetGraphicsState();
		g_startFrame = g_endFrame = state ? state->frameCount : 0;
		g_active.store(true, std::memory_order_relaxed);
	}

	void EndCaptureFrame(std::uint64_t a_request) noexcept
	{
		std::scoped_lock lock(g_mutex);
		if (a_request != g_captureRequest || !g_captureWindow)
			return;
		g_captureWindow = false;
		Stop("capture frame ended");
	}

	namespace
	{
		Json SnapshotReport(std::uint64_t a_request = 0)
		{
			Json shapes, submissions, stats, inventory, capture, records, validated, trace;
			unsigned observations = 0;
			{
				std::scoped_lock lock(g_mutex);
				if (a_request && a_request != g_captureRequest)
					return {};
				if (g_active.load(std::memory_order_relaxed) && !g_captureWindow && g_lifetime.Expired(Clock::now()))
					Stop("deadline");
				shapes = g_shapes;
				const auto identity = [](const Json& a_row) {
					return InstanceIdentity{ a_row.at("shape_instance").get<std::uint64_t>(), a_row.at("property_instance").get<std::uint64_t>(),
						a_row.at("material_instance").get<std::uint64_t>(), a_row.at("renderer_geometry").get<std::uint64_t>() };
				};
				{
					for (auto& row : shapes) {
						const auto observed = identity(row);
						row["inventory_snapshot_tuple_match"] = std::ranges::any_of(g_inventory, [&](const Json& a_item) {
							return MatchesInventory(observed, identity(a_item));
						});
					}
				}
				submissions = g_submissions;
				observations = g_observations;
				inventory = g_inventory;
				capture = g_captureResult;
				trace = g_previousTrace;
				if (!g_captureRequest && g_retainBakeTrace) {
					const auto end = g_active.load() ? Clock::now() : g_stop;
					trace = { { "trace_session_id", g_session }, { "trace_stop_reason", g_stopReason },
						{ "trace_elapsed_ms", std::chrono::duration_cast<std::chrono::milliseconds>(end - g_start).count() },
						{ "trace_callbacks", g_observations }, { "trace_lock_drops", g_lockDrops.load() },
						{ "trace_target_matches", g_player }, { "trace_record_count", g_recordCandidates.size() } };
				}
				records = g_recordCandidates;
				validated = g_validatedReplay;
				const auto end = g_active.load() ? Clock::now() : g_stop;
				stats = { { "session", g_session }, { "capture_request", g_captureRequest }, { "trace_retention", g_traceRetention }, { "target_inventory_generation", g_inventoryGeneration }, { "capture_session_id", g_session }, { "inventory_ready_at_capture", g_inventoryAtCapture }, { "record_candidate_count", records.size() }, { "elapsed_ms", g_session ? std::chrono::duration_cast<std::chrono::milliseconds>(end - g_start).count() : 0 },
					{ "start_frame", g_startFrame }, { "end_frame", g_endFrame }, { "first_sampled_replay_frame", g_firstReplayFrame }, { "last_sampled_replay_frame", g_lastReplayFrame }, { "capture_preflight", g_preflightEvidence }, { "preflight_status", g_preflightStatus }, { "stop_reason", g_stopReason },
					{ "total_callbacks", observations + g_replayAttempts + g_lockDrops.load() },
					{ "target_observations", observations }, { "target_name_matches", g_targetNameMatches },
					{ "target_count_mismatches", g_countMismatch }, { "target_immediate", g_immediateTargets }, { "target_bakes", g_bakedTargets },
					{ "record_fingerprint_rejects", g_fingerprintRejects }, { "record_publish_rejects", g_publishRejects },
					{ "watched_address_invalidations", g_addressInvalidations }, { "player_matches", g_player }, { "non_player_matches", g_nonPlayer },
					{ "unresolved_ownership", g_unknown }, { "invalid_property_material", g_invalid }, { "lock_contention_drops", g_lockDrops.load() },
					{ "unique_rows", shapes.size() }, { "capacity_drops", g_capacityDrops }, { "replay_attempts", g_replayAttempts },
					{ "record_candidate_matches", g_replayMatches }, { "existing_face_replay_profile_matches", g_faceReplayMatches }, { "replay_association_failures", g_replayFailures }, { "replay_topology_rejects", g_rejectTopology }, { "replay_record_rejects", g_rejectRecord }, { "replay_inventory_rejects", g_rejectInventory } };
			}
			return { { "schema", 4 }, { "trace", trace }, { "sampling", stats }, { "capture", capture }, { "player_geometry_inventory", inventory },
				{ "player_prepass", shapes }, { "command_replay_draws", submissions }, { "record_candidates", records }, { "validated_single_record_replay", validated } };
		}

		std::string WriteReport(const Json& a_report)
		{
			try {
				const auto directory = util::F4SEUserDirectory();
				if (directory.empty())
					return "F4SE user directory unavailable";
				const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
				const auto filename = std::format("F4SRF-CharacterInspector-{}.json", stamp);
				std::ofstream output(directory / filename);
				output << a_report.dump(2, ' ', false, Json::error_handler_t::replace);
				output.close();
				return output ? "Saved " + filename + " in the F4SE user directory" : "Unable to write character report";
			} catch (...) {
				return "Unable to write character report";
			}
		}
	}

	void CompleteCapture(std::uint64_t a_request, std::string_view a_error, std::string_view a_file) noexcept
	{
		try {
			{
				std::scoped_lock lock(g_mutex);
				if (!a_request || a_request != g_captureRequest)
					return;
				if (g_captureWindow || !a_error.empty())
					Stop("capture failed or interrupted");
				g_captureWindow = false;
				g_captureResult = { { "file", a_file }, { "error", a_error } };
			}
			auto report = SnapshotReport(a_request);
			if (report.is_null())
				return;
			if (const auto* tasks = F4SE::GetTaskInterface())
				tasks->AddTask([report = std::move(report)] {
					const auto status = WriteReport(report);
					log::Get("cs.character_inspector")->info("Capture {}: {}", report.at("sampling").at("capture_request").get<std::uint64_t>(), status);
					std::scoped_lock lock(g_mutex);
					g_exportStatus = status;
				});
		} catch (...) {
			// Capture evidence must never interfere with the host presenter.
		}
	}

	void DrawSettings()
	{
		if (!dmui::ui::CollapsingHeader("Runtime Character Inspector (session only)"))
			return;
		if (dmui::ui::Button("Refresh target inventory")) {
			std::scoped_lock lock(g_mutex);
			if (!g_refreshPending) {
				if (const auto* tasks = F4SE::GetTaskInterface()) {
					g_refreshPending = true;
					tasks->AddTask([session = g_session] { Inventory(session); });
				}
			}
		}
		if (dmui::ui::Button("Capture Character Frame")) {
			std::scoped_lock lock(g_mutex);
			if (g_requestQueued || g_preflightPending.load()) {
				g_preflightStatus = "Capture preflight already waiting";
			} else if (!g_retainBakeTrace || !g_active.load() || g_recordCandidates.empty() || g_lifetime.Expired(Clock::now())) {
				g_preflightStatus = "Capture refused: no live observed Shoes record";
			} else if (const auto* tasks = F4SE::GetTaskInterface()) {
				g_preflightLists = 0;
				g_preflightEnd = Clock::now() + std::chrono::seconds(10);
				g_preflightStatus = "Refreshing target inventory and waiting for live record fingerprint";
				g_refreshPending = true;
				g_preflightPending.store(true, std::memory_order_relaxed);
				tasks->AddTask([session = g_session] { Inventory(session); });
			}
		}
		if (dmui::ui::Button("Arm Shoes Trace (before load or equipment change)"))
			ArmCapture(0);
		dmui::ui::SameLine();
		if (dmui::ui::Button("Stop sampling")) {
			std::scoped_lock lock(g_mutex);
			if (g_active.load())
				Stop("manual");
			g_preflightPending.store(false, std::memory_order_relaxed);
			g_requestQueued = false;
		}

		if (HasOGReplaySlotDiagnostic()) {
			if (dmui::ui::Button("Arm / reset OG replay slot sampling (5 s)"))
				SetOGReplaySlotSampling(true);
			dmui::ui::SameLine();
			if (dmui::ui::Button("Stop OG replay slot sampling"))
				SetOGReplaySlotSampling(false);
		}
		if (dmui::ui::Button("Export character report")) {
			const auto status = WriteReport(SnapshotReport());
			std::scoped_lock lock(g_mutex);
			g_exportStatus = status;
		}
		Json shapes;
		std::string exportStatus;
		{
			std::scoped_lock lock(g_mutex);
			shapes = g_shapes;
			if (g_preflightPending.load() && Clock::now() >= g_preflightEnd) {
				g_preflightPending.store(false, std::memory_order_relaxed);
				g_preflightStatus = "Capture cancelled: live record preflight timed out";
			}
			exportStatus = g_exportStatus;
			if (!g_preflightStatus.empty())
				dmui::ui::TextWrapped("%s", g_preflightStatus.c_str());
			const bool expired = !g_captureWindow && g_active.load() && g_lifetime.Expired(Clock::now());
			if (expired)
				Stop(g_lifetime.HasObservation() ? "observed record retention expired" : "waiting for target expired");
			const auto* state = GetGraphicsState();
			const bool ready = state && g_inventoryReady && InventoryFresh(g_inventoryFrame, state->frameCount) && std::ranges::any_of(g_recordCandidates, [&](const Json& a_record) {
				return std::ranges::any_of(g_inventory, [&](const Json& a_item) { return MatchesInventory(ReadIdentity(a_record), ReadIdentity(a_item)); });
			});
			dmui::ui::TextWrapped("Trace: %s | Records: %zu | Inventory: %s",
				g_lockDrops.load() ? "incomplete (contention)" : g_retainBakeTrace && g_active.load() ? (ready ? "ready for live record preflight" : g_recordCandidates.empty() ? "waiting for Shoes bake" :
																																												  "target bake observed, refresh inventory") :
																										g_stopReason,
				g_recordCandidates.size(), g_inventoryReady ? "ready" : "unavailable");
			dmui::ui::TextWrapped("%s | Callbacks: %u | Player rows: %zu | Replay draws: %zu | Inventory: %zu",
				g_active.load() ? "Sampling" : "Stopped", g_observations, shapes.size(), g_submissions.size(), g_inventory.size());
		}
		if (!exportStatus.empty())
			dmui::ui::TextWrapped("%s", exportStatus.c_str());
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
