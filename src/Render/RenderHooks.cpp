#include "Render/RenderHooks.h"
#include "FaceSdfCommandBuffer.h"
#include "Render/OGReplaySlots.h"
#include <chrono>

#include "Log.h"
#include "Render/CharacterInspector.h"
#include "Render/Engine.h"
#include "Render/EngineCallSite.h"
#include "Render/ExactDrawRuntimePreflight.h"
#include "Render/ExactDrawWriterRuntime.h"
#include "Render/FaceTransportColorInvalidation.h"
#include "Render/FaceTransportPublicationContract.h"
#include "Render/FrameProfiler.h"
#include "Render/HookRegistry.h"
#include "Render/ImmediateTerrainDraw.h"
#include "Render/PrepassExtraTargets.h"
#include "Render/RuntimeCallback.h"
#include "Render/SemanticEyePixelMetadata.h"
#include "Render/ShaderInjection.h"
#include "Render/ShaderSubclassHooks.h"
#include "Utils/CSUtil.h"

#include "RE/B/BSGeometry.h"
#include "RE/B/BSShadowFrustumLight.h"
#include "RE/B/BSShadowParabolicLight.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <exception>
#include <initializer_list>
#include <intrin.h>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>
#include <winrt/base.h>

namespace
{
	auto* L = cs::log::Get("cs.hooks");
}

namespace cs::engine
{
	namespace
	{
		template <class Callback>
		struct BasicPrioritizedCallback
		{
			HookPriority priority;
			Callback cb;
			Feature* owner;
		};

		constexpr std::size_t kShadowLightKindCount = 3;

		bool EnsureDeferredPrePassInstalled();
		bool EnsureDeferredLightsImplInstalled();
		bool EnsureDeferredCompositeInstalled();
		bool EnsureForwardSkyInstalled();
		bool EnsureSecondCompositeInstalled();
		bool EnsurePrecipitationOcclusionInstalled();
		bool EnsureImagespaceInstalled();
		bool EnsurePreInterfaceInstalled();
		bool EnsureSunShadowRenderInstalled();
		bool EnsureWaterUpdateInstalled();
		bool EnsureCommandBufferRouteInstalled();
		bool EnsureResetStateInstalled();
		bool EnsureShadowLightRenderInstalled(ShadowLightKind a_kind);

		template <class Callback>
		struct BasicHookPoint
		{
			const char* name;
			std::vector<BasicPrioritizedCallback<Callback>> callbacks;
			bool (*ensureInstalled)();
			// Per-bucket replay points stay inside one pass and keep the cache.
			bool passBoundary = true;
		};
		using HookPoint = BasicHookPoint<RenderHookCallback>;

		HookPoint g_postDeferredPrePass{ "PostDeferredPrePass", {}, EnsureDeferredPrePassInstalled };
		HookPoint g_preDeferredPrePass{ "PreDeferredPrePass", {}, EnsureDeferredPrePassInstalled };
		HookPoint g_preDeferredLightsImpl{ "PreDeferredLightsImpl", {}, EnsureDeferredLightsImplInstalled };
		HookPoint g_postDeferredLightsImpl{ "PostDeferredLightsImpl", {}, EnsureDeferredLightsImplInstalled };
		HookPoint g_preDeferredComposite{ "PreDeferredComposite", {}, EnsureDeferredCompositeInstalled };
		HookPoint g_postDeferredComposite{ "PostDeferredComposite", {}, EnsureDeferredCompositeInstalled };
		HookPoint g_preSecondDeferredComposite{ "PreSecondDeferredComposite", {}, EnsureSecondCompositeInstalled };
		HookPoint g_postForwardSky{ "PostForwardSky", {}, EnsureForwardSkyInstalled };
		HookPoint g_preImagespace{ "PreImagespace", {}, EnsureImagespaceInstalled };
		HookPoint g_preInterface{ "PreInterface", {}, EnsurePreInterfaceInstalled };
		HookPoint g_postImagespace{ "PostImagespace", {}, EnsureImagespaceInstalled };
		HookPoint g_prePrecipitationOcclusion{ "PrePrecipitationOcclusion", {}, EnsurePrecipitationOcclusionInstalled };
		HookPoint g_postPrecipitationOcclusion{ "PostPrecipitationOcclusion", {}, EnsurePrecipitationOcclusionInstalled };
		HookPoint g_postSunShadowRender{ "PostSunShadowRender", {}, EnsureSunShadowRenderInstalled };
		HookPoint g_preWaterUpdate{ "PreWaterUpdate", {}, EnsureWaterUpdateInstalled };
		HookPoint g_postWaterUpdate{ "PostWaterUpdate", {}, EnsureWaterUpdateInstalled };
		HookPoint g_preCommandBufferReplay{ "PreCommandBufferReplay", {}, EnsureCommandBufferRouteInstalled, false };
		HookPoint g_postCommandBufferReplay{ "PostCommandBufferReplay", {}, EnsureCommandBufferRouteInstalled, false };
		struct CommandBufferReplayRecordsObserver
		{
			CommandBufferReplayRecordsCallback callback = nullptr;
			void* context = nullptr;
			Feature* owner = nullptr;
		};
		std::array<CommandBufferReplayRecordsObserver, 8> g_commandBufferReplayRecordsObservers{};
		std::size_t g_commandBufferReplayRecordsObserverCount = 0;
		const auto makeShadowPoints = [](const char* a_prefix) {
			return std::array<HookPoint, kShadowLightKindCount>{
				HookPoint{ a_prefix, {}, [] { return EnsureShadowLightRenderInstalled(ShadowLightKind::kDirectional); } },
				HookPoint{ a_prefix, {}, [] { return EnsureShadowLightRenderInstalled(ShadowLightKind::kFrustum); } },
				HookPoint{ a_prefix, {}, [] { return EnsureShadowLightRenderInstalled(ShadowLightKind::kParabolic); } }
			};
		};
		auto g_preShadowLightRender = makeShadowPoints("PreShadowLightRender");
		auto g_postShadowLightRender = makeShadowPoints("PostShadowLightRender");
		// The caller's boundary follows right after; no second invalidation.
		BasicHookPoint<LocalShadowLightCallback> g_postLocalShadowLightRender{
			"PostLocalShadowLightRender", {},
			[] { return EnsureShadowLightRenderInstalled(ShadowLightKind::kFrustum) && EnsureShadowLightRenderInstalled(ShadowLightKind::kParabolic); },
			false
		};
		HookPoint g_postResetState{ "PostResetState", {}, EnsureResetStateInstalled };
		struct PrepassHold
		{
			HookPriority priority;
			PrepassBucketPredicate predicate;
			HeldPrepassBucketsCallback replay;
			std::vector<HeldPrepassBucket> held;
			Feature* owner;
		};

		std::vector<PrepassHold> g_prepassHolds;
		struct ZPrepassShaderSelection
		{
			HookPriority priority;
			ZPrepassVertexShaderSelector selector;
		};
		std::vector<ZPrepassShaderSelection> g_zPrepassShaders;
		struct ZPrepassPixelShaderSelection
		{
			HookPriority priority;
			ZPrepassPixelShaderSelector selector;
		};
		std::vector<ZPrepassPixelShaderSelection> g_zPrepassPixelShaders;
		bool g_alphaZPrepassDrawInstalled = false;
		bool g_prePassInstalled = false;
		bool g_prepassHoldInstalled = false;
		bool g_zPrepassDrawInstalled = false;
		bool g_insideWorldPrepassBatch = false;
		bool g_lightsImplInstalled = false;
		bool g_compositeInstalled = false;
		bool g_deferredDrawAnchorInstalled = false;
		bool g_drawProfilingInstalled = false;
		bool g_drawFlushInstalled = false;
		bool g_forwardSkyInstalled = false;
		bool g_secondCompositeInstalled = false;
		bool g_precipitationOcclusionInstalled = false;
		bool g_imagespaceInstalled = false;
		bool g_preInterfaceInstalled = false;
		bool g_sunShadowRenderInstalled = false;
		bool g_frustumShadowRenderInstalled = false;
		bool g_parabolicShadowRenderInstalled = false;
		bool g_waterUpdateInstalled = false;
		bool g_resetStateInstalled = false;
		bool g_insideDeferredLightsImpl = false;

		// Registration closes when the first render hook runs.
		const DWORD g_registrationThreadId = ::GetCurrentThreadId();
		std::atomic_bool g_registrationClosed{ false };

		void MarkRegistrationClosed() noexcept
		{
			g_registrationClosed.store(true, std::memory_order_relaxed);
		}

		bool RegistrationAllowed(const char* a_where)
		{
			const bool onStartupThread = (::GetCurrentThreadId() == g_registrationThreadId);
			const bool stillOpen = !g_registrationClosed.load(std::memory_order_relaxed);
			assert(onStartupThread && "RenderHooks registration must run on the startup thread");
			assert(stillOpen && "RenderHooks registration must finish before render hooks fire");
			if (!onStartupThread || !stillOpen) {
				L->error("Rejected RenderHooks registration for {} (late or off-thread)", a_where);
				return false;
			}
			return true;
		}

		template <class Callback>
		bool Register(BasicHookPoint<Callback>& a_point, Callback a_callback, HookPriority a_priority, Feature* a_owner)
		{
			if (!RegistrationAllowed(a_point.name) || !a_point.ensureInstalled())
				return false;
			InsertByPriority(a_point.callbacks, BasicPrioritizedCallback<Callback>{ a_priority, std::move(a_callback), a_owner });
			return true;
		}

		// Engine pass boundaries and plugin GPU work may replace cached bindings.
		class ScopedPassBoundary
		{
		public:
			explicit ScopedPassBoundary(bool a_active = true) noexcept :
				_active(a_active)
			{}
			~ScopedPassBoundary()
			{
				if (_active)
					InvalidateShaderInjectionBindings();
			}
			ScopedPassBoundary(const ScopedPassBoundary&) = delete;
			ScopedPassBoundary& operator=(const ScopedPassBoundary&) = delete;

		private:
			bool _active;
		};

		// Callbacks run inside engine frames, so failures are logged, not unwound.
		template <class Callback, class... Args>
		void Dispatch(const BasicHookPoint<Callback>& a_point, const char* a_label, Args&... a_args) noexcept
		{
			const ScopedPassBoundary boundary{ a_point.passBoundary };
			for (const auto& entry : a_point.callbacks)
				render::RunRenderCallback(entry.owner, a_label, [&] { entry.cb(a_args...); });
		}

		class PostDispatchScope
		{
		public:
			explicit PostDispatchScope(
				const HookPoint& a_callbacks, const char* a_label) noexcept :
				_callbacks(a_callbacks),
				_label(a_label)
			{}
			~PostDispatchScope() noexcept
			{
				Dispatch(_callbacks, _label);
			}

			PostDispatchScope(const PostDispatchScope&) = delete;
			PostDispatchScope& operator=(const PostDispatchScope&) = delete;

		private:
			const HookPoint& _callbacks;
			const char* _label;
		};

		struct DeferredPrePass_Hook
		{
			static void thunk()
			{
				MarkRegistrationClosed();
				Dispatch(g_preDeferredPrePass, "Deferred prepass pre");
				// Install once after device bootstrap and first prepass setup,
				// not while the runtime is still initializing its context table.
				if (face_transport::exact_draw::IsCOMDrawObservationPending()) {
					render::RunRenderCallback(nullptr, "Exact draw COM diagnostic installation", [] {
						face_transport::exact_draw::InstallRequestedCOMDrawObservation(GetDevice(), GetImmediateContext());
					});
				}
				func();
				Dispatch(g_postDeferredPrePass, "Deferred prepass post");
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct DeferredLightsImpl_Hook
		{
			static void thunk()
			{
				MarkRegistrationClosed();
				const PostDispatchScope post(g_postDeferredLightsImpl, "Deferred-lights post");
				Dispatch(g_preDeferredLightsImpl, "Deferred-lights pre");
				{
					const util::ScopedValue phase{ g_insideDeferredLightsImpl, true };
					func();
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Routes flush once, then draw; command-buffer records bind their own state.
		enum class DrawRoute : std::uint8_t
		{
			kNone,
			kTriShape,
			kTriShapeIndexed,
			kTriShapeLargeIndices,
			kInstancedTriShape,
			kDynamicTriShape,
			kParticleShaderTriShape,
			kCommandBuffer,
			kCommandBufferRecord
		};

		using face_transport::exact_draw::ImmediateRoute;
		using face_transport::exact_draw::RuntimeWriterScope;
		constexpr ImmediateRoute ExactRoute(DrawRoute a_route) noexcept
		{
			switch (a_route) {
			case DrawRoute::kTriShape:
				return ImmediateRoute::kTriShape;
			case DrawRoute::kTriShapeIndexed:
				return ImmediateRoute::kIndexed;
			case DrawRoute::kTriShapeLargeIndices:
				return ImmediateRoute::kLargeIndices;
			case DrawRoute::kInstancedTriShape:
				return ImmediateRoute::kInstanced;
			case DrawRoute::kDynamicTriShape:
				return ImmediateRoute::kDynamic;
			case DrawRoute::kParticleShaderTriShape:
				return ImmediateRoute::kParticle;
			default:
				return ImmediateRoute::kNone;
			}
		}

		thread_local DrawRoute t_drawRoute = DrawRoute::kNone;
		thread_local std::optional<ScopedPixelShaderInjectionBindings>* t_compositeFlushBindings = nullptr;
		DrawRoute EnterDrawRoute(DrawRoute a_route) noexcept
		{
			if (t_compositeFlushBindings && t_drawRoute == DrawRoute::kNone)
				t_compositeFlushBindings->reset();
			return std::exchange(t_drawRoute, a_route);
		}

		thread_local face_transport::ColorInvalidationRequest* t_colorInvalidationRequest = nullptr;
		using ImmediateTerrainQueue = face_transport::ImmediateTerrainQueue<face_transport::ImmediateTerrainDraw>;
		thread_local ImmediateTerrainQueue* t_immediateTerrainQueue = nullptr;
		struct CommandBufferReplayDrawState
		{
			bool active = false;
			char** records = nullptr;
			std::uint32_t ordinal = 0;
			bool overflow = false;
		};
		thread_local CommandBufferReplayDrawState t_commandBufferReplayDrawState{};

		struct CommandBufferEyeIdentity
		{
			const void* nativePixel{};
			features::face_sdf::CommandRecordFingerprint fingerprint{};
			std::uint8_t slot{ 0xFF };
		};

		constexpr std::size_t kCommandBufferEyeCapacity = 2048;
		std::mutex g_commandBufferEyeMutex;
		std::unordered_map<std::uintptr_t, CommandBufferEyeIdentity> g_commandBufferEyeRecords;

		void PublishCommandBufferEyeRecord(
			const void* a_record,
			const void* a_nativePixel) noexcept
		{
			if (!a_record)
				return;
			const auto key = reinterpret_cast<std::uintptr_t>(a_record);
			const std::scoped_lock lock{ g_commandBufferEyeMutex };
			const auto existing = g_commandBufferEyeRecords.find(key);
			if (!a_nativePixel) {
				if (existing != g_commandBufferEyeRecords.end())
					g_commandBufferEyeRecords.erase(existing);
				return;
			}
			if (existing == g_commandBufferEyeRecords.end() && g_commandBufferEyeRecords.size() >= kCommandBufferEyeCapacity)
				return;

			std::array<std::byte, og_replay::kMaxRecordBytes> bytes{};
			std::memcpy(bytes.data(), a_record, og_replay::kHeaderBytes);
			const auto slotCount = std::to_integer<unsigned>(bytes[4]);
			const auto recordBytes = std::max(og_replay::kHeaderBytes, std::size_t{ 0x3C } + 4 * slotCount);
			if (slotCount > og_replay::kMaxSlots || recordBytes > bytes.size()) {
				if (existing != g_commandBufferEyeRecords.end())
					g_commandBufferEyeRecords.erase(existing);
				return;
			}
			std::memcpy(bytes.data(), a_record, recordBytes);
			og_replay::Record parsed;
			const auto fingerprint = features::face_sdf::DescribeCommandRecord(static_cast<const std::byte*>(a_record));
			if (!fingerprint || !og_replay::Parse(bytes, parsed) || parsed.drawCount != 1) {
				if (existing != g_commandBufferEyeRecords.end())
					g_commandBufferEyeRecords.erase(existing);
				return;
			}
			g_commandBufferEyeRecords[key] = { .nativePixel = a_nativePixel, .fingerprint = *fingerprint, .slot = parsed.draws[0].index };
		}

		[[nodiscard]] std::optional<CommandBufferEyeIdentity> ResolveCommandBufferEyeRecord(
			const void* a_record,
			std::size_t a_slot) noexcept
		{
			if (!a_record)
				return std::nullopt;
			const auto fingerprint = features::face_sdf::DescribeCommandRecord(static_cast<const std::byte*>(a_record));
			if (!fingerprint)
				return std::nullopt;
			const std::scoped_lock lock{ g_commandBufferEyeMutex };
			const auto found = g_commandBufferEyeRecords.find(reinterpret_cast<std::uintptr_t>(a_record));
			if (found == g_commandBufferEyeRecords.end() || found->second.fingerprint != *fingerprint ||
				found->second.slot != a_slot)
				return std::nullopt;
			return found->second;
		}

		og_replay::Sampling g_replaySlotSampling;
		std::atomic<ULONGLONG> g_replaySlotDeadline{};
		std::atomic<std::uint64_t> g_replaySlotScopeId{};

		class OGReplaySlotDiagnostic
		{
			struct Prediction
			{
				char** listEntry;
				char* record;
				std::size_t listIndex;
				og_replay::Slot slot;
				std::array<std::byte, og_replay::kMaxRecordBytes> snapshot;
			};

			static constexpr std::size_t kPredictionCapacity = 192;
			std::unique_ptr<Prediction[]> _predictions;
			std::size_t _count = 0;
			std::size_t _seen = 0;
			bool _valid = false;
			std::uint64_t _ticket{};
			std::uint64_t _id{};
			unsigned _depth{};
			std::int64_t _buildUs{};
			const char* _reason = "sentinel_missing";
			bool _reported = false;

			template <class T>
			static bool Read(const void* a_address, T& a_value, std::size_t a_size = sizeof(T)) noexcept
			{
				SIZE_T read{};
				return ReadProcessMemory(GetCurrentProcess(), a_address, &a_value, a_size, &read) && read == a_size;
			}

			static bool Enabled() noexcept
			{
				static const bool enabled = [] {
					const auto version = REX::FModule::GetExecutingModule().GetFileVersion();
					wchar_t value[2]{};
					return version[0] == 1 && version[1] == 10 && version[2] == 163 && version[3] == 0 &&
					       GetEnvironmentVariableW(L"F4SRF_OG_REPLAY_SLOTS", value, 2) == 1 && value[0] == L'1';
				}();
				return enabled;
			}

			static std::size_t SnapshotSize(const std::array<std::byte, og_replay::kMaxRecordBytes>& a_bytes) noexcept
			{
				return std::max(og_replay::kHeaderBytes, std::size_t{ 0x3c } + 4 * std::to_integer<std::size_t>(a_bytes[4]));
			}

		public:
			static inline thread_local OGReplaySlotDiagnostic* current = nullptr;
			static bool Available() noexcept { return Enabled(); }

			explicit OGReplaySlotDiagnostic(char** a_list) noexcept
			{
				if (!Enabled() || GetTickCount64() > g_replaySlotDeadline.load())
					return;
				_ticket = g_replaySlotSampling.Ticket();
				if (!_ticket)
					return;
				_id = ++g_replaySlotScopeId;
				_depth = current ? current->_depth + 1 : 0;
				if (!a_list) {
					_reason = "invalid_list";
					return;
				}
				_predictions.reset(new (std::nothrow) Prediction[kPredictionCapacity]);
				if (!_predictions) {
					_reason = "allocation_failed";
					return;
				}
				const auto start = std::chrono::steady_clock::now();
				for (std::size_t i = 0; i < 128; ++i) {
					char* record{};
					auto* entry = a_list + i;
					if (!Read(entry, record)) {
						_reason = "list_read_failed";
						break;
					}
					if (!record) {
						_valid = true;
						_reason = "none";
						break;
					}
					std::array<std::byte, og_replay::kMaxRecordBytes> snapshot{};
					if (!Read(record, snapshot, og_replay::kHeaderBytes)) {
						_reason = "record_read_failed";
						break;
					}
					const auto size = SnapshotSize(snapshot);
					if (size > snapshot.size()) {
						_reason = "slot_limit";
						break;
					}
					og_replay::Record parsed;
					if (!Read(record, snapshot, size)) {
						_reason = "slot_read_failed";
						break;
					}
					if (SnapshotSize(snapshot) != size || !og_replay::Parse(std::span(snapshot).first(size), parsed)) {
						_reason = "snapshot_changed";
						break;
					}
					if (parsed.drawCount > kPredictionCapacity - _count) {
						_reason = "prediction_limit";
						break;
					}
					for (std::size_t j = 0; j < parsed.drawCount; ++j)
						_predictions[_count++] = { entry, record, i, parsed.draws[j], snapshot };
				}
				_buildUs = std::chrono::duration_cast<std::chrono::microseconds>(
					std::chrono::steady_clock::now() - start)
				               .count();
			}

			void Observe(ID3D11DeviceContext* a_context, unsigned a_count, unsigned a_start, int a_base, bool a_indexed) noexcept
			{
				if (!_ticket || GetTickCount64() > g_replaySlotDeadline.load() || _ticket != g_replaySlotSampling.Ticket())
					return;
				const bool target = og_replay::IsTargetCandidate(a_count, a_indexed);
				const auto start = std::chrono::steady_clock::now();
				const auto index = _seen++;
				if (!_valid || index >= _count) {
					if (_valid)
						_reason = "unexpected_submission";
					_valid = false;
					if (target && g_replaySlotSampling.Claim(_ticket)) {
						const auto* state = GetGraphicsState();
						L->info("OG replay target rejected: scope={} thread={} depth={} frame={} ordinal={} reason={} build_us={} actual_record_witness=false production_authorized=false",
							_id, GetCurrentThreadId(), _depth, state ? state->frameCount : 0, index, _reason, _buildUs);
					}
					return;
				}
				const auto& expected = _predictions[index];
				char* currentRecord{};
				std::array<std::byte, og_replay::kMaxRecordBytes> currentBytes{};
				const auto size = SnapshotSize(expected.snapshot);
				const bool stable = Read(expected.listEntry, currentRecord) && currentRecord == expected.record &&
				                    Read(currentRecord, currentBytes, size) && currentBytes == expected.snapshot;
				const bool matched = expected.slot.Matches(a_indexed, a_count, a_start, a_base);
				_valid = stable && matched;
				if (!stable || !matched)
					_reason = stable ? "arguments_mismatch" : "snapshot_mismatch";
				if (target && g_replaySlotSampling.Claim(_ticket)) {
					_reported = true;
					const auto observeUs = std::chrono::duration_cast<std::chrono::microseconds>(
						std::chrono::steady_clock::now() - start)
					                           .count();
					const auto* state = GetGraphicsState();
					winrt::com_ptr<ID3D11PixelShader> shader;
					winrt::com_ptr<ID3D11DepthStencilView> depth;
					winrt::com_ptr<ID3D11Buffer> indices;
					DXGI_FORMAT format{};
					UINT offset{};
					a_context->PSGetShader(shader.put(), nullptr, nullptr);
					a_context->OMGetRenderTargets(0, nullptr, depth.put());
					a_context->IAGetIndexBuffer(indices.put(), &format, &offset);
					L->info("OG replay target: scope={} thread={} depth={} reason={} build_us={} compare_us={} frame={} ordinal={} list_index={} record={:p} slot={} predicted_count={} actual_count={} start={} base={} indexed={} args_match={} snapshot_match={} ps={:p} dsv={:p} ib={:p} ib_offset={} actual_record_witness=false actual_slot_witness=false registry_generation_match=unknown allocation_lifetime_verified=false production_authorized=false",
						_id, GetCurrentThreadId(), _depth, _reason, _buildUs, observeUs, state ? state->frameCount : 0, index, expected.listIndex, static_cast<const void*>(expected.record),
						expected.slot.index, expected.slot.count, a_count, a_start, a_base, a_indexed, matched, stable,
						static_cast<const void*>(shader.get()), static_cast<const void*>(depth.get()), static_cast<const void*>(indices.get()), offset);
				}
			}

			~OGReplaySlotDiagnostic()
			{
				if (_reported)
					L->info("OG replay slots end: scope={} predicted={} observed={} all_arguments_matched={} record_identity_verified=false production_authorized=false",
						_id, _count, _seen, _valid && _count == _seen);
			}
		};

		void DispatchCommandBufferReplayRecords(bool a_begin, char** a_records) noexcept
		{
			for (std::size_t i = 0; i < g_commandBufferReplayRecordsObserverCount; ++i) {
				const auto& observer = g_commandBufferReplayRecordsObservers[i];
				if (observer.callback && observer.owner) {
					render::RunRenderCallback(observer.owner, a_begin ? "Command buffer record list pre" : "Command buffer record list post", [&] {
						observer.callback(a_records, observer.context, a_begin);
					});
				}
			}
		}

		template <class... Args>
		void DispatchCommandBufferReplayRecords(bool, Args...) noexcept
		{}

		class CommandBufferReplayScope
		{
		public:
			explicit CommandBufferReplayScope(char** a_records) noexcept :
				_records(a_records), _slotDiagnostic(a_records),
				_slotScope(OGReplaySlotDiagnostic::current, &_slotDiagnostic),
				_previous(std::exchange(t_commandBufferReplayDrawState, CommandBufferReplayDrawState{ .active = true, .records = a_records }))
			{
				DispatchCommandBufferReplayRecords(true, a_records);
				Dispatch(g_preCommandBufferReplay, "Command buffer replay pre");
			}
			~CommandBufferReplayScope()
			{
				Dispatch(g_postCommandBufferReplay, "Command buffer replay post");
				DispatchCommandBufferReplayRecords(false, _records);
				t_commandBufferReplayDrawState = _previous;
			}
			CommandBufferReplayScope(const CommandBufferReplayScope&) = delete;
			CommandBufferReplayScope& operator=(const CommandBufferReplayScope&) = delete;

		private:
			char** _records;
			OGReplaySlotDiagnostic _slotDiagnostic;
			util::ScopedValue<OGReplaySlotDiagnostic*> _slotScope;
			CommandBufferReplayDrawState _previous;
		};

		// Injection binds made inside the scope are restored when its draw returns.
		class DrawRouteScope
		{
		public:
			explicit DrawRouteScope(DrawRoute a_route) noexcept :
				_previous(EnterDrawRoute(a_route)), _writer(ExactRoute(a_route)),
				_previousTerrain(std::exchange(t_immediateTerrainQueue, &_terrain))
			{
				BeginFaceSdfReceiverRoute(a_route == DrawRoute::kTriShape);
				BeginNativeSkinReceiverRoute(a_route == DrawRoute::kTriShape);
				if (_previousTerrain && _previousTerrain->Reject())
					face_transport::ReportImmediateTerrainDraw(false);
				if (const auto* state = GetGraphicsState())
					BeginShaderInjectionFrame(state->frameCount);
			}
			~DrawRouteScope()
			{
				if (!_receiverFinished) {
					EndNativeSkinReceiverRoute(false);
					EndFaceSdfReceiverRoute(false);
				}
				if (_writer.Attempted()) {
					L->info("Face exact draw shadow: route={} state={} installed={} coverage_verified=false",
						static_cast<unsigned>(ExactRoute(t_drawRoute)), static_cast<unsigned>(_writer.State()), face_transport::exact_draw::IsCOMDrawObservationInstalled());
					face_transport::exact_draw::LogCOMDrawObservationState();
				}
				face_transport::InvalidateImmediateTerrainDraw();
				t_immediateTerrainQueue = _previousTerrain;
				t_drawRoute = _previous;
			}

			void FinishNativeDraw() noexcept
			{
				EndNativeSkinReceiverRoute(true);
				EndFaceSdfReceiverRoute(true);
				_receiverFinished = true;
			}

			DrawRouteScope(const DrawRouteScope&) = delete;
			DrawRouteScope& operator=(const DrawRouteScope&) = delete;

		private:
			bool _receiverFinished = false;
			DrawRoute _previous;
			RuntimeWriterScope _writer;
			ImmediateTerrainQueue _terrain;
			ImmediateTerrainQueue* _previousTerrain;
			// The vertex capture scope must outlive the actual draw, just like the pixel scope.
			ScopedShaderInjectionBindings _vertexBindings{ ShaderStage::kVertex };
			ScopedPixelShaderInjectionBindings _bindings;
		};

		bool SemanticEyeCaptureRequested() noexcept
		{
			static const bool requested = [] {
				const auto version = REX::FModule::GetExecutingModule().GetFileVersion();
				wchar_t capture[2]{}, preview[2]{};
				return version[0] == 1 && version[1] == 10 && version[2] == 163 && version[3] == 0 &&
				       GetEnvironmentVariableW(L"F4SRF_OG_EYE_CAPTURE_DIAGNOSTIC", capture, 2) == 1 && capture[0] == L'1' &&
				       GetEnvironmentVariableW(L"F4SRF_OG_EYE_PIXEL_PREVIEW", preview, 2) == 1 && preview[0] == L'1';
			}();
			return requested;
		}

		const char* DynamicEyeTailRejection(std::uintptr_t a_entry, std::uintptr_t a_source, ID3D11DeviceContext* a_context, bool& a_captureDiagnostic) noexcept
		{
			a_captureDiagnostic = false;
			if (a_source != a_entry + 0x7E)
				return "WrongFlushSource";
			if (a_context != GetImmediateContext())
				return "ContextMismatch";
			const auto renderDoc = GetModuleHandleW(L"renderdoc.dll");
			if (renderDoc) {
				if (!SemanticEyeCaptureRequested())
					return "RenderDocPresent";
				if (!GetProcAddress(renderDoc, "RENDERDOC_GetAPI"))
					return "CaptureModuleRejected";
				const auto color = render::GetEyeMaterialColorSettings();
				const auto lighting = render::GetEyeLightingSettings();
				if (!color.enabled || color.brightness != 1.0f || color.saturation != 1.0f ||
					color.tint[0] != 1.0f || color.tint[1] != 1.0f || color.tint[2] != 1.0f || lighting.enabled)
					return "CaptureNeutralRequired";
				if (!a_context || a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
					return "CaptureContextRejected";
				winrt::com_ptr<ID3D11Device> device;
				a_context->GetDevice(device.put());
				if (device.get() != GetDevice())
					return "CaptureDeviceRejected";
			}
			MEMORY_BASIC_INFORMATION code{};
			const auto* suffix = reinterpret_cast<const std::uint8_t*>(a_entry + 5);
			constexpr std::size_t suffixBytes = 0x148 - 5;
			if (VirtualQuery(suffix, &code, sizeof(code)) != sizeof(code) || code.State != MEM_COMMIT ||
				code.Type != MEM_IMAGE || code.Protect != PAGE_EXECUTE_READ ||
				reinterpret_cast<std::uintptr_t>(code.BaseAddress) + code.RegionSize < a_entry + 0x148)
				return "NativeCodeRegionRejected";
			std::uint64_t hash = 14695981039346656037ull;
			for (std::size_t i = 0; i < suffixBytes; ++i)
				hash = (hash ^ suffix[i]) * 1099511628211ull;
			if (hash != 0xF1C04BD1155ABB6Bull)
				return "NativeCodeFingerprintMismatch";
			// The verified tail performs IASetIndexBuffer, IASetVertexBuffers, and DrawIndexed.
			// Default: require unwrapped system implementations. The isolated capture
			// candidate requires all three targets to belong to the RenderDoc image.
			const auto module = GetModuleHandleW(L"d3d11.dll");
			const auto* table = *reinterpret_cast<const void* const* const*>(a_context);
			if (!module || !table)
				return "NativeContextTableRejected";
			MEMORY_BASIC_INFORMATION slots{};
			if (VirtualQuery(table, &slots, sizeof(slots)) != sizeof(slots) || slots.State != MEM_COMMIT ||
				(slots.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 ||
				reinterpret_cast<std::uintptr_t>(slots.BaseAddress) + slots.RegionSize < reinterpret_cast<std::uintptr_t>(table + 20))
				return "NativeContextTableRejected";
			for (const auto index : { 12, 18, 19 }) {
				MEMORY_BASIC_INFORMATION target{};
				if (VirtualQuery(table[index], &target, sizeof(target)) != sizeof(target) ||
					target.State != MEM_COMMIT || target.Type != MEM_IMAGE || target.Protect != PAGE_EXECUTE_READ ||
					!semantic_eye::TailOwnerMatches(renderDoc != nullptr, target.AllocationBase == module, renderDoc && target.AllocationBase == renderDoc))
					return renderDoc ? "CaptureTailTargetRejected" : index == 12 ? "NativeDrawTargetRejected" :
					                                                               "NativeIATargetRejected";
			}
			a_captureDiagnostic = renderDoc != nullptr;
			return nullptr;
		}

		void TraceSemanticEyeSelector(const char* a_result, unsigned a_previousRoute, const void* a_record = nullptr,
			std::size_t a_slot = 0, unsigned a_ordinal = 0)
		{
			const auto settings = render::GetEyeMaterialColorSettings();
			const auto lighting = render::GetEyeLightingSettings();
			struct Trace
			{
				render::CharacterMaterialColorSettings settings{};
				render::EyeLightingSettings lighting{};
				unsigned revision = 0;
				unsigned remaining = 0;
				const char* last = nullptr;
			};
			thread_local Trace trace;
			if (!trace.revision || settings.enabled != trace.settings.enabled ||
				settings.brightness != trace.settings.brightness || settings.saturation != trace.settings.saturation ||
				settings.tint != trace.settings.tint || lighting != trace.lighting) {
				trace.settings = settings;
				trace.lighting = lighting;
				++trace.revision;
				trace.remaining = 12;
				trace.last = nullptr;
			}
			if (!trace.remaining || (trace.last && std::string_view(trace.last) == a_result))
				return;
			--trace.remaining;
			trace.last = a_result;
			L->info("Semantic Eye selector: revision={} enabled={} brightness={} saturation={} tint={},{},{} lighting_enabled={} reflection={} material_gloss={} material_reflectance={} emissive_floor={} previous_route={} result={} actual_record_witness={} record={} slot={} ordinal={}",
				trace.revision, settings.enabled, settings.brightness, settings.saturation,
				settings.tint[0], settings.tint[1], settings.tint[2], lighting.enabled, lighting.reflectionStrength,
				lighting.materialGlossScale, lighting.materialReflectanceScale, lighting.emissiveFloor, a_previousRoute, a_result,
				a_record != nullptr, a_record, a_slot, a_ordinal);
		}

		thread_local unsigned t_semanticPreviousRoute = 0;

		class ScopedSemanticEyeShader
		{
		public:
			void Bind(ID3D11DeviceContext* a_context, const void* a_nativePixel, const void* a_record = nullptr,
				std::size_t a_slot = 0, unsigned a_ordinal = 0, bool a_captureDiagnostic = false) noexcept
			{
				if (_context)
					return;
				bool rt7Candidate = false;
				if (const auto* rejection = AcquireSemanticEyeDrawShaders(a_context, a_nativePixel, _generic, _eye, &rt7Candidate)) {
					TraceSemanticEyeSelector(rejection, t_semanticPreviousRoute, a_record, a_slot, a_ordinal);
					return;
				}
				if (a_captureDiagnostic &&
					(!rt7Candidate || !SemanticEyeCaptureOutputReady(a_context) ||
						semantic_eye::ReadPixelSignature(_generic.get()) != semantic_eye::PixelSignature::kTarget7RGBA ||
						semantic_eye::ReadPixelSignature(_eye.get()) != semantic_eye::PixelSignature::kTarget7RGBA)) {
					TraceSemanticEyeSelector("CaptureRT7QualificationRejected", t_semanticPreviousRoute, a_record, a_slot, a_ordinal);
					return;
				}
				_context = a_context;
				_context->PSSetShader(_eye.get(), nullptr, 0);
				winrt::com_ptr<ID3D11PixelShader> actual;
				_context->PSGetShader(actual.put(), nullptr, nullptr);
				if (rt7Candidate && actual.get() == _eye.get()) {
					SetSemanticEyeWriterScope(_context, _generic.get(), _eye.get());
					_rt7Scope = true;
					if (a_captureDiagnostic && !_captureLogged.exchange(true, std::memory_order_relaxed))
						L->info("MSS Eye capture diagnostic: wrapped_tail=true rt7_qualified=true bound=true lighting_authorized=false");
				}
				TraceSemanticEyeSelector(actual.get() == _eye.get() ? "Bound" : "BindFailed", t_semanticPreviousRoute,
					a_record, a_slot, a_ordinal);
				if (!_boundLogged.exchange(true, std::memory_order_relaxed))
					L->info("Semantic Eye variant: bound={} published_b7=true", actual.get() == _eye.get());
			}

			~ScopedSemanticEyeShader()
			{
				if (_rt7Scope)
					SetSemanticEyeWriterScope(nullptr, nullptr, nullptr);
				if (!_context)
					return;
				winrt::com_ptr<ID3D11PixelShader> actual;
				winrt::com_ptr<ID3D11ClassInstance> instance;
				UINT count = 1;
				_context->PSGetShader(actual.put(), instance.put(), &count);
				if (actual.get() != _eye.get() || count || instance) {
					TraceSemanticEyeSelector("RestoreOwnershipLost", t_semanticPreviousRoute);
					return;
				}
				_context->PSSetShader(_generic.get(), nullptr, 0);
				actual = nullptr;
				_context->PSGetShader(actual.put(), nullptr, nullptr);
				TraceSemanticEyeSelector(actual.get() == _generic.get() ? "Restored" : "RestoreFailed", t_semanticPreviousRoute);
				if (!_restoreLogged.exchange(true, std::memory_order_relaxed)) {
					L->info("Semantic Eye variant: restored={}", actual.get() == _generic.get());
				}
			}

		private:
			static inline std::atomic_bool _boundLogged{};
			static inline std::atomic_bool _restoreLogged{};
			static inline std::atomic_bool _captureLogged{};
			bool _rt7Scope = false;
			ID3D11DeviceContext* _context = nullptr;
			winrt::com_ptr<ID3D11PixelShader> _generic;
			winrt::com_ptr<ID3D11PixelShader> _eye;
		};

		thread_local ScopedSemanticEyeShader* t_semanticEyeShader = nullptr;
		thread_local const RE::BSRenderPass* t_semanticDynamicWitness = nullptr;

		template <DrawRoute Route, auto Draw, class = decltype(Draw)>
		struct DrawRouteScope_Hook;

		template <DrawRoute Route, auto Draw, class... Args>
		struct DrawRouteScope_Hook<Route, Draw, void (RE::BSGraphics::Renderer::*)(Args...)>
		{
			static void thunk(RE::BSGraphics::Renderer* a_this, Args... a_args)
			{
				if constexpr (Route == DrawRoute::kCommandBuffer) {
					CommandBufferReplayScope replayScope(a_args...);
					DrawRouteScope scope(Route);
					func(a_this, a_args...);
					scope.FinishNativeDraw();
					character_inspector::ObserveReplayCompletion(t_commandBufferReplayDrawState.records, t_commandBufferReplayDrawState.ordinal, t_commandBufferReplayDrawState.overflow);
				} else {
					const auto previousRoute = static_cast<unsigned>(t_drawRoute);
					const bool outermost = t_drawRoute == DrawRoute::kNone;
					DrawRouteScope scope(Route);
					const RE::BSRenderPass* semanticPass = nullptr;
					if constexpr (Route == DrawRoute::kTriShape || Route == DrawRoute::kTriShapeIndexed || Route == DrawRoute::kTriShapeLargeIndices || Route == DrawRoute::kDynamicTriShape) {
						if (const auto* state = GetGraphicsState()) {
							const auto* geometry = std::get<0>(std::forward_as_tuple(a_args...));
							character_inspector::MarkImmediateCandidate(geometry, state->frameCount, static_cast<unsigned>(Route));
							ObserveSemanticRendererRoute(geometry, state->frameCount, static_cast<unsigned>(Route));
							if constexpr (Route == DrawRoute::kDynamicTriShape)
								semanticPass = MatchSemanticPassWitness(geometry, state->frameCount);
						}
					}
					{
						const util::ScopedValue semanticScope{ t_semanticDynamicWitness, semanticPass };
						const util::ScopedValue previousScope{ t_semanticPreviousRoute, previousRoute };
						ScopedSemanticEyeShader eye;
						const util::ScopedValue eyeScope{ t_semanticEyeShader, semanticPass && outermost ? &eye : nullptr };
						func(a_this, a_args...);
					}
					scope.FinishNativeDraw();
				}
			}
			static inline REL::Relocation<void(RE::BSGraphics::Renderer*, Args...)> func;
			static inline bool installed = false;
		};

		template <auto Draw, class... Args>
		void CommandBufferRecordDrawCore(
			ID3D11DeviceContext* a_context,
			const void* a_record,
			std::size_t a_slot,
			Args... a_args)
		{
			const DrawRouteScope scope(DrawRoute::kCommandBufferRecord);
			ScopedSemanticEyeShader semanticEye;
			const auto actualSlot = t_commandBufferReplayDrawState.ordinal;
			if (t_commandBufferReplayDrawState.active) {
				if (t_commandBufferReplayDrawState.ordinal == std::numeric_limits<std::uint32_t>::max())
					t_commandBufferReplayDrawState.overflow = true;
				else
					++t_commandBufferReplayDrawState.ordinal;
			}
			face_transport::ColorInvalidationRequest invalidation{};
			auto* previousRequest = std::exchange(t_colorInvalidationRequest, &invalidation);
			character_inspector::NoteFaceReplay(false);
			if (g_deferredDrawAnchorInstalled)
				DispatchInjectionsForBoundPixelShader(a_context, true, true);
			t_colorInvalidationRequest = previousRequest;
			if (t_commandBufferReplayDrawState.active) {
				const auto mapping = ResolveCommandBufferEyeRecord(a_record, a_slot);
				if (mapping) {
					static std::atomic_uint witnessSamples{ 0 };
					if (witnessSamples.load(std::memory_order_relaxed) < 12 &&
						witnessSamples.fetch_add(1, std::memory_order_relaxed) < 12) {
						L->info("Command buffer Eye record: actual_record_witness=true actual_slot_witness=true record={} slot={} ordinal={} fingerprint_matched=true native_pixel={}",
							a_record, a_slot, actualSlot, mapping->nativePixel);
					}
					if (SemanticDynamicEyeEnabled() && render::IsEyeSemanticDrawRequested())
						semanticEye.Bind(a_context, mapping->nativePixel, a_record, a_slot, actualSlot);
					else
						TraceSemanticEyeSelector(SemanticDynamicEyeEnabled() ? "Disabled" : "DynamicDisabled", static_cast<unsigned>(DrawRoute::kCommandBuffer));
				}
				const auto* state = GetGraphicsState();
				const auto args = std::forward_as_tuple(a_args...);
				constexpr bool indexed = std::is_same_v<decltype(Draw), decltype(&ID3D11DeviceContext::DrawIndexed)>;
				int baseVertex = 0;
				if constexpr (indexed)
					baseVertex = std::get<2>(args);
				if (auto* slots = OGReplaySlotDiagnostic::current)
					slots->Observe(a_context, std::get<0>(args), std::get<1>(args), baseVertex, indexed);
				character_inspector::ObserveSubmission(a_context, state ? state->frameCount : 0, t_commandBufferReplayDrawState.ordinal,
					std::get<0>(args), std::get<1>(args), baseVertex, indexed);
			}
			{
				std::optional<skin_lighting::ScopedReceiverBindings> skin;
				if (t_commandBufferReplayDrawState.active && !invalidation.context)
					StageSkinLightingDraw(a_context, skin, nullptr, true);
				ObserveSemanticEyeWriter(a_context, SemanticEyeWriterRoute::kCommandBufferDraw);
				(a_context->*Draw)(a_args...);
				if (skin)
					FinishSkinLightingDraw(skin->Bound());
			}
			if (invalidation.context) {
				ObserveSkinDecalReplayBypass(a_context);
				const bool executed = face_transport::ExecuteColorInvalidation(invalidation, [&]() noexcept { (a_context->*Draw)(a_args...); });
				ObserveParallaxFaceTransportTerrainEvent(executed ? face_transport::TerrainEvent::kExecuted : face_transport::TerrainEvent::kExecutionRejected);
				if (!executed)
					NotifyParallaxFaceTransportUnsupportedWriter(face_transport::WriterVetoReason::kTerrainExecutionRejected);
			}
		}

		template <auto Draw, class... Args>
		void CommandBufferRecordDrawNoWitness(ID3D11DeviceContext* a_context, Args... a_args)
		{
			CommandBufferRecordDrawCore<Draw>(a_context, nullptr, 0, a_args...);
		}

		void CommandBufferDrawIndexedWitness(
			ID3D11DeviceContext* a_context,
			UINT a_count,
			UINT a_start,
			INT a_base,
			const void* a_record,
			std::uintptr_t a_slot,
			std::uintptr_t a_indexed)
		{
			CommandBufferRecordDrawCore<&ID3D11DeviceContext::DrawIndexed>(
				a_context, a_record, a_slot, a_count, a_start, a_base);
			std::ignore = a_indexed;
		}

		void CommandBufferDrawWitness(
			ID3D11DeviceContext* a_context,
			UINT a_count,
			UINT a_start,
			INT,
			const void* a_record,
			std::uintptr_t a_slot,
			std::uintptr_t a_indexed)
		{
			CommandBufferRecordDrawCore<&ID3D11DeviceContext::Draw>(
				a_context, a_record, a_slot, a_count, a_start);
			std::ignore = a_indexed;
		}

		struct SetDirtyStates_Hook
		{
			static void thunk(bool a_outputStateOnly, bool a_compute)
			{
				// The native fullscreen composite can flush without entering a geometry route.
				const bool compositeFlush = t_compositeFlushBindings && t_drawRoute == DrawRoute::kNone;
				if (compositeFlush)
					t_compositeFlushBindings->reset();
				const bool dispatches = g_deferredDrawAnchorInstalled && t_drawRoute != DrawRoute::kNone && t_drawRoute != DrawRoute::kCommandBuffer;
				const bool observeWriter = face_transport::ShouldObserveImmediateWriter(a_outputStateOnly, a_compute, t_drawRoute == DrawRoute::kCommandBufferRecord);
				const bool captureExact = RuntimeWriterScope::RegisterFlush(dispatches && observeWriter);
				if (!captureExact)
					face_transport::InvalidateImmediateTerrainDraw();
				const ScopedEngineDrawFlush flush(a_outputStateOnly, a_compute, dispatches);
				BeginNativeSkinReceiverFlush(!a_outputStateOnly && !a_compute);
				FaceSdfReceiverFlush(!a_outputStateOnly && !a_compute);
				func(a_outputStateOnly, a_compute);
				if (compositeFlush && !a_outputStateOnly && !a_compute) {
					t_compositeFlushBindings->emplace();
					DispatchFaceSdfCompositeForBoundShader(GetImmediateContext());
				}
				if (g_drawProfilingInstalled && !a_outputStateOnly && !a_compute)
					render::profiling::RecordDraw();
				if (dispatches) {
					auto* rendererData = RE::BSGraphics::GetRendererData();
					auto* context = rendererData ? reinterpret_cast<ID3D11DeviceContext*>(rendererData->context) : nullptr;
					auto* terrain = t_immediateTerrainQueue;
					if (captureExact && terrain)
						terrain->BeginFlush();
					DispatchInjectionsForBoundPixelShader(context, observeWriter, false, captureExact);
					StageNativeSkinReceiverFlush(context);
					if (t_semanticDynamicWitness && t_drawRoute == DrawRoute::kDynamicTriShape && context &&
						!a_outputStateOnly && !a_compute) {
						const auto source = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
						const auto entry = RE::ID::BSGraphics::Renderer::DrawDynamicTriShape.address();
						winrt::com_ptr<ID3D11PixelShader> shader;
						context->PSGetShader(shader.put(), nullptr, nullptr);
						static std::atomic_uint flushSamples{ 0 };
						if (flushSamples.load(std::memory_order_relaxed) < 24 && flushSamples.fetch_add(1, std::memory_order_relaxed) < 24)
							L->info("Semantic pass flush: pass={} source={:#x} expected_final={} context={} ps={}",
								static_cast<const void*>(t_semanticDynamicWitness), source, source == entry + 0x7E,
								static_cast<void*>(context), static_cast<void*>(shader.get()));
						if (!SemanticDynamicEyeEnabled() || !render::IsEyeSemanticDrawRequested())
							TraceSemanticEyeSelector("Disabled", t_semanticPreviousRoute);
						else if (!t_semanticEyeShader)
							TraceSemanticEyeSelector(t_semanticPreviousRoute ? "NestedRoute" : "MissingEyeScope", t_semanticPreviousRoute);
						else {
							bool captureDiagnostic = false;
							if (const auto* rejection = DynamicEyeTailRejection(entry, source, context, captureDiagnostic))
								TraceSemanticEyeSelector(rejection, t_semanticPreviousRoute);
							else {
								const char* passRejection = nullptr;
								if (const auto* nativePixel = ConsumeSemanticDynamicEye(t_semanticDynamicWitness, context, passRejection))
									t_semanticEyeShader->Bind(context, nativePixel, nullptr, 0, 0, captureDiagnostic);
								else
									TraceSemanticEyeSelector(passRejection, t_semanticPreviousRoute);
							}
						}
					}
					if (observeWriter)
						ObserveSemanticEyeWriter(context, SemanticEyeWriterRoute::kImmediateFlush);
					if (terrain)
						terrain->EndFlush();
				}
			}
			static inline REL::Relocation<decltype(&RE::BSGraphics::SetDirtyStates)> func;
		};

		struct ResetState_Hook
		{
			static void thunk(RE::BSGraphics::Renderer* a_this)
			{
				func(a_this);
				Dispatch(g_postResetState, "Post reset state");
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct DeferredComposite_Hook
		{
			static void thunk()
			{
				MarkRegistrationClosed();
				Dispatch(g_preDeferredComposite, "Deferred composite pre");
				{
					std::optional<ScopedPixelShaderInjectionBindings> bindings;
					const util::ScopedValue scope{ t_compositeFlushBindings, &bindings };
					func();
				}
				Dispatch(g_postDeferredComposite, "Deferred composite post");
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// DeferredComposite's only t15 (logical 40) bind; precedes the second pass.
		struct SecondCompositeBind_Hook
		{
			static void thunk(
				RE::BSGraphics::RenderTargetManager* a_this,
				std::uint32_t a_slot,
				std::int32_t a_logicalID,
				RE::BSGraphics::TextureAddressMode a_mode,
				bool a_useDepth)
			{
				if (t_compositeFlushBindings && t_drawRoute == DrawRoute::kNone) {
					t_compositeFlushBindings->reset();
					t_compositeFlushBindings = nullptr;
				}
				Dispatch(g_preSecondDeferredComposite, "Second deferred composite pre");
				func(a_this, a_slot, a_logicalID, a_mode, a_useDepth);
			}
			static inline REL::Relocation<void(
				RE::BSGraphics::RenderTargetManager*, std::uint32_t, std::int32_t,
				RE::BSGraphics::TextureAddressMode, bool)>
				func;
		};

		struct Imagespace_Hook
		{
			static void thunk()
			{
				MarkRegistrationClosed();
				Dispatch(g_preImagespace, "Imagespace pre");
				func();
				Dispatch(g_postImagespace, "Imagespace post");
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Render_UI marks the scene final here, before the post-AA interface draws.
		struct PreInterface_Hook
		{
			static void thunk(RE::BSGraphics::RenderTargetManager* a_this, bool a_enabled)
			{
				func(a_this, a_enabled);
				Dispatch(g_preInterface, "Pre interface");
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct PrecipitationOcclusion_Hook
		{
			static void thunk()
			{
				MarkRegistrationClosed();
				Dispatch(g_prePrecipitationOcclusion, "Precipitation occlusion pre");
				func();
				Dispatch(g_postPrecipitationOcclusion, "Precipitation occlusion post");
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		[[nodiscard]] const RE::BSShadowDirectionalLight* GetSunShadowLight() noexcept
		{
			const auto* scene = GetWorldShadowSceneNode();
			return scene ? scene->directionalShadowLight : nullptr;
		}

		// The sun's Render(7) is the only directional render in DeferredLightsImpl.
		struct SunShadowRender_Hook
		{
			static void thunk(RE::BSShadowDirectionalLight* a_this, std::uint32_t a_mask)
			{
				Dispatch(g_preShadowLightRender[static_cast<std::size_t>(ShadowLightKind::kDirectional)], "Directional shadow light pre");
				func(a_this, a_mask);
				constexpr std::uint32_t kMainSunMask = 7;
				if (a_mask == kMainSunMask && g_insideDeferredLightsImpl && a_this == GetSunShadowLight())
					Dispatch(g_postSunShadowRender, "Post sun shadow render");
				Dispatch(g_postShadowLightRender[static_cast<std::size_t>(ShadowLightKind::kDirectional)], "Directional shadow light post");
			}
			static inline REL::Relocation<void(RE::BSShadowDirectionalLight*, std::uint32_t)> func;
		};

		// Local lights have no stock-caller boundary to preserve.
		template <ShadowLightKind Kind, class Light>
		struct LocalShadowRender_Hook
		{
			static void thunk(Light* a_this, std::uint32_t a_mask)
			{
				Dispatch(g_preShadowLightRender[static_cast<std::size_t>(Kind)], "Local shadow light pre");
				func(a_this, a_mask);
				RE::BSShadowLight& light = *a_this;
				auto kind = Kind;
				Dispatch(g_postLocalShadowLightRender, "Local shadow light post (light)", light, kind);
				Dispatch(g_postShadowLightRender[static_cast<std::size_t>(Kind)], "Local shadow light post");
			}
			static inline REL::Relocation<void(Light*, std::uint32_t)> func;
		};

		// DrawWorld::Forward renders sky batch 7, then cloud group 14; water and alpha follow.
		struct ForwardSkyGroup_Hook
		{
			static void thunk(
				RE::BSShaderAccumulator* a_accumulator,
				std::uint32_t a_group,
				bool a_alpha)
			{
				func(a_accumulator, a_group, a_alpha);
				Dispatch(g_postForwardSky, "Forward sky post");
			}
			static inline REL::Relocation<void(RE::BSShaderAccumulator*, std::uint32_t, bool)> func;
		};

		// Render_PreUI calls the water callback before world setup.
		struct UpdateWaterFunc_Hook
		{
			using Callback = RE::DrawWorld::UpdateWaterFunc;

			static void Invoke(RE::BSGeometryListCullingProcess* a_cullingProcess)
			{
				MarkRegistrationClosed();
				Dispatch(g_preWaterUpdate, "Pre water update");
				original.load(std::memory_order_acquire)(a_cullingProcess);
				Dispatch(g_postWaterUpdate, "Post water update");
			}

			static void thunk(Callback a_callback)
			{
				original.store(a_callback, std::memory_order_release);
				func(a_callback ? &Invoke : nullptr);
			}

			static inline REL::Relocation<decltype(thunk)> func;
			static inline std::atomic<Callback> original{ nullptr };
		};

		// World accumulator batch 4; the first-person call is left alone.
		struct WorldPrepassBatches_Hook
		{
			static void thunk(RE::BSShaderAccumulator* a_accumulator, std::int32_t a_shaderType, bool a_alpha, std::int32_t a_group)
			{
				for (auto& hold : g_prepassHolds)
					hold.held.clear();
				const util::ScopedValue phase{ g_insideWorldPrepassBatch, true };
				ObserveParallaxFaceTransportTerrainEvent(face_transport::TerrainEvent::kWorldBatch);
				func(a_accumulator, a_shaderType, a_alpha, a_group);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Sole RenderPassImpl caller: every command-buffer-less bucket.
		struct PrepassBucket_Hook
		{
			static bool thunk(RE::BSBatchRenderer* a_renderer, RE::BSRenderPass* a_head, std::uint32_t a_technique, bool a_alpha)
			{
				if (g_insideWorldPrepassBatch) {
					ObserveParallaxFaceTransportTerrainEvent(face_transport::TerrainEvent::kWorldBucket);
					for (auto& hold : g_prepassHolds) {
						if (hold.owner && !hold.owner->IsHealthy())
							continue;
						if (hold.predicate(a_technique)) {
							hold.held.push_back({ a_renderer, a_head, a_technique, a_alpha });
							ObserveParallaxFaceTransportTerrainEvent(face_transport::TerrainEvent::kHeld);
							return false;
						}
					}
				}
				return func(a_renderer, a_head, a_technique, a_alpha);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct WorldOpaqueDecals_Hook
		{
			static void thunk(RE::BSShaderAccumulator* a_accumulator)
			{
				// Decal-group G-buffer must exist first; its Z-prepass depth is already set.
				ObserveParallaxFaceTransportTerrainEvent(face_transport::TerrainEvent::kDecalBoundary);
				BeginSkinDecalPhase();
				func(a_accumulator);
				EndSkinDecalPhase();
				for (auto& hold : g_prepassHolds) {
					if (hold.held.empty())
						continue;
					const ScopedPassBoundary boundary;
					if (!render::RunRenderCallback(hold.owner, "Prepass hold replay", [&] {
							hold.replay(hold.held);
						})) {
						// A failed or skipped feature callback may bypass its writer veto.
						NotifyParallaxFaceTransportUnsupportedWriter(face_transport::WriterVetoReason::kStockReplayFallback);
						render::RunRenderCallback(nullptr, "Stock prepass replay", [&] {
							for (const auto& bucket : hold.held)
								ReplayHeldPrepassBucket(bucket);
						});
					}
					hold.held.clear();
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// DoZPrePass world-camera opaque loop; first-person entries are left alone.
		struct WorldZPrepassDraw_Hook
		{
			static void thunk(
				RE::BSGraphics::RendererShadowState& a_state,
				RE::BSGraphics::ZPrePassDrawData& a_data,
				std::uint64_t& a_vertexDesc,
				std::uint16_t& a_cullMode,
				std::uint16_t& a_depthBiasMode)
			{
				// RegisterObject_Standard, the sole producer, queues &geometry->world.
				const auto* object = reinterpret_cast<const RE::NiAVObject*>(
					reinterpret_cast<std::uintptr_t>(a_data.world) - offsetof(RE::NiAVObject, world));
				const auto& geometry = static_cast<const RE::BSGeometry&>(*object);
				ID3D11VertexShader* shader = nullptr;
				for (const auto& entry : g_zPrepassShaders) {
					if ((shader = entry.selector(geometry)))
						break;
				}
				auto* context = shader ? GetImmediateContext() : nullptr;
				if (!context)
					return func(a_state, a_data, a_vertexDesc, a_cullMode, a_depthBiasMode);
				winrt::com_ptr<ID3D11VertexShader> engineShader;
				context->VSGetShader(engineShader.put(), nullptr, nullptr);
				context->VSSetShader(shader, nullptr, 0);
				func(a_state, a_data, a_vertexDesc, a_cullMode, a_depthBiasMode);
				context->VSSetShader(engineShader.get(), nullptr, 0);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		bool EnsureWaterUpdateInstalled()
		{
			return EnsureDetourInstalled<UpdateWaterFunc_Hook>(
				g_waterUpdateInstalled, RE::ID::DrawWorld::SetUpdateWaterFunc, "DrawWorld::SetUpdateWaterFunc");
		}

		bool EnsureResetStateInstalled()
		{
			return EnsureDetourInstalled<ResetState_Hook>(
				g_resetStateInstalled, RE::ID::BSGraphics::Renderer::ResetState, "BSGraphics::Renderer::ResetState");
		}

		bool EnsureForwardSkyInstalled()
		{
			return EnsureCallSitesInstalled<ForwardSkyGroup_Hook>(g_forwardSkyInstalled,
				std::array{ CallSiteAnchor{ "DrawWorld::Forward cloud group", RE::ID::DrawWorld::Forward,
					{ 0x2C9, 0x2D5, 0x2D5 }, RE::ID::BSShaderAccumulator::RenderGeometryGroup } },
				"DrawWorld::Forward cloud group call (post-sky boundary)");
		}

		bool EnsureSecondCompositeInstalled()
		{
			return EnsureCallSitesInstalled<SecondCompositeBind_Hook>(g_secondCompositeInstalled,
				std::array{ CallSiteAnchor{ "DrawWorld::DeferredComposite t15 bind before second composite",
					RE::ID::DrawWorld::DeferredComposite, { 0x7E4, 0x812, 0x812 },
					RE::ID::BSGraphics::RenderTargetManager::SetTextureRenderTarget } },
				"DrawWorld::DeferredComposite t15 bind (pre-second-composite boundary)");
		}

		// Call-site wraps keep Render_UI's entry free for other mods' detours.
		bool EnsureImagespaceInstalled()
		{
			constexpr auto kCallee = RE::ID::DrawWorld::Render_UICallee;
			return EnsureCallSitesInstalled<Imagespace_Hook>(g_imagespaceInstalled,
				std::array{
					CallSiteAnchor{ "Main::DrawWorld_And_UI -> Render_UI", RE::ID::Main::DrawWorld_And_UI, { 0x163, 0x182, 0x182 }, kCallee },
					CallSiteAnchor{ "Main::DrawGamePause -> Render_UI", RE::ID::Main::DrawGamePause, { 0x103, 0xEA, 0xEA }, kCallee },
					CallSiteAnchor{ "Main::DrawGamePause -> Render_UI (second)", RE::ID::Main::DrawGamePause, { 0x1A7, 0x18E, 0x18E }, kCallee } },
				"Render_UI call sites (imagespace boundary)");
		}

		bool EnsurePreInterfaceInstalled()
		{
			return EnsureCallSitesInstalled<PreInterface_Hook>(g_preInterfaceInstalled,
				std::array{ CallSiteAnchor{ "DrawWorld::Render_UI -> SetUseDynamicResolutionViewportAsDefaultViewport",
					RE::ID::DrawWorld::Render_UI, { 0xE1, 0xC5, 0xC5 },
					RE::ID::BSGraphics::RenderTargetManager::SetUseDynamicResolutionViewportAsDefaultViewport } },
				"DrawWorld::Render_UI resolve call (pre-interface boundary)");
		}

		bool EnsurePrecipitationOcclusionInstalled()
		{
			return EnsureDetourInstalled<PrecipitationOcclusion_Hook>(
				g_precipitationOcclusionInstalled, RE::ID::Precipitation::RenderOcclusionMap, "Precipitation::RenderOcclusionMap");
		}

		bool EnsureDeferredLightsImplInstalled()
		{
			return EnsureDetourInstalled<DeferredLightsImpl_Hook>(
				g_lightsImplInstalled, RE::ID::DrawWorld::DeferredLightsImpl, "DrawWorld::DeferredLightsImpl");
		}

		constexpr std::size_t kShadowRenderVtableSlot = 10;

		// Render is slot 10 on every shadow light; refuse a layout that disagrees.
		template <class Hook>
		bool EnsureShadowRenderInstalled(
			bool& a_installed,
			const auto& a_vtable,
			REL::VariantID a_render,
			const char* a_name)
		{
			if (a_installed) {
				return true;
			}
			REL::Relocation<std::uintptr_t> vtable{ a_vtable[0] };
			const auto slot = vtable.address() + kShadowRenderVtableSlot * sizeof(std::uintptr_t);
			const auto expected = a_render.address();
			if (*reinterpret_cast<const std::uintptr_t*>(slot) != expected) {
				L->error("{} vtable slot {} is not Render ({:#x}); shadow render hook unavailable", a_name, kShadowRenderVtableSlot, expected);
				return false;
			}
			stl::write_vfunc<kShadowRenderVtableSlot, Hook>(a_vtable[0]);
			a_installed = Hook::func.address() != 0;
			if (!a_installed) {
				L->error("Hook failed on {}::Render", a_name);
				return false;
			}
			L->info("Hook installed on {}::Render (vtable slot {})", a_name, kShadowRenderVtableSlot);
			return true;
		}

		bool EnsureSunShadowRenderInstalled()
		{
			return EnsureDeferredLightsImplInstalled() &&
			       EnsureShadowRenderInstalled<SunShadowRender_Hook>(
					   g_sunShadowRenderInstalled,
					   RE::VTABLE::BSShadowDirectionalLight,
					   RE::ID::BSShadowDirectionalLight::Render,
					   "BSShadowDirectionalLight");
		}

		bool EnsureShadowLightRenderInstalled(ShadowLightKind a_kind)
		{
			switch (a_kind) {
			case ShadowLightKind::kDirectional:
				return EnsureSunShadowRenderInstalled();
			case ShadowLightKind::kFrustum:
				return EnsureShadowRenderInstalled<LocalShadowRender_Hook<ShadowLightKind::kFrustum, RE::BSShadowFrustumLight>>(
					g_frustumShadowRenderInstalled,
					RE::VTABLE::BSShadowFrustumLight,
					RE::ID::BSShadowFrustumLight::Render,
					"BSShadowFrustumLight");
			case ShadowLightKind::kParabolic:
				return EnsureShadowRenderInstalled<LocalShadowRender_Hook<ShadowLightKind::kParabolic, RE::BSShadowParabolicLight>>(
					g_parabolicShadowRenderInstalled,
					RE::VTABLE::BSShadowParabolicLight,
					RE::ID::BSShadowParabolicLight::Render,
					"BSShadowParabolicLight");
			}
			return false;
		}

		bool EnsureDeferredPrePassInstalled()
		{
			return EnsureDetourInstalled<DeferredPrePass_Hook>(
				g_prePassInstalled, RE::ID::DrawWorld::DeferredPrePass, "DrawWorld::DeferredPrePass");
		}

		bool EnsureDeferredCompositeInstalled()
		{
			return EnsureDetourInstalled<DeferredComposite_Hook>(
				g_compositeInstalled, RE::ID::DrawWorld::DeferredComposite, "DrawWorld::DeferredComposite");
		}

		bool EnsurePrepassHoldInstalled()
		{
			constexpr std::array kAnchors{
				CallSiteAnchor{
					.name = "DeferredPrePass -> world BSShaderAccumulator::RenderBatches",
					.function = RE::ID::DrawWorld::DeferredPrePass,
					.offset = { 0x36A, 0x371, 0x371 },
					.target = RE::ID::BSShaderAccumulator::RenderBatches },
				CallSiteAnchor{
					.name = "DeferredPrePass -> world BSShaderAccumulator::RenderOpaqueDecals",
					.function = RE::ID::DrawWorld::DeferredPrePass,
					.offset = { 0x384, 0x38B, 0x38B },
					.target = RE::ID::BSShaderAccumulator::RenderOpaqueDecals },
				CallSiteAnchor{
					.name = "BSBatchRenderer::RenderBatches -> RenderPassImpl",
					.function = RE::ID::BSBatchRenderer::RenderBatches,
					.offset = { 0xD0, 0x257, 0x257 },
					.target = RE::ID::BSBatchRenderer::RenderPassImpl }
			};
			return EnsureDeferredPrePassInstalled() &&
			       EnsureInstalled(g_prepassHoldInstalled, "world batch-4 render, bucket render and opaque decals (prepass hold)", [&] {
					   return InstallCallSiteHooks<WorldPrepassBatches_Hook, WorldOpaqueDecals_Hook, PrepassBucket_Hook>(kAnchors);
				   });
		}

		// Binds the selected alpha-test PS for one draw and restores the engine's.
		class ScopedAlphaTestPixelShader
		{
		public:
			ScopedAlphaTestPixelShader()
			{
				ID3D11PixelShader* shader = nullptr;
				for (const auto& entry : g_zPrepassPixelShaders) {
					if ((shader = entry.selector()))
						break;
				}
				_context = shader ? GetImmediateContext() : nullptr;
				if (!_context)
					return;
				_context->PSGetShader(_engineShader.put(), nullptr, nullptr);
				_context->PSSetShader(shader, nullptr, 0);
			}
			~ScopedAlphaTestPixelShader()
			{
				if (_context)
					_context->PSSetShader(_engineShader.get(), nullptr, 0);
			}

			ScopedAlphaTestPixelShader(const ScopedAlphaTestPixelShader&) = delete;
			ScopedAlphaTestPixelShader& operator=(const ScopedAlphaTestPixelShader&) = delete;

		private:
			ID3D11DeviceContext* _context = nullptr;
			winrt::com_ptr<ID3D11PixelShader> _engineShader;
		};

		// DoZPrePass alpha-test loops; the PS is bound once per loop.
		struct AlphaTestZPrepassDraw_Hook
		{
			static void thunk(
				RE::BSGraphics::RendererShadowState& a_state,
				void* a_data,
				std::uint64_t& a_vertexDesc,
				std::uint16_t& a_cullMode,
				std::uint16_t& a_depthBiasMode,
				void* a_samplers)
			{
				const ScopedAlphaTestPixelShader scope;
				func(a_state, a_data, a_vertexDesc, a_cullMode, a_depthBiasMode, a_samplers);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Inline merge-instanced alpha-test loop; ends in a context Draw.
		void STDMETHODCALLTYPE InstancedAlphaTestZPrepassDraw(ID3D11DeviceContext* a_context, UINT a_vertexCount, UINT a_start)
		{
			const ScopedAlphaTestPixelShader scope;
			a_context->Draw(a_vertexCount, a_start);
		}

		bool EnsureAlphaTestZPrepassDrawInstalled()
		{
			if (g_alphaZPrepassDrawInstalled)
				return true;
			constexpr CallSiteAnchor kFirstPersonDraw{
				.name = "DoZPrePass -> first-person alpha-test Z-prepass draw",
				.function = RE::ID::BSGraphics::Renderer::DoZPrePass,
				.offset = { 0x315, 0x314, 0x314 },
				.target = RE::ID::BSGraphics::RenderAlphaTestZPrePass
			};
			constexpr CallSiteAnchor kWorldDraw{
				.name = "DoZPrePass -> world alpha-test Z-prepass draw",
				.function = RE::ID::BSGraphics::Renderer::DoZPrePass,
				.offset = { 0x553, 0x553, 0x553 },
				.target = RE::ID::BSGraphics::RenderAlphaTestZPrePass
			};
			constexpr ContextCallSiteAnchor kInstancedDraw{
				.name = "DoZPrePass -> merge-instanced alpha-test ID3D11DeviceContext::Draw",
				.function = RE::ID::BSGraphics::Renderer::DoZPrePass,
				.offset = { 0xF61, 0x101A, 0x101A },
				.target = { 0x68 }
			};
			// Prove every site before patching any.
			const auto draws = ResolveSharedCallSites(std::array{ kFirstPersonDraw, kWorldDraw });
			if (!draws) {
				L->error("Alpha-test Z-prepass draw hook unavailable: {}", draws.error());
				return false;
			}
			const auto instanced = ResolveCallSite(kInstancedDraw);
			if (!instanced) {
				L->error("Alpha-test Z-prepass draw hook unavailable: {}", instanced.error());
				return false;
			}
			if (const auto redirected = RedirectContextCall(*instanced, reinterpret_cast<std::uintptr_t>(&InstancedAlphaTestZPrepassDraw)); !redirected) {
				L->error("Alpha-test Z-prepass draw hook unavailable: {}", redirected.error());
				return false;
			}
			for (const auto site : *draws)
				stl::write_thunk_call<AlphaTestZPrepassDraw_Hook>(site);
			g_alphaZPrepassDrawInstalled = true;
			L->info("Hooks installed on {}, {} and {}", kFirstPersonDraw.name, kWorldDraw.name, kInstancedDraw.name);
			return true;
		}

		bool EnsureWorldZPrepassDrawInstalled()
		{
			return EnsureCallSitesInstalled<WorldZPrepassDraw_Hook>(g_zPrepassDrawInstalled,
				std::array{ CallSiteAnchor{
					.name = "DoZPrePass -> world BSGraphics::RenderZPrePass",
					.function = RE::ID::BSGraphics::Renderer::DoZPrePass,
					.offset = { 0x429, 0x42A, 0x42A },
					.target = RE::ID::BSGraphics::RenderZPrePass } },
				"DoZPrePass world Z-prepass draw");
		}

		// FO4: SetDirtyStates is the native draw submission boundary on OG/NG/AE.
		bool EnsureDrawFlushInstalled()
		{
			return EnsureDetourInstalled<SetDirtyStates_Hook>(
				g_drawFlushInstalled, RE::ID::BSGraphics::SetDirtyStates, "BSGraphics::SetDirtyStates");
		}

		std::uintptr_t MakeCommandBufferDrawWitnessStub(void* a_handler, bool a_indexed) noexcept
		{
			auto* code = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
			if (!code)
				return 0;
			std::size_t size = 0;
			const auto emit = [&](std::initializer_list<std::uint8_t> a_bytes) {
				for (auto byte : a_bytes)
					code[size++] = byte;
			};
			emit({ 0x48, 0x83, 0xEC, 0x38 });
			emit({ 0x4C, 0x89, 0x7C, 0x24, 0x20 });
			emit({ 0x48, 0x89, 0x5C, 0x24, 0x28 });
			if (!a_indexed)
				emit({ 0x45, 0x31, 0xC9 });
			emit({ 0x48, 0xC7, 0x44, 0x24, 0x30, static_cast<std::uint8_t>(a_indexed ? 0x01 : 0x00), 0x00, 0x00, 0x00 });
			emit({ 0x48, 0xB8 });
			const auto target = reinterpret_cast<std::uint64_t>(a_handler);
			for (std::size_t i = 0; i < sizeof(target); ++i)
				code[size++] = static_cast<std::uint8_t>(target >> (i * 8));
			emit({ 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x38, 0xC3 });
			DWORD previousProtection{};
			if (!VirtualProtect(code, size, PAGE_EXECUTE_READ, &previousProtection)) {
				VirtualFree(code, 0, MEM_RELEASE);
				return 0;
			}
			FlushInstructionCache(GetCurrentProcess(), code, size);
			return reinterpret_cast<std::uintptr_t>(code);
		}

		bool InstallCommandBufferRecordDraws()
		{
			static bool installed = false;
			using Context = ID3D11DeviceContext;
			static std::uintptr_t indexedWitness = 0;
			static std::uintptr_t witness = 0;
			indexedWitness = indexedWitness ? indexedWitness :
			                                  MakeCommandBufferDrawWitnessStub(
												  reinterpret_cast<void*>(&CommandBufferDrawIndexedWitness), true);
			witness = witness ? witness :
			                    MakeCommandBufferDrawWitnessStub(
									reinterpret_cast<void*>(&CommandBufferDrawWitness), false);
			if (!indexedWitness || !witness)
				return false;
			const std::array redirects{
				ContextCallRedirect{
					.anchor = { .name = "ProcessCommandBuffer -> ID3D11DeviceContext::DrawIndexed",
						.function = RE::ID::BSGraphics::Renderer::ProcessCommandBuffer,
						.offset = { 0x919, 0x8F3, 0x8F3 },
						.target = { 0x60 } },
					.thunk = indexedWitness },
				ContextCallRedirect{
					.anchor = { .name = "ProcessCommandBuffer -> ID3D11DeviceContext::Draw",
						.function = RE::ID::BSGraphics::Renderer::ProcessCommandBuffer,
						.offset = { 0x96F, 0x943, 0x943 },
						.target = { 0x68 } },
					.thunk = witness }
			};
			return EnsureInstalled(installed, "command-buffer record draws", [&] {
				const auto result = RedirectContextCalls(redirects);
				face_transport::exact_draw::LogOGCommandBufferImage(result ? "after_call_redirects" : "call_redirects_failed");
				return result;
			});
		}

		template <DrawRoute Route, auto Draw>
		bool InstallDrawRoute(REL::VariantID a_id, const char* a_name)
		{
			using Hook = DrawRouteScope_Hook<Route, Draw>;
			return EnsureDetourInstalled<Hook>(Hook::installed, a_id, a_name);
		}

		bool EnsureCommandBufferRouteInstalled()
		{
			if (DrawRouteScope_Hook<DrawRoute::kCommandBuffer, &RE::BSGraphics::Renderer::ProcessCommandBuffer>::installed)
				return true;
			face_transport::exact_draw::LogOGCommandBufferImage("before_entry_detour");
			const bool installed = InstallDrawRoute<DrawRoute::kCommandBuffer, &RE::BSGraphics::Renderer::ProcessCommandBuffer>(
				RE::ID::BSGraphics::Renderer::ProcessCommandBuffer, "ProcessCommandBuffer");
			face_transport::exact_draw::LogOGCommandBufferImage(installed ? "after_entry_detour" : "entry_detour_failed");
			return installed;
		}

		bool InstallDrawRoutes()
		{
			using Renderer = RE::BSGraphics::Renderer;
			namespace ID = RE::ID::BSGraphics::Renderer;
			return InstallDrawRoute<DrawRoute::kTriShape, &Renderer::DrawTriShape>(
					   ID::DrawTriShape, "DrawTriShape") &&
			       InstallDrawRoute<DrawRoute::kTriShapeIndexed, &Renderer::DrawTriShapeIndexed>(
					   ID::DrawTriShapeIndexed, "DrawTriShapeIndexed") &&
			       InstallDrawRoute<DrawRoute::kTriShapeLargeIndices, &Renderer::DrawTriShapeLargeIndices>(
					   ID::DrawTriShapeLargeIndices, "DrawTriShapeLargeIndices") &&
			       InstallDrawRoute<DrawRoute::kInstancedTriShape, &Renderer::DrawInstancedTriShape>(
					   ID::DrawInstancedTriShape, "DrawInstancedTriShape") &&
			       InstallDrawRoute<DrawRoute::kDynamicTriShape, &Renderer::DrawDynamicTriShape>(
					   ID::DrawDynamicTriShape, "DrawDynamicTriShape") &&
			       InstallDrawRoute<DrawRoute::kParticleShaderTriShape, &Renderer::DrawParticleShaderTriShape>(
					   ID::DrawParticleShaderTriShape, "DrawParticleShaderTriShape") &&
			       EnsureCommandBufferRouteInstalled() &&
			       InstallCommandBufferRecordDraws();
		}

		void InstallDeferredDrawAnchor()
		{
			if (g_deferredDrawAnchorInstalled) {
				return;
			}
			if (!InstallDrawRoutes() || !EnsureDrawFlushInstalled()) {
				L->error("Deferred draw anchor unavailable");
				return;
			}
			g_deferredDrawAnchorInstalled = true;
			L->info("Hooks installed on engine draw routes and SetDirtyStates (deferred draw anchor)");
			// One startup-only diagnostic after existing route IDs have resolved.
			// Failure must not change feature activation or the original hooks.
			try {
				face_transport::exact_draw::LogRuntimePreflight();
			} catch (const std::exception& e) {
				L->warn("Exact draw preflight failed: {}; install_permitted=false", e.what());
			} catch (...) {
				L->warn("Exact draw preflight failed; install_permitted=false");
			}
		}
	}

	bool HasOGReplaySlotDiagnostic() noexcept
	{
		return OGReplaySlotDiagnostic::Available();
	}

	void SetOGReplaySlotSampling(bool a_arm) noexcept
	{
		g_replaySlotDeadline.store(a_arm ? GetTickCount64() + 5000 : 0);
		g_replaySlotSampling.Reset(a_arm ? 64 : 0);
	}

	bool EnsureDeferredDrawAnchorInstalled()
	{
		if (!RegistrationAllowed("DeferredDrawAnchor"))
			return false;
		InstallDeferredDrawAnchor();
		return g_deferredDrawAnchorInstalled;
	}

	bool EnsureDrawProfilingInstalled()
	{
		if (g_drawProfilingInstalled)
			return true;
		if (!RegistrationAllowed("DrawProfiling") || !EnsureDrawFlushInstalled())
			return false;
		g_drawProfilingInstalled = true;
		return true;
	}

	bool RenderHookRegistrationAllowed(const char* a_where)
	{
		return RegistrationAllowed(a_where);
	}

#define CS_DEFINE_HOOK(Callback, name, point, ...)                                    \
	bool name(__VA_ARGS__ Callback callback, HookPriority priority)                   \
	{                                                                                 \
		return Register(point, std::move(callback), priority, nullptr);               \
	}                                                                                 \
	bool name(Feature& a_owner, __VA_ARGS__ Callback callback, HookPriority priority) \
	{                                                                                 \
		return Register(point, std::move(callback), priority, &a_owner);              \
	}
#define CS_DEFINE_RENDER_HOOK(name, point, ...) CS_DEFINE_HOOK(RenderHookCallback, name, point, __VA_ARGS__)

	CS_DEFINE_RENDER_HOOK(RegisterPostDeferredPrePass, g_postDeferredPrePass)
	CS_DEFINE_RENDER_HOOK(RegisterPreDeferredPrePass, g_preDeferredPrePass)
	CS_DEFINE_RENDER_HOOK(RegisterPreDeferredLightsImpl, g_preDeferredLightsImpl)
	CS_DEFINE_RENDER_HOOK(RegisterPostDeferredLightsImpl, g_postDeferredLightsImpl)
	CS_DEFINE_RENDER_HOOK(RegisterPreDeferredComposite, g_preDeferredComposite)
	CS_DEFINE_RENDER_HOOK(RegisterPostDeferredComposite, g_postDeferredComposite)
	CS_DEFINE_RENDER_HOOK(RegisterPreSecondDeferredComposite, g_preSecondDeferredComposite)
	CS_DEFINE_RENDER_HOOK(RegisterPreWaterUpdate, g_preWaterUpdate)
	CS_DEFINE_RENDER_HOOK(RegisterPostWaterUpdate, g_postWaterUpdate)
	CS_DEFINE_RENDER_HOOK(RegisterPreCommandBufferReplay, g_preCommandBufferReplay)
	CS_DEFINE_RENDER_HOOK(RegisterPostCommandBufferReplay, g_postCommandBufferReplay)

	bool RegisterCommandBufferReplayRecordsObserver(
		Feature& a_owner, CommandBufferReplayRecordsCallback a_callback, void* a_context) noexcept
	{
		if (!a_callback || !RegistrationAllowed("CommandBufferReplayRecords") || !EnsureCommandBufferRouteInstalled() ||
			g_commandBufferReplayRecordsObserverCount == g_commandBufferReplayRecordsObservers.size())
			return false;
		if (std::ranges::any_of(std::span(g_commandBufferReplayRecordsObservers).first(g_commandBufferReplayRecordsObserverCount), [&](const auto& observer) {
				return observer.owner == &a_owner || observer.context == a_context;
			}))
			return false;
		g_commandBufferReplayRecordsObservers[g_commandBufferReplayRecordsObserverCount++] = { a_callback, a_context, &a_owner };
		return true;
	}

	std::optional<std::uint32_t> GetCurrentCommandBufferReplayDrawOrdinal() noexcept
	{
		if (!t_commandBufferReplayDrawState.active || t_commandBufferReplayDrawState.overflow ||
			t_commandBufferReplayDrawState.ordinal == 0)
			return std::nullopt;
		return t_commandBufferReplayDrawState.ordinal - 1;
	}

	void UpdateCommandBufferEyeRecord(const void* a_record, const void* a_nativePixel) noexcept
	{
		PublishCommandBufferEyeRecord(a_record, a_nativePixel);
	}

	CS_DEFINE_RENDER_HOOK(RegisterPreShadowLightRender, g_preShadowLightRender[static_cast<std::size_t>(a_kind)], ShadowLightKind a_kind, )
	CS_DEFINE_RENDER_HOOK(RegisterPostShadowLightRender, g_postShadowLightRender[static_cast<std::size_t>(a_kind)], ShadowLightKind a_kind, )
	CS_DEFINE_RENDER_HOOK(RegisterPostResetState, g_postResetState)
	CS_DEFINE_RENDER_HOOK(RegisterPostForwardSky, g_postForwardSky)
	CS_DEFINE_RENDER_HOOK(RegisterPreImagespace, g_preImagespace)
	CS_DEFINE_RENDER_HOOK(RegisterPreInterface, g_preInterface)
	CS_DEFINE_RENDER_HOOK(RegisterPostImagespace, g_postImagespace)
	CS_DEFINE_RENDER_HOOK(RegisterPostSunShadowRender, g_postSunShadowRender)
	CS_DEFINE_RENDER_HOOK(RegisterPrePrecipitationOcclusion, g_prePrecipitationOcclusion)
	CS_DEFINE_RENDER_HOOK(RegisterPostPrecipitationOcclusion, g_postPrecipitationOcclusion)

	CS_DEFINE_HOOK(LocalShadowLightCallback, RegisterPostLocalShadowLightRender, g_postLocalShadowLightRender)

#undef CS_DEFINE_RENDER_HOOK
#undef CS_DEFINE_HOOK

	static bool RegisterPrepassHold(
		PrepassBucketPredicate a_predicate,
		HeldPrepassBucketsCallback a_replay,
		HookPriority a_priority,
		Feature* a_owner)
	{
		if (!RegistrationAllowed("WorldPrepassHold") || !EnsurePrepassHoldInstalled())
			return false;
		InsertByPriority(g_prepassHolds, PrepassHold{ a_priority, a_predicate, std::move(a_replay), {}, a_owner });
		return true;
	}

	bool RegisterWorldPrepassHold(
		PrepassBucketPredicate a_predicate,
		HeldPrepassBucketsCallback a_replay,
		HookPriority a_priority)
	{
		return RegisterPrepassHold(a_predicate, std::move(a_replay), a_priority, nullptr);
	}

	bool RegisterWorldPrepassHold(
		Feature& a_owner,
		PrepassBucketPredicate a_predicate,
		HeldPrepassBucketsCallback a_replay,
		HookPriority a_priority)
	{
		return RegisterPrepassHold(a_predicate, std::move(a_replay), a_priority, &a_owner);
	}

	void face_transport::ReportImmediateTerrainDraw(bool a_executed) noexcept
	{
		ObserveParallaxFaceTransportTerrainEvent(a_executed ? TerrainEvent::kExecuted : TerrainEvent::kExecutionRejected);
		if (!a_executed)
			NotifyParallaxFaceTransportUnsupportedWriter(WriterVetoReason::kTerrainExecutionRejected);
	}

	void face_transport::InvalidateImmediateTerrainDraw() noexcept
	{
		if (t_immediateTerrainQueue && t_immediateTerrainQueue->InvalidateCaptured())
			ReportImmediateTerrainDraw(false);
	}

	bool face_transport::HasPendingImmediateTerrainDraw() noexcept
	{
		return t_immediateTerrainQueue && t_immediateTerrainQueue->Pending();
	}

	std::optional<face_transport::ImmediateTerrainDraw> face_transport::TakeImmediateTerrainDraw(
		ID3D11DeviceContext* a_context, std::optional<exact_draw::Site> a_site, exact_draw::Method a_method) noexcept
	{
		if (!t_immediateTerrainQueue)
			return std::nullopt;
		const auto* pending = t_immediateTerrainQueue->Pending();
		if (!pending)
			return std::nullopt;
		const auto lease = GetExactDrawWritingLease(a_context);
		winrt::com_ptr<ID3D11PixelShader> actualPS;
		UINT classes = 0;
		if (a_context && a_context == pending->request.context)
			a_context->PSGetShader(actualPS.put(), nullptr, &classes);
		const bool matches = a_site && exact_draw::RouteMatches(ExactRoute(t_drawRoute), *a_site, a_method) &&
		                     lease && *lease == pending->lease && a_context == pending->request.context &&
		                     actualPS && actualPS.get() == pending->expectedPS.get() && classes == 0;
		auto result = t_immediateTerrainQueue->Take(matches);
		if (!result)
			ReportImmediateTerrainDraw(false);
		return result;
	}

	bool face_transport::CompleteImmediateTerrainDraw(const ImmediateTerrainDraw& a_draw) noexcept
	{
		if (!t_immediateTerrainQueue || a_draw.owner != t_immediateTerrainQueue)
			return false;
		const auto lease = GetExactDrawWritingLease(a_draw.request.context);
		winrt::com_ptr<ID3D11PixelShader> actualPS;
		UINT classes = 0;
		a_draw.request.context->PSGetShader(actualPS.put(), nullptr, &classes);
		return t_immediateTerrainQueue->Complete(exact_draw::IsCOMDrawObservationInstalled() &&
												 lease && *lease == a_draw.lease && classes == 0 &&
												 actualPS.get() == a_draw.expectedPS.get());
	}

	bool QueueTerrainColorInvalidation(const face_transport::ColorInvalidationRequest& a_request) noexcept
	{
		using face_transport::TerrainEvent;
		if (face_transport::exact_draw::IsImmediateRoute(ExactRoute(t_drawRoute))) {
			if (!face_transport::exact_draw::IsCOMDrawObservationInstalled() || !t_immediateTerrainQueue ||
				!ActiveShaderInjectionVariantHasDefine(ShaderInjectionTarget::kDeferredPrepass, "FO4_TERRAIN_BLENDING")) {
				ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueueWrongRoute);
				return false;
			}
			const auto lease = GetExactDrawWritingLease(a_request.context);
			if (!lease || lease->payloadView != a_request.target || !a_request.shader || !a_request.blend ||
				!a_request.depth || !a_request.objectDepth || !a_request.colorConstants) {
				ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueueNoScope);
				return false;
			}
			winrt::com_ptr<ID3D11PixelShader> expectedPS;
			UINT classes = 0;
			a_request.context->PSGetShader(expectedPS.put(), nullptr, &classes);
			if (!expectedPS || classes || !t_immediateTerrainQueue->Queue({ a_request, *lease, std::move(expectedPS), t_immediateTerrainQueue })) {
				face_transport::InvalidateImmediateTerrainDraw();
				ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueueOccupied);
				return false;
			}
			ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueued);
			return true;
		}
		if (t_drawRoute != DrawRoute::kCommandBufferRecord) {
			ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueueWrongRoute);
			return false;
		}
		if (!t_colorInvalidationRequest) {
			ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueueNoScope);
			return false;
		}
		if (t_colorInvalidationRequest->context) {
			ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueueOccupied);
			return false;
		}
		*t_colorInvalidationRequest = a_request;
		ObserveParallaxFaceTransportTerrainEvent(TerrainEvent::kQueued);
		return true;
	}

	void ReplayHeldPrepassBucket(const HeldPrepassBucket& a_bucket)
	{
		PrepassBucket_Hook::func(a_bucket.renderer, a_bucket.head, a_bucket.technique, a_bucket.alpha);
	}

	bool RegisterAlphaTestZPrepassPixelShader(ZPrepassPixelShaderSelector a_selector, HookPriority a_priority)
	{
		if (!RegistrationAllowed("AlphaTestZPrepassPixelShader") || !EnsureAlphaTestZPrepassDrawInstalled())
			return false;
		InsertByPriority(g_zPrepassPixelShaders, ZPrepassPixelShaderSelection{ a_priority, a_selector });
		return true;
	}

	bool RegisterWorldZPrepassVertexShader(ZPrepassVertexShaderSelector a_selector, HookPriority a_priority)
	{
		if (!RegistrationAllowed("WorldZPrepassVertexShader") || !EnsureWorldZPrepassDrawInstalled())
			return false;
		InsertByPriority(g_zPrepassShaders, ZPrepassShaderSelection{ a_priority, a_selector });
		return true;
	}

}
