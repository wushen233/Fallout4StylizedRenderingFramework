#include "Render/ShaderSubclassHooks.h"
#include "RE/B/BSComputeShader.h"
#include "RE/B/BSIStream.h"
#include "Render/CharacterInspector.h"

#include "Feature.h"
#include "Log.h"
#include "PCH.h"
#include "Render/Annotation.h"
#include "Render/Engine.h"
#include "Render/FrameAnnotations.h"
#include "Render/FrameProfiler.h"
#include "Render/NativeEyeIdentity.h"
#include "Render/NativeShaderFamily.h"
#include "Render/PrepassTechnique.h"
#include "Render/RenderHooks.h"
#include "Render/ShaderInjection.h"
#include "Render/SharedData.h"
#include "Render/SkyReflectionCube.h"
#include "Telemetry/Telemetry.h"
#include "Utils/CSUtil.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <exception>
#include <format>
#include <mutex>
#include <string_view>

#include "RE/A/Actor.h"
#include "RE/B/BGSHeadPart.h"
#include "RE/B/BSDFPrePassShader.h"
#include "RE/B/BSFaceGenNiNode.h"
#include "RE/B/BSGeometry.h"
#include "RE/B/BSRenderPass.h"
#include "RE/B/BSShaderMaterial.h"
#include "RE/B/BSShaderProperty.h"
#include "RE/B/BSSkyShader.h"
#include "RE/N/NiStringExtraData.h"
#include "RE/T/TESNPC.h"

namespace cs::engine
{
	namespace
	{
		auto* L = cs::log::Get("cs.render.shadersubclass");

		std::once_flag g_installOnce;

		struct ActiveBeginTechnique
		{
			RE::BSShader* shader = nullptr;
			std::uint32_t vertexShaderId = 0;
			std::uint32_t pixelShaderId = 0;
		};

		thread_local const ActiveBeginTechnique* t_activeBeginTechnique =
			nullptr;

		struct BeginTechniqueHook
		{
			static bool thunk(
				RE::BSShader* a_shader,
				std::uint32_t a_vertexShaderId,
				std::uint32_t a_hullShaderId,
				std::uint32_t a_domainShaderId,
				std::uint32_t a_pixelShaderId)
			{
				const ActiveBeginTechnique active{
					.shader = a_shader,
					.vertexShaderId = a_vertexShaderId,
					.pixelShaderId = a_pixelShaderId
				};
				// Nested engine calls on one thread unwind to the outer technique.
				const util::ScopedValue scope{ t_activeBeginTechnique, &active };
				const bool result = func(
					a_shader,
					a_vertexShaderId,
					a_hullShaderId,
					a_domainShaderId,
					a_pixelShaderId);
				// FO4: family IDs come from the native binder, not Skyrim enum indices.
				if (result) {
					const auto* name = a_shader->GetFxpFilename();
					render::profiling::SetShaderFamily(a_shader->shaderType, name ? name : "Unknown");
					render::frame_annotations::OnTechniqueBound(a_shader, a_pixelShaderId);
				}
				return result;
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct SetShadersHook
		{
			static void thunk(
				void* a_renderer,
				RE::BSGraphics::VertexShader* a_vertex,
				RE::BSGraphics::HullShader* a_hull,
				RE::BSGraphics::DomainShader* a_domain,
				RE::BSGraphics::PixelShader* a_pixel)
			{
				if (!t_activeBeginTechnique) {
					ClearBoundShaderBinding();
					func(
						a_renderer,
						a_vertex,
						a_hull,
						a_domain,
						a_pixel);
					return;
				}
				const auto replacement =
					ResolveNativeGraphicsShaderBinding(
						t_activeBeginTechnique->shader,
						t_activeBeginTechnique->vertexShaderId,
						t_activeBeginTechnique->pixelShaderId,
						a_vertex,
						a_pixel);
				func(
					a_renderer,
					replacement.vertex,
					a_hull,
					a_domain,
					replacement.pixel);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct RunComputeShaderHook
		{
			static void thunk(
				void* a_renderer,
				RE::BSGraphics::ComputeShader* a_compute,
				std::uint32_t a_threadGroupCountX,
				std::uint32_t a_threadGroupCountY,
				std::uint32_t a_threadGroupCountZ)
			{
				func(
					a_renderer,
					ResolveNativeComputeShaderBinding(a_compute),
					a_threadGroupCountX,
					a_threadGroupCountY,
					a_threadGroupCountZ);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct ReloadStandaloneComputeHook
		{
			static std::uint32_t thunk(
				RE::BSComputeShader* a_owner,
				RE::BSIStream* a_stream)
			{
				const bool streamIsGood = a_stream && a_stream->IsGood();
				const auto result = func(a_owner, a_stream);
				const std::string_view name =
					a_owner->name ?
						a_owner->name :
						"";
				if (const auto target = ResolveStandaloneComputeTarget(name)) {
					ObserveNativeComputeOwner(
						a_owner,
						*target,
						name,
						streamIsGood);
				}
				return result;
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct ReloadFromStreamHook
		{
			static std::uint32_t thunk(
				RE::BSShader* a_shader,
				RE::BSIStream* a_stream)
			{
				const bool streamIsGood = a_stream && a_stream->IsGood();
				const auto result = func(a_shader, a_stream);
				ObserveNativeShader(a_shader, streamIsGood);
				return result;
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		constexpr std::size_t kPrepassLaneComponents = 4;
		constexpr std::size_t kPrepassBakePaths = 2;

		struct ClassifierCounts
		{
			std::atomic<std::uint64_t> classified{ 0 };
			std::atomic<std::uint64_t> flagged{ 0 };
		};

		struct RegisteredClassifier
		{
			PrepassDrawClassifier classify = nullptr;
			Feature* owner = nullptr;
		};

		// Written only during Load, before rendering, so reads need no lock.
		std::array<RegisteredClassifier, kPrepassLaneComponents> g_prepassClassifiers{};
		struct ImmediateDrawObserver
		{
			PrepassImmediateDrawCallback callback = nullptr;
			void* context = nullptr;
			Feature* owner = nullptr;
		};
		std::array<ImmediateDrawObserver, 4> g_immediateDrawObservers{};
		std::size_t g_immediateDrawObserverCount = 0;
		struct CommandBufferObserver
		{
			PrepassCommandBufferCallback callback = nullptr;
			void* context = nullptr;
			Feature* owner = nullptr;
		};
		std::array<CommandBufferObserver, 4> g_commandBufferObservers{};
		std::size_t g_commandBufferObserverCount = 0;
		bool g_prepassLaneActive = false;
		bool g_prepassEyeIdentityActive = false;
		std::once_flag g_prepassHooksOnce;
		bool g_prepassHooksInstalled = false;
		std::array<std::array<ClassifierCounts, kPrepassBakePaths>, kPrepassLaneComponents> g_classifierCounts;
		std::atomic<std::uint64_t> g_laneBaked{ 0 };
		std::atomic<std::uint64_t> g_laneUnavailable{ 0 };

		// Stock never reads the cb2 pad declared directly before material flags (constantTable byte 0x60), so it carries the lane.
		constexpr std::size_t kPrepassMaterialFlagsSlot = 0x60 - 0x58;
		constexpr std::uint64_t kLaneDiagnosticLimit = 16;
		// Landscape draws lay that register out as WetnessControl_Reflect, which stock reads.
		constexpr std::uint32_t kPrepassLandscapeBit = prepass_technique::kLandscape;
		// Context::GetConstantBuffer level of the per-geometry cb2.
		constexpr std::uint32_t kPerGeometryConstantLevel = 2;

		[[nodiscard]] constexpr bool FitsBakedPrepassLane(std::int32_t a_offset, std::uint32_t a_registers) noexcept
		{
			// The lane is a complete float4 in the native per-geometry constant group.
			return a_offset >= 0 && a_offset % kPrepassLaneComponents == 0 &&
			       static_cast<std::uint32_t>(a_offset) / kPrepassLaneComponents < a_registers;
		}

		static_assert(FitsBakedPrepassLane(4, 2));
		static_assert(!FitsBakedPrepassLane(4, 1));
		static_assert(!FitsBakedPrepassLane(5, 2));
		static_assert(!FitsBakedPrepassLane(-1, 2));
		static_assert(FitsBakedPrepassLane(0, 0x40000000U));

		struct PrepassLaneRequest
		{
			PrepassBakePath path;
			RE::BSRenderPass* pass;
			const RE::BSShader* shader;
			const RE::BSGraphics::PixelShader* pixel;
			std::uint32_t descriptor;
			std::array<float, kPrepassLaneComponents> lane;
			std::int32_t offset;     // dword offset in the pixel cb2 constants; -1 when unresolved
			std::int32_t eyeOffset;  // z word of the preceding SpecularParam2_row0
			mutable std::optional<native_eye::EyeIdentity> eyeIdentity;
			bool writeLane;
			bool writeEye;
		};

		thread_local PrepassLaneRequest* t_prepassLane = nullptr;
		thread_local RE::BSRenderPass* t_immediatePrepassPass = nullptr;
		std::once_flag g_prepassSetupHookOnce;
		bool g_prepassSetupHookInstalled = false;
		std::once_flag g_prepassCommandBufferHooksOnce;
		bool g_prepassCommandBufferHooksInstalled = false;

		[[nodiscard]] std::int32_t PrepassLaneOffset(const RE::BSGraphics::PixelShader* a_pixel) noexcept
		{
			if (!a_pixel)
				return -1;
			// Table bytes are dword offsets; 0xFF marks a constant the variant does not have.
			const auto flags = static_cast<std::uint8_t>(a_pixel->constantTable[kPrepassMaterialFlagsSlot]);
			return flags != 0xFF && flags >= 4 && flags % kPrepassLaneComponents == 0 ? flags - 4 : -1;
		}

		void CountLane(bool a_baked, std::uint32_t a_descriptor, std::int32_t a_offset) noexcept
		{
			if (a_baked) {
				g_laneBaked.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			if (g_laneUnavailable.fetch_add(1, std::memory_order_relaxed) < kLaneDiagnosticLimit)
				L->warn("Prepass lane unavailable: descriptor=0x{:08X} offset={}", a_descriptor, a_offset);
		}

		[[nodiscard]] const RE::BSGraphics::PixelShader* FindPrepassPixelShader(
			const RE::BSShader* a_shader,
			std::uint32_t a_descriptor) noexcept
		{
			RE::BSGraphics::PixelShader key;
			key.id = RE::BSDFPrePassShader::GetPixelShaderID(a_descriptor);
			auto* keyPointer = &key;
			const auto& shaders = a_shader->GetPixelShaders();
			const auto found = shaders.find(keyPointer);
			return found != shaders.end() ? *found : nullptr;
		}

		native_eye::EyeIdentity ResolvePrepassEyeIdentity(const RE::BSRenderPass* a_pass) noexcept
		{
			const auto* property = a_pass ? a_pass->GetShaderProperty() : nullptr;
			auto* material = property ? property->material : nullptr;
			const auto feature = material && material->GetType() == RE::BSShaderMaterial::Type::kLighting ?
			                         static_cast<std::uint32_t>(material->GetFeature()) :
			                         0xFFFFFFFFU;
			const bool eyeReflect = property && property->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kEyeReflect);
			unsigned count = 0;
			enms::Declaration declaration{ enms::DeclarationStatus::kInvalid };
			const auto* extras = a_pass && a_pass->geometry ? a_pass->geometry->extra : nullptr;
			if (extras) {
				static const RE::BSFixedString key{ "ENMS.Profile" };
				const RE::BSAutoReadLock lock{ extras->lock };
				for (const auto& item : extras->extra) {
					if (!item || item->name != key)
						continue;
					if (++count > 1)
						break;
					const auto* value = netimmerse_cast<RE::NiStringExtraData*>(item.get());
					if (value && value->GetValue().c_str())
						declaration = enms::Resolve(value->GetValue().c_str());
				}
			}
			return native_eye::ResolveIdentity(feature, eyeReflect, count, declaration);
		}

		const native_eye::EyeIdentity& GetPrepassEyeIdentity(const PrepassLaneRequest& a_request) noexcept
		{
			if (!a_request.eyeIdentity)
				a_request.eyeIdentity.emplace(ResolvePrepassEyeIdentity(a_request.pass));
			return *a_request.eyeIdentity;
		}

		struct SemanticRouteObservation
		{
			const void* renderer{};
			const RE::BSRenderPass* pass{};
			const void* geometry{};
			const void* property{};
			const void* material{};
			unsigned pixelId{};
			bool ambiguous{};
			std::uint32_t npcReference{};
		};

		struct SemanticRouteFrame
		{
			unsigned frame{};
			std::size_t count{};
			bool overflow{};
			std::array<SemanticRouteObservation, 8> rows{};
		};

		thread_local SemanticRouteFrame t_semanticRouteFrame;

		struct NpcEyeObservation
		{
			std::uint32_t reference{};
			unsigned firstFrame{};
			unsigned remainingLookups{};
			native_eye::ObservationBudget<std::array<std::uintptr_t, 5>, 64> rows;
			native_eye::ObservationBudget<std::array<std::uintptr_t, 4>, 32> routes;
		};

		std::mutex g_npcEyeMutex;
		NpcEyeObservation g_npcEye;
		std::atomic_bool g_npcEyeArmed{ false };

		void RememberSemanticRoute(const PrepassLaneRequest& a_request, std::uint32_t a_npcReference) noexcept
		{
			const auto& identity = GetPrepassEyeIdentity(a_request);
			const auto* pass = a_request.pass;
			const auto* geometry = pass->GetGeometry();
			if ((!a_npcReference && !identity.colorAuthorized) || !geometry || !geometry->rendererData || !a_request.pixel)
				return;
			auto& state = t_semanticRouteFrame;
			const auto frame = GetFrameCount();
			if (state.frame != frame)
				state = { .frame = frame };
			const auto* property = pass->GetShaderProperty();
			const auto* material = property ? property->material : nullptr;
			const SemanticRouteObservation row{ geometry->rendererData, pass, geometry, property, material, a_request.pixel->id, false, a_npcReference };
			for (std::size_t i = 0; i < state.count; ++i) {
				auto& old = state.rows[i];
				if (old.renderer != row.renderer)
					continue;
				old.ambiguous |= old.pass != row.pass || old.geometry != row.geometry ||
				                 old.property != row.property || old.material != row.material || old.pixelId != row.pixelId;
				return;
			}
			if (state.count == state.rows.size()) {
				state.overflow = true;
				return;
			}
			state.rows[state.count++] = row;
		}

		void ObserveNativeEyeRequest(
			const RE::BSRenderPass* a_pass, const PrepassLaneRequest& a_request,
			const void* a_record = nullptr, unsigned a_registers = 0) noexcept
		{
			static const bool enabled = [] {
				wchar_t value[2]{};
				return GetEnvironmentVariableW(L"F4SRF_OG_EYE_OBSERVE", value, 2) == 1 && value[0] == L'1';
			}();
			if ((!enabled && !g_npcEyeArmed.load(std::memory_order_relaxed)) || !g_prepassEyeIdentityActive)
				return;

			const auto* property = a_pass->GetShaderProperty();
			auto* material = property ? property->material : nullptr;
			const bool flag = property && property->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kEyeReflect);
			const auto feature = material ? static_cast<std::uint32_t>(material->GetFeature()) : 0xFFFFFFFFU;
			const auto* name = a_pass->geometry ? a_pass->geometry->name.c_str() : nullptr;
			const std::string_view shape = name ? name : "";
			const bool namedEye = shape.find("Eye") != shape.npos || shape.find("eye") != shape.npos;
			const bool namedCharacter = shape.find("Head") != shape.npos || shape.find("Hair") != shape.npos;
			const bool candidate = namedEye || flag || feature == native_eye::kMaterialFeatureEye;
			const auto frame = GetFrameCount();

			const std::array key{ reinterpret_cast<std::uintptr_t>(a_pass->geometry),
				reinterpret_cast<std::uintptr_t>(property), reinterpret_cast<std::uintptr_t>(material),
				static_cast<std::uintptr_t>(a_request.descriptor), static_cast<std::uintptr_t>(a_request.path) };
			std::uint32_t npcReference = 0;
			bool npcRow = false;
			if ((candidate || namedCharacter) && a_pass->geometry && g_npcEyeArmed.load(std::memory_order_relaxed)) {
				const std::unique_lock lock{ g_npcEyeMutex, std::try_to_lock };
				if (lock && g_npcEyeArmed.load(std::memory_order_relaxed)) {
					if (frame - g_npcEye.firstFrame >= 300 || !g_npcEye.remainingLookups) {
						g_npcEyeArmed.store(false, std::memory_order_relaxed);
					} else {
						--g_npcEye.remainingLookups;
						const auto* owner = RE::TESObjectREFR::FindReferenceFor3D(a_pass->geometry);
						if (owner && owner->GetFormID() == g_npcEye.reference) {
							npcReference = g_npcEye.reference;
							npcRow = g_npcEye.rows.Admit(key);
						}
					}
				}
			}
			static const auto firstFrame = frame;
			const bool legacy = enabled && frame - firstFrame < native_eye::kObservationFrames;
			if (a_request.path == PrepassBakePath::kImmediate && (npcReference || (legacy && candidate)))
				RememberSemanticRoute(a_request, npcReference);
			if (!npcRow && !legacy)
				return;
			static std::mutex mutex;
			static native_eye::ObservationBudget<std::array<std::uintptr_t, 5>, 64> candidates;
			static native_eye::ObservationBudget<std::array<std::uintptr_t, 5>, 32> controls;
			static native_eye::ObservationBudget<std::array<std::uintptr_t, 5>, 24> characters;
			{
				const std::scoped_lock lock{ mutex };
				if (!npcRow && !(candidate ? candidates.Admit(key) : namedCharacter ? characters.Admit(key) :
																					  controls.Admit(key)))
					return;
			}

			const auto& identity = GetPrepassEyeIdentity(a_request);
			L->info("Native Eye observe: owner_ref={:#x} frame={} path={} shape={} geometry={} pass={} property={} material={} type={} feature={:#x} flags={:#x} eye_reflect={} native_eye={} identity_source={} role={} explicit={} eye_color_identity={} descriptor={:#x} normalized_id={:#x} pixel_id={:#x} material_flags_dword={} eye_offset={} writer_admitted={} record={} pixel_registers={}",
				npcReference, frame, static_cast<unsigned>(a_request.path), shape, static_cast<const void*>(a_pass->geometry), static_cast<const void*>(a_pass), static_cast<const void*>(property),
				static_cast<const void*>(material), material ? static_cast<unsigned>(material->GetType()) : 0xFFFFFFFFU,
				feature, property ? property->flags.underlying() : 0, flag, identity.nativeEvidence, static_cast<unsigned>(identity.source),
				static_cast<unsigned>(identity.role), identity.explicitDeclaration, identity.colorAuthorized, a_request.descriptor, RE::BSDFPrePassShader::GetPixelShaderID(a_request.descriptor),
				a_request.pixel ? a_request.pixel->id : 0xFFFFFFFFU,
				a_request.pixel ? static_cast<unsigned>(static_cast<std::uint8_t>(a_request.pixel->constantTable[kPrepassMaterialFlagsSlot])) : 0xFFU,
				a_request.eyeOffset, a_request.writeEye, a_record, a_registers);
		}

		// Constants are not cleared between draws, so unused components are written 0.
		[[nodiscard]] PrepassLaneRequest MakePrepassLaneRequest(
			RE::BSShader* a_shader,
			RE::BSRenderPass* a_pass,
			PrepassBakePath a_path) noexcept
		{
			const auto* pixel = FindPrepassPixelShader(a_shader, a_pass->passEnum);
			PrepassDrawContext draw(a_pass, a_path);
			const auto offset = PrepassLaneOffset(pixel);
			// Native eye identity occupies the unused z/w words immediately before the feature lane.
			PrepassLaneRequest request{
				.path = a_path,
				.pass = a_pass,
				.shader = a_shader,
				.pixel = pixel,
				.descriptor = a_pass->passEnum,
				.lane = {},
				.offset = offset,
				.eyeOffset = offset >= 2 ? offset - 2 : -1,
				.eyeIdentity = {},
				.writeLane = g_prepassLaneActive,
				.writeEye = false  // No Stock PS layout has been certified for marker writes.
			};
			for (std::size_t component = 0; component < kPrepassLaneComponents; ++component) {
				const auto& [classifier, owner] = g_prepassClassifiers[component];
				if (!classifier)
					continue;
				if (a_path == PrepassBakePath::kImmediate && !owner->IsEnabled())
					continue;
				const bool flagged = classifier(draw);
				if (telemetry::pump::Enabled()) {
					auto& counts = g_classifierCounts[component][static_cast<std::size_t>(a_path)];
					counts.classified.fetch_add(1, std::memory_order_relaxed);
					counts.flagged.fetch_add(flagged ? 1u : 0u, std::memory_order_relaxed);
				}
				request.lane[component] = flagged ? 1.0f : 0.0f;
			}
			if (a_path == PrepassBakePath::kImmediate)
				ObserveNativeEyeRequest(a_pass, request);
			return request;
		}

		thread_local const RE::BSRenderPass* t_skyPass = nullptr;

		// A sky draw follows its SetupGeometry, so draw hooks can read the pass.
		struct SkySetupGeometryHook
		{
			static constexpr std::size_t size = 0x07;

			static void thunk(RE::BSShader* a_self, RE::BSRenderPass* a_pass)
			{
				t_skyPass = a_pass;
				// Sky techniques never write the cull selector.
				ReselectSkyReflectionCubeCull();
				func(a_self, a_pass);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		bool ObserveSemanticPassLifetime() noexcept
		{
			static const bool enabled = [] {
				wchar_t value[2]{};
				return REX::FModule::IsRuntimeOG() && GetEnvironmentVariableW(L"F4SRF_OG_EYE_OBSERVE", value, 2) == 1 && value[0] == L'1';
			}();
			return enabled;
		}

		bool EnableSemanticDynamicEye() noexcept
		{
			// Runtime capability, not a hidden launch opt-in. Actual replacement
			// still requires a live menu request and every existing draw gate.
			static const bool supported = render::IsCharacterMaterialColorSupported();
			return supported;
		}

		struct SemanticPassWitness
		{
			const RE::BSRenderPass* pass = nullptr;
			const void* renderer = nullptr;
			unsigned frame = 0;
			unsigned routes = 0;
			const void* geometry = nullptr;
			const void* property = nullptr;
			const void* material = nullptr;
			const void* nativePixel = nullptr;
			const void* context = nullptr;
			bool consumed = false;
			bool log = false;
		};

		thread_local SemanticPassWitness t_semanticPassWitness;
		std::atomic_uint g_semanticPassSamples{ 0 };

		struct PrepassRestoreGeometryHook
		{
			static constexpr std::size_t size = 0x08;

			static void thunk(RE::BSShader* a_self, RE::BSRenderPass* a_pass)
			{
				const auto witness = std::exchange(t_semanticPassWitness, {});
				if (witness.log && witness.pass && witness.frame == GetFrameCount())
					L->info("Semantic pass restore: frame={} setup_pass={} restore_pass={} routes={} match={}",
						witness.frame, static_cast<const void*>(witness.pass), static_cast<const void*>(a_pass),
						witness.routes, witness.pass == a_pass);
				func(a_self, a_pass);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Immediate draws fill cb2 inside SetupGeometry: write the lane at the map on NG/AE, at the pre-unmap flush on OG (each inlines the other).
		struct PrepassSetupGeometryHook
		{
			static constexpr std::size_t size = 0x07;

			static void thunk(
				RE::BSShader* a_self,
				RE::BSRenderPass* a_pass)
			{
				const bool nested = t_immediatePrepassPass != nullptr;
				const auto previous = std::exchange(t_semanticPassWitness, {});
				if (previous.log && previous.pass)
					L->info("Semantic pass invalidated by Setup: frame={} setup_pass={} routes={}",
						previous.frame, static_cast<const void*>(previous.pass), previous.routes);
				const util::ScopedValue passScope{ t_immediatePrepassPass, a_pass };
				character_inspector::ObservePrepass(a_pass, false);
				const auto observe = [&](bool a_begin) {
					for (std::size_t i = 0; i < g_immediateDrawObserverCount; ++i) {
						const auto& observer = g_immediateDrawObservers[i];
						if (observer.callback && observer.owner)
							observer.callback(a_pass, observer.context, a_begin);
					}
				};
				if ((!g_prepassLaneActive && !g_prepassEyeIdentityActive) || !a_pass ||
					(a_pass->passEnum & kPrepassLandscapeBit) != 0) {
					observe(true);
					struct EndObservers
					{
						decltype(observe)& callback;
						~EndObservers() { callback(false); }
					} end{ observe };
					func(a_self, a_pass);
					return;
				}
				auto request = MakePrepassLaneRequest(a_self, a_pass, PrepassBakePath::kImmediate);
				const util::ScopedValue laneScope{ t_prepassLane, &request };
				observe(true);
				struct EndObservers
				{
					decltype(observe)& callback;
					~EndObservers() { callback(false); }
				} end{ observe };
				func(a_self, a_pass);
				const bool observePass = ObserveSemanticPassLifetime() && g_semanticPassSamples.load(std::memory_order_relaxed) < 24;
				if (!nested && (observePass || (EnableSemanticDynamicEye() && render::IsEyeSemanticDrawRequested())) &&
					request.pixel && native_eye::AuthorizesImmediateColor(request.pixel->id, GetPrepassEyeIdentity(request))) {
					const auto* geometry = a_pass->GetGeometry();
					const auto* property = a_pass->GetShaderProperty();
					const auto* renderer = RE::BSGraphics::GetRendererData();
					if (geometry && geometry->rendererData && property && property->material && renderer && renderer->context) {
						const bool log = observePass && g_semanticPassSamples.fetch_add(1, std::memory_order_relaxed) < 24;
						t_semanticPassWitness = { .pass = a_pass, .renderer = geometry->rendererData, .frame = GetFrameCount(), .geometry = geometry, .property = property, .material = property->material, .nativePixel = request.pixel, .context = renderer->context, .log = log };
						if (log)
							L->info("Semantic pass setup returned: frame={} pass={} renderer={}",
								t_semanticPassWitness.frame, static_cast<const void*>(a_pass), t_semanticPassWitness.renderer);
					}
				}
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		void WriteImmediateLane(const RE::BSGraphics::ConstantGroup* a_group) noexcept
		{
			const auto* request = t_prepassLane;
			if (!request || request->path != PrepassBakePath::kImmediate)
				return;
			const bool fits = request->offset >= 0 && a_group && a_group->data;
			if (fits && request->writeLane)
				std::ranges::copy(request->lane, a_group->data + request->offset);
			if (fits && request->writeEye && request->eyeOffset >= 2) {
				a_group->data[request->eyeOffset] = GetPrepassEyeIdentity(*request).colorAuthorized ? native_eye::kMarkerZ : 0.0F;
				a_group->data[request->eyeOffset + 1] = GetPrepassEyeIdentity(*request).colorAuthorized ? native_eye::kMarkerW : 0.0F;
			}
			if (request->writeLane)
				CountLane(fits, request->descriptor, request->offset);
		}

		struct PixelConstantMapHook
		{
			static RE::BSGraphics::ConstantGroup* thunk(
				RE::BSGraphics::Renderer* a_renderer,
				RE::BSGraphics::PixelShader* a_pixel,
				std::uint32_t a_level)
			{
				auto* group = func(a_renderer, a_pixel, a_level);
				if (a_level == kPerGeometryConstantLevel && t_prepassLane && t_prepassLane->pixel == a_pixel)
					WriteImmediateLane(group);
				return group;
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		// OG unmaps both level-2 groups here after SetupGeometry fills them; that is its only caller inside the lane scope.
		struct ConstantGroupFlushHook
		{
			static void thunk(
				RE::BSGraphics::Renderer* a_renderer,
				RE::BSGraphics::ConstantGroup* a_vertex,
				RE::BSGraphics::ConstantGroup* a_pixel)
			{
				WriteImmediateLane(a_pixel);
				func(a_renderer, a_vertex, a_pixel);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		// cb2 is baked once into an immutable record, so the lane rides the constants BuildCommandBuffer copies; the scope excludes utility shaders.
		struct PrepassCreateCommandBufferHook
		{
			static std::byte* thunk(
				RE::BSShader* a_self,
				RE::BSRenderPass* a_pass)
			{
				const bool laneActive = g_prepassLaneActive || g_prepassEyeIdentityActive;
				const bool identityActive = laneActive && a_pass && (a_pass->passEnum & kPrepassLandscapeBit) == 0;
				if (!a_pass || (!identityActive && g_commandBufferObserverCount == 0))
					return func(a_self, a_pass);
				auto request = identityActive ?
				                   MakePrepassLaneRequest(a_self, a_pass, PrepassBakePath::kCommandBuffer) :
				                   PrepassLaneRequest{ .path = PrepassBakePath::kCommandBuffer, .pass = a_pass, .shader = a_self, .pixel = nullptr, .descriptor = a_pass->passEnum, .lane = {}, .offset = -1, .eyeOffset = -1, .eyeIdentity = {}, .writeLane = false, .writeEye = false };
				const util::ScopedValue scope{ t_prepassLane, &request };
				return func(a_self, a_pass);
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct BuildCommandBufferHook
		{
			static std::byte* thunk(
				RE::BSShader* a_self,
				RE::BSShader::BuildCommandBufferParam& a_param)
			{
				const auto* request = t_prepassLane;
				const bool matchingScope = request && request->path == PrepassBakePath::kCommandBuffer && request->shader == a_self;
				const auto* pass = matchingScope ? request->pass : nullptr;
				for (std::size_t i = 0; i < g_commandBufferObserverCount; ++i) {
					const auto& observer = g_commandBufferObservers[i];
					if (observer.callback && observer.owner)
						observer.callback(const_cast<RE::BSRenderPass*>(pass), nullptr, observer.context, true);
				}
				if (matchingScope && request->writeLane) {
					const bool fits = a_param.pixelConstants && FitsBakedPrepassLane(request->offset, a_param.pixelRegisters);
					if (fits)
						std::ranges::copy(request->lane, a_param.pixelConstants + request->offset);
					CountLane(fits, request->descriptor, request->offset);
				}
				if (matchingScope && request->writeEye && request->eyeOffset >= 2 && a_param.pixelConstants) {
					const bool fits = native_eye::FitsBakedMarker(request->eyeOffset, a_param.pixelRegisters);
					if (fits) {
						a_param.pixelConstants[request->eyeOffset] = GetPrepassEyeIdentity(*request).colorAuthorized ? native_eye::kMarkerZ : 0.0F;
						a_param.pixelConstants[request->eyeOffset + 1] = GetPrepassEyeIdentity(*request).colorAuthorized ? native_eye::kMarkerW : 0.0F;
					}
				}
				auto* record = func(a_self, a_param);
				if (record) {
					const void* pixel = nullptr;
					if (request && matchingScope && request->pixel &&
						native_eye::AuthorizesCommandBufferColor(request->pixel->id, GetPrepassEyeIdentity(*request)))
						pixel = request->pixel;
					UpdateCommandBufferEyeRecord(record, pixel);
				}
				if (pass)
					ObserveNativeEyeRequest(pass, *request, record, a_param.pixelRegisters);
				if (record)
					character_inspector::ObservePrepass(const_cast<RE::BSRenderPass*>(pass), true, record);
				for (std::size_t i = 0; i < g_commandBufferObserverCount; ++i) {
					const auto& observer = g_commandBufferObservers[i];
					if (observer.callback && observer.owner)
						observer.callback(const_cast<RE::BSRenderPass*>(pass), record, observer.context, false);
				}
				return record;
			}

			static inline REL::Relocation<decltype(thunk)> func;
		};

		template <class Install>
		bool TryPatch(std::string_view a_label, Install&& a_install)
		{
			try {
				a_install();
				L->info("Patched {}", a_label);
				return true;
			} catch (const std::exception& e) {
				L->error("Failed to patch {}: {}", a_label, e.what());
			} catch (...) {
				L->error("Failed to patch {}.", a_label);
			}
			return false;
		}

		bool InstallPrepassCommandBufferHooks()
		{
			std::call_once(g_prepassCommandBufferHooksOnce, [] {
				g_prepassCommandBufferHooksInstalled =
					TryPatch("BSDFPrePassShader command-buffer creator lane", [] {
						stl::detour_thunk<PrepassCreateCommandBufferHook>(RE::ID::BSDFPrePassShader::CreateCommandBuffer);
					}) &&
					TryPatch("command-buffer builder lane and observer", [] {
						stl::detour_thunk<BuildCommandBufferHook>(RE::ID::BSShader::BuildCommandBuffer);
					});
			});
			return g_prepassCommandBufferHooksInstalled;
		}

		bool InstallPrepassSetupGeometryHook()
		{
			std::call_once(g_prepassSetupHookOnce, [] {
				g_prepassSetupHookInstalled = TryPatch(
					"BSDFPrePassShader SetupGeometry",
					[] {
						stl::write_vfunc<RE::BSDFPrePassShader, PrepassSetupGeometryHook>();
						if (ObserveSemanticPassLifetime() || EnableSemanticDynamicEye())
							stl::write_vfunc<RE::BSDFPrePassShader, PrepassRestoreGeometryHook>();
						L->info("MSS Eye runtime capability: supported={} activation=menu_request environment_opt_in_required=false", EnableSemanticDynamicEye());
					});
			});
			return g_prepassSetupHookInstalled;
		}

		bool EnsurePrepassHooks()
		{
			std::call_once(g_prepassHooksOnce, [] {
				g_prepassHooksInstalled =
					InstallPrepassSetupGeometryHook() &&
					TryPatch(
						"immediate pixel constants lane",
						[] {
							if (REX::FModule::IsRuntimeOG())
								stl::detour_thunk<ConstantGroupFlushHook>(RE::ID::BSGraphics::Renderer::FlushConstantGroup);
							else
								stl::detour_thunk<PixelConstantMapHook>(RE::ID::BSGraphics::Renderer::GetShaderConstantGroupPS);
						}) &&
					InstallPrepassCommandBufferHooks();
			});
			return g_prepassHooksInstalled;
		}

	}

	const RE::BSRenderPass* MatchSemanticPassWitness(const void* a_renderer, unsigned a_frame) noexcept
	{
		const auto& witness = t_semanticPassWitness;
		return witness.frame == a_frame && witness.renderer == a_renderer ? witness.pass : nullptr;
	}

	bool SemanticDynamicEyeEnabled() noexcept
	{
		return EnableSemanticDynamicEye();
	}

	const void* ConsumeSemanticDynamicEye(const RE::BSRenderPass* a_pass, const void* a_context, const char*& a_rejection) noexcept
	{
		auto& witness = t_semanticPassWitness;
		if (!EnableSemanticDynamicEye())
			a_rejection = "Disabled";
		else if (!a_pass || !witness.pass)
			a_rejection = "PassMissing";
		else if (witness.pass != a_pass)
			a_rejection = "PassMismatch";
		else if (witness.consumed)
			a_rejection = "AlreadyConsumed";
		else if (witness.frame != GetFrameCount())
			a_rejection = "FrameMismatch";
		else if (!a_context || witness.context != a_context)
			a_rejection = "PassContextMismatch";
		else {
			witness.consumed = true;
			const auto* geometry = a_pass->GetGeometry();
			const auto* property = a_pass->GetShaderProperty();
			if (!geometry || geometry != witness.geometry)
				a_rejection = "GeometryMismatch";
			else if (!property || property != witness.property)
				a_rejection = "PropertyMismatch";
			else if (geometry->rendererData != witness.renderer)
				a_rejection = "RendererDataMismatch";
			else if (property->material != witness.material)
				a_rejection = "MaterialMismatch";
			else if (!witness.nativePixel)
				a_rejection = "NativePixelMissing";
			else
				return witness.nativePixel;
		}
		return nullptr;
	}

	bool ArmNpcEyeObservation(std::uint32_t a_reference)
	{
		if (!REX::FModule::IsRuntimeOG() || !g_prepassEyeIdentityActive)
			return false;
		auto* actor = RE::TESForm::GetFormByID<RE::Actor>(a_reference);
		auto* npc = actor ? actor->GetNPC() : nullptr;
		auto* face = actor && actor->Get3D() ? actor->GetFaceNode() : nullptr;
		if (!npc || !face)
			return false;
		const auto* root = npc->GetRootFaceNPC();
		const auto* effective = npc->UsingAlternateHeadPartList() ? npc : root;
		L->info("NPC Eye arm: owner_ref={:#x} base={:#x} root_face={:#x} headpart_owner={:#x} face_node={}",
			a_reference, npc->GetFormID(), root->GetFormID(), effective->GetFormID(), static_cast<const void*>(face));
		for (const auto* part : effective->GetHeadParts()) {
			if (part && part->type == RE::BGSHeadPart::HeadPartType::kEyes && !part->IsExtraPart())
				L->info("NPC Eye headpart: owner_ref={:#x} headpart={:#x} editor_id={}",
					a_reference, part->GetFormID(), part->formEditorID.c_str());
		}
		const std::scoped_lock lock{ g_npcEyeMutex };
		g_npcEye = { .reference = a_reference, .firstFrame = GetFrameCount(), .remainingLookups = 2048, .rows = {}, .routes = {} };
		g_npcEyeArmed.store(true, std::memory_order_relaxed);
		return true;
	}

	void ObserveSemanticRendererRoute(const void* a_renderer, unsigned a_frame, unsigned a_route) noexcept
	{
		auto& witness = t_semanticPassWitness;
		if (witness.log && MatchSemanticPassWitness(a_renderer, a_frame) && witness.routes < 2) {
			++witness.routes;
			L->info("Semantic pass route: frame={} pass={} route={} ordinal={}",
				a_frame, static_cast<const void*>(witness.pass), a_route, witness.routes);
		}
		const auto& state = t_semanticRouteFrame;
		if (!a_renderer || state.frame != a_frame || state.overflow)
			return;
		for (std::size_t i = 0; i < state.count; ++i) {
			const auto& row = state.rows[i];
			if (row.renderer != a_renderer || row.ambiguous)
				continue;
			if (row.npcReference) {
				const std::unique_lock lock{ g_npcEyeMutex, std::try_to_lock };
				if (lock && g_npcEye.reference == row.npcReference &&
					g_npcEye.routes.Admit({ reinterpret_cast<std::uintptr_t>(row.geometry),
						reinterpret_cast<std::uintptr_t>(row.material), row.pixelId, a_route }))
					L->info("NPC Eye renderer: owner_ref={:#x} frame={} route={} geometry={} pass={} pixel_id={:#x}",
						row.npcReference, a_frame, a_route, row.geometry, static_cast<const void*>(row.pass), row.pixelId);
				continue;
			}
			static std::atomic_uint samples{ 0 };
			if (samples.load(std::memory_order_relaxed) >= 24 ||
				samples.fetch_add(1, std::memory_order_relaxed) >= 24)
				return;
			L->info("Semantic renderer candidate: frame={} route={} renderer={} geometry={} pass={} property={} material={} pixel_id={:#x} setup_scope_match={} observation_only=true",
				a_frame, a_route, a_renderer, row.geometry, static_cast<const void*>(row.pass), row.property,
				row.material, row.pixelId, row.pass == GetCurrentImmediatePrepassPass());
			if (render::annotation::D3D11MarkersActive())
				render::annotation::SetMarker(std::format("F4SRF semantic route {} frame {} PS {:#x}", a_route, a_frame, row.pixelId));
			return;
		}
	}

	const RE::BSRenderPass* GetCurrentSkyPass() noexcept
	{
		return t_skyPass;
	}

	bool RegisterPrepassDrawClassifier(Feature& a_owner, PrepassLaneComponent a_component, PrepassDrawClassifier a_classifier)
	{
		const bool installed = EnsurePrepassHooks();
		auto& slot = g_prepassClassifiers[static_cast<std::size_t>(a_component)];
		if (!installed || !a_classifier || slot.classify)
			return false;
		slot = { a_classifier, &a_owner };
		g_prepassLaneActive = true;
		return true;
	}

	bool EnablePrepassEyeIdentity() noexcept
	{
		if (!EnsurePrepassHooks())
			return false;
		g_prepassEyeIdentityActive = true;
		return true;
	}

	PrepassLaneStats GetPrepassLaneStats() noexcept
	{
		return { g_laneBaked.load(std::memory_order_relaxed), g_laneUnavailable.load(std::memory_order_relaxed) };
	}

	PrepassClassifierStats GetPrepassClassifierStats(PrepassLaneComponent a_component, PrepassBakePath a_path) noexcept
	{
		const auto& counts = g_classifierCounts[static_cast<std::size_t>(a_component)][static_cast<std::size_t>(a_path)];
		return { counts.classified.load(std::memory_order_relaxed), counts.flagged.load(std::memory_order_relaxed) };
	}

	void WritePrepassLaneTelemetry(telemetry::Sink& a_sink, PrepassLaneComponent a_component, std::string_view a_flagged)
	{
		const auto records = GetPrepassClassifierStats(a_component, PrepassBakePath::kCommandBuffer);
		const auto immediate = GetPrepassClassifierStats(a_component, PrepassBakePath::kImmediate);
		const auto lanes = GetPrepassLaneStats();
		a_sink
			.Field("records", records.classified)
			.Field(std::format("{}_records", a_flagged), records.flagged)
			.Field("immediate_draws", immediate.classified)
			.Field(std::format("{}_immediate_draws", a_flagged), immediate.flagged)
			.Field("lanes_baked", lanes.baked)
			.Field("lanes_unavailable", lanes.unavailable);
	}

	RE::BSRenderPass* GetCurrentImmediatePrepassPass() noexcept
	{
		return t_immediatePrepassPass;
	}

	bool RegisterPrepassImmediateDrawCallback(Feature& a_owner, PrepassImmediateDrawCallback a_callback, void* a_context) noexcept
	{
		if (!a_callback || g_immediateDrawObserverCount == g_immediateDrawObservers.size())
			return false;
		if (std::ranges::any_of(std::span(g_immediateDrawObservers).first(g_immediateDrawObserverCount), [&](const auto& observer) {
				return observer.owner == &a_owner || observer.context == a_context;
			}))
			return false;
		// The observer and lane classifier share one once-only SetupGeometry patch.
		if (!InstallPrepassSetupGeometryHook())
			return false;
		g_immediateDrawObservers[g_immediateDrawObserverCount++] = { a_callback, a_context, &a_owner };
		return true;
	}

	bool RegisterPrepassCommandBufferCallback(Feature& a_owner, PrepassCommandBufferCallback a_callback, void* a_context) noexcept
	{
		if (!a_callback || g_commandBufferObserverCount == g_commandBufferObservers.size())
			return false;
		if (std::ranges::any_of(std::span(g_commandBufferObservers).first(g_commandBufferObserverCount), [&](const auto& observer) {
				return observer.owner == &a_owner || observer.context == a_context;
			}))
			return false;
		if (!InstallPrepassSetupGeometryHook() || !InstallPrepassCommandBufferHooks())
			return false;
		g_commandBufferObservers[g_commandBufferObserverCount++] = { a_callback, a_context, &a_owner };
		return true;
	}

	void InstallShaderSubclassHooks()
	{
		std::call_once(g_installOnce, [] {
			if (REX::FModule::IsRuntimeOG() && !EnablePrepassEyeIdentity())
				L->warn("Native eye identity transport unavailable; Generic Eye remains Native.");
			TryPatch("BSShader archive loader observer", [] {
				stl::detour_thunk<ReloadFromStreamHook>(RE::ID::BSShader::Load);
			});
			TryPatch("native graphics shader-set boundary", [] {
				stl::detour_thunk<SetShadersHook>(RE::ID::BSGraphics::Renderer::SetShaders);
			});
			TryPatch("native compute shader-run boundary", [] {
				stl::detour_thunk<RunComputeShaderHook>(RE::ID::BSGraphics::Renderer::RunComputeShader);
			});
			TryPatch("standalone compute shader observers", [] {
				stl::detour_thunk<ReloadStandaloneComputeHook>(RE::ID::BSComputeShader::LoadTechniquesFromStream);
			});
			TryPatch("BSSkyShader SetupGeometry pass", [] { stl::write_vfunc<RE::BSSkyShader, SkySetupGeometryHook>(); });
			TryPatch("BSShader native technique binder", [] {
				stl::detour_thunk<BeginTechniqueHook>(RE::ID::BSShader::BeginTechnique);
			});
		});
	}
}
