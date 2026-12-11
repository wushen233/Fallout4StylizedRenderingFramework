#include "Render/NativeEyeIdentity.h"
#include "Render/ShaderInjection.h"

#include "Log.h"
#include "LogThrottle.h"
#include "Render/Engine.h"
#include "Render/ExactDrawWriterRuntime.h"
#include "Render/FaceSdfShaderBindingContract.h"
#include "Render/FaceTransportPublicationContract.h"
#include "Render/ForwardDraw.h"
#include "Render/ImmediateTerrainDraw.h"
#include "Render/PrepassExtraTargets.h"
#include "Render/RendererContext.h"
#include "Render/RuntimeCallback.h"
#include "Render/ShaderInjectionInternal.h"
#include "Render/ShaderSubclassHooks.h"
#include "Render/SharedData.h"
#include "Render/SubstrateSlots.h"
#include "Telemetry/Telemetry.h"
#include "Utils/CSUtil.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <d3d11.h>
#include <d3d11_1.h>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>

namespace cs::engine
{
	using namespace injection;

	namespace
	{
		auto* L = cs::log::Get("cs.render.shaderinjection");

		thread_local ScopedShaderInjectionBindings* t_bindings = nullptr;
		thread_local std::uint16_t t_samplerMask = UINT16_MAX;
		thread_local ShaderInjectionDrawMetrics t_drawMetrics;
		thread_local bool t_drawFrameStarted = false;
		std::mutex g_drawMetricsMutex;
		ShaderInjectionDrawMetrics g_completedDrawMetrics;
		ShaderStage ActiveBindingStage() noexcept
		{
			return t_bindings ? t_bindings->GetStage() : ShaderStage::kPixel;
		}

		// Engine-facts: PS shadow state owns t0-t15/s0-s15 and b0-b2/b12/b13 only.
		constexpr bool EngineOwnsPixelSlot(ShaderResourceType a_type, UINT a_slot) noexcept
		{
			switch (a_type) {
			case ShaderResourceType::kShaderResource:
				return a_slot < 16;
			case ShaderResourceType::kConstantBuffer:
				return a_slot <= 2 || a_slot == 12 || a_slot == 13;
			default:
				return true;
			}
		}

		// Engine-unowned pixel slots persist, so they bind through the change cache.
		bool UsesDrawBindingCache(ShaderResourceType a_type, UINT a_start, UINT a_count) noexcept
		{
			if (ActiveBindingStage() != ShaderStage::kPixel)
				return false;
			for (UINT slot = a_start; slot < a_start + a_count; ++slot)
				if (EngineOwnsPixelSlot(a_type, slot))
					return false;
			return true;
		}

		// One restore call per contiguous slot run; releases each capture.
		template <class Entry>
		std::uint32_t RestoreRuns(ID3D11DeviceContext* a_context, ShaderStage a_stage, std::span<Entry> a_entries) noexcept
		{
			std::array<decltype(Entry::value), D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> values{};
			std::uint32_t calls = 0;
			for (std::size_t i = 0; i < a_entries.size();) {
				std::size_t run = 0;
				while (i + run < a_entries.size() && a_entries[i + run].slot == a_entries[i].slot + run) {
					values[run] = a_entries[i + run].value;
					++run;
				}
				SetStageBindings(a_context, a_stage, a_entries[i].slot, static_cast<UINT>(run), values.data());
				for (std::size_t j = 0; j < run; ++j)
					if (values[j])
						values[j]->Release();
				++calls;
				i += run;
			}
			return calls;
		}

		void CaptureBindings(ID3D11DeviceContext* a_context, ShaderResourceType a_type, UINT a_start, UINT a_count) noexcept
		{
			if (!t_bindings)
				return;
			for (UINT slot = a_start; slot < a_start + a_count; ++slot) {
				t_bindings->Capture(a_context, a_type, slot);
			}
		}

		// PS samplers left bound across draws; the engine's dirty mask restores them.
		struct SamplerOverrides
		{
			std::uint16_t mask = 0;
			std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> values{};
		};

		// Logical outputs; the engine leaves DIRTY_RENDERTARGET set when unchanged.
		using RE::BSGraphics::RendererShadowState;
		constexpr std::size_t kOutputStateBegin = offsetof(RendererShadowState, readOnlyDepth);
		constexpr std::size_t kOutputStateEnd = offsetof(RendererShadowState, currentRenderTargetIndex);
		static_assert(offsetof(RendererShadowState, renderTargets) > kOutputStateBegin &&
					  offsetof(RendererShadowState, setDepthStencilMode) < kOutputStateEnd);
		using OutputState = std::array<std::byte, kOutputStateEnd - kOutputStateBegin>;
		thread_local std::optional<OutputState> t_committedOutputs;

		bool OutputsChanged(const RendererShadowState& a_state) noexcept
		{
			OutputState current;
			std::memcpy(current.data(), reinterpret_cast<const std::byte*>(&a_state) + kOutputStateBegin, current.size());
			if (t_committedOutputs == current)
				return false;
			t_committedOutputs = current;
			return true;
		}

		struct ResolvedBinding;

		// Last binding SetShaders resolved on this thread; null when unknown.
		thread_local const ResolvedBinding* t_bound = nullptr;

		// Borrowed only while the existing scoped MSS replacement owns the PS.
		struct SemanticEyeWriterScope
		{
			ID3D11DeviceContext* context{};
			ID3D11PixelShader* generic{};
			ID3D11PixelShader* eye{};
		};
		thread_local SemanticEyeWriterScope t_eyeWriterScope;

		// The engine draw flush whose injection dispatch is running.
		struct EngineDrawFlushState
		{
			NativeVariant* variant = nullptr;
			// PS sampler slots the engine resubmits during this flush.
			std::uint16_t resubmitted = 0;
			std::uint16_t requested = 0;
		};

		thread_local SamplerOverrides t_samplerOverrides;
		thread_local EngineDrawFlushState t_engineFlush;
		std::atomic_bool g_engineSamplerRestore{ true };

		RE::BSGraphics::RendererShadowState* GetEngineShadowState() noexcept
		{
			auto* context = GetActiveContext();
			return context ? &context->shadowState : nullptr;
		}

		void ReleaseSamplerOverrides(RE::BSGraphics::RendererShadowState* a_state) noexcept
		{
			if (!t_samplerOverrides.mask)
				return;
			if (a_state)
				a_state->psSamplerModifiedBits |= t_samplerOverrides.mask;
			t_samplerOverrides = {};
		}

		void BindEngineFlushSampler(EngineDrawFlushState& a_flush, ID3D11DeviceContext* a_context, UINT a_slot, ID3D11SamplerState* a_sampler) noexcept
		{
			auto& overrides = t_samplerOverrides;
			const auto bit = static_cast<std::uint16_t>(1u << a_slot);
			a_flush.requested |= bit;
			if ((overrides.mask & bit) && overrides.values[a_slot] == a_sampler && !(a_flush.resubmitted & bit))
				return;
			a_context->PSSetSamplers(a_slot, 1, &a_sampler);
			RecordShaderInjectionD3DBinds();
			overrides.mask |= bit;
			overrides.values[a_slot] = a_sampler;
		}
	}

	void BindInjectionShaderResources(ID3D11DeviceContext* a_context, UINT a_start, UINT a_count, ID3D11ShaderResourceView* const* a_values) noexcept
	{
		if (UsesDrawBindingCache(ShaderResourceType::kShaderResource, a_start, a_count)) {
			RecordShaderInjectionD3DBinds(BindDrawShaderResources(a_context, ShaderStage::kPixel, a_start, a_count, a_values));
			return;
		}
		CaptureBindings(a_context, ShaderResourceType::kShaderResource, a_start, a_count);
		SetStageBindings(a_context, ActiveBindingStage(), a_start, a_count, a_values);
		RecordShaderInjectionD3DBinds();
	}

	void BindInjectionSamplers(ID3D11DeviceContext* a_context, UINT a_start, UINT a_count, ID3D11SamplerState* const* a_values) noexcept
	{
		for (UINT slot = a_start; slot < a_start + a_count; ++slot) {
			const bool pixel = ActiveBindingStage() == ShaderStage::kPixel;
			if (pixel && (t_samplerMask & (1u << slot)) == 0)
				continue;
			if (pixel && t_engineFlush.variant) {
				BindEngineFlushSampler(t_engineFlush, a_context, slot, a_values[slot - a_start]);
			} else if (t_bindings) {
				t_bindings->BindSampler(a_context, slot, a_values[slot - a_start]);
			} else {
				a_context->PSSetSamplers(slot, 1, &a_values[slot - a_start]);
				RecordShaderInjectionD3DBinds();
			}
		}
	}

	void BindInjectionConstantBuffers(ID3D11DeviceContext* a_context, UINT a_start, UINT a_count, ID3D11Buffer* const* a_values) noexcept
	{
		if (UsesDrawBindingCache(ShaderResourceType::kConstantBuffer, a_start, a_count)) {
			RecordShaderInjectionD3DBinds(BindDrawConstantBuffers(a_context, ShaderStage::kPixel, a_start, a_count, a_values));
			return;
		}
		CaptureBindings(a_context, ShaderResourceType::kConstantBuffer, a_start, a_count);
		SetStageBindings(a_context, ActiveBindingStage(), a_start, a_count, a_values);
		RecordShaderInjectionD3DBinds();
	}

	void CaptureShaderInjectionBlendState(ID3D11DeviceContext* a_context) noexcept
	{
		CaptureBindings(a_context, ShaderResourceType::kBlendState, 0, 1);
	}

	void CaptureShaderInjectionRenderTargets(ID3D11DeviceContext* a_context) noexcept
	{
		CaptureBindings(a_context, ShaderResourceType::kRenderTarget, 0, 1);
	}

	void OverrideInjectionFrameShaderResource(ID3D11DeviceContext* a_context, UINT a_slot, ID3D11ShaderResourceView* a_value) noexcept
	{
		if (!t_bindings)
			return;
		t_bindings->Capture(a_context, ShaderResourceType::kShaderResource, a_slot, true);
		a_context->PSSetShaderResources(a_slot, 1, &a_value);
		RecordShaderInjectionD3DBinds();
	}

	void InvalidateShaderInjectionBindings() noexcept
	{
		face_transport::InvalidateImmediateTerrainDraw();
		face_transport::exact_draw::RuntimeWriterScope::InvalidateCaptured();
		InvalidateFrameBindings();
		ReleaseSamplerOverrides(GetEngineShadowState());
		t_bound = nullptr;
	}

	void ClearBoundShaderBinding() noexcept
	{
		face_transport::InvalidateImmediateTerrainDraw();
		face_transport::exact_draw::RuntimeWriterScope::InvalidateCaptured();
		t_bound = nullptr;
	}

	void BeginShaderInjectionFrame(std::uint32_t a_frame) noexcept
	{
		if (t_drawFrameStarted && t_drawMetrics.frame == a_frame)
			return;
		if (g_collectMetrics.load(std::memory_order_relaxed)) {
			std::scoped_lock lock(g_drawMetricsMutex);
			t_drawMetrics.frameBindings = GetFrameBindingMetrics();
			g_completedDrawMetrics = t_drawMetrics;
		}
		const bool collect = telemetry::pump::Enabled();
		g_collectMetrics.store(collect, std::memory_order_relaxed);
		t_drawMetrics = { .frame = a_frame };
		ResetFrameBindings(collect);
		ReleaseSamplerOverrides(GetEngineShadowState());
		t_committedOutputs.reset();
		t_drawFrameStarted = true;
	}

	void RecordShaderInjectionD3DBinds(std::uint32_t a_count) noexcept
	{
		if (t_bindings && ActiveBindingStage() == ShaderStage::kPixel)
			Tally(t_drawMetrics.d3dBinds, a_count);
	}

	ShaderStage GetActiveShaderInjectionStage() noexcept
	{
		return ActiveBindingStage();
	}

	ScopedShaderInjectionBindings::ScopedShaderInjectionBindings(ShaderStage a_stage) noexcept :
		_stage(a_stage),
		_previous(std::exchange(t_bindings, this))
	{}

	ScopedShaderInjectionBindings::~ScopedShaderInjectionBindings() noexcept
	{
		RestoreCompositeSlots();
		const auto finish = [this] {
			t_bindings = _previous;
			if (_stage == ShaderStage::kPixel && (!_previous || _previous->GetStage() != ShaderStage::kPixel))
				Tally(t_drawMetrics.scopes);
		};
		if (!_context) {
			finish();
			return;
		}
		std::uint32_t calls = 0;
		if (_targetsCaptured) {
			_context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, _targets, _depth);
			for (auto* target : _targets)
				if (target)
					target->Release();
			if (_depth)
				_depth->Release();
			++calls;
		}
		if (_blendCaptured) {
			_context->OMSetBlendState(_blend, _blendFactor, _sampleMask);
			if (_blend)
				_blend->Release();
			++calls;
		}
		calls += RestoreRuns(_context, _stage, std::span(_buffers).first(_bufferCount));
		calls += RestoreRuns(_context, _stage, std::span(_resources).first(_resourceCount));
		calls += RestoreRuns(_context, _stage, std::span(_samplers).first(_samplerCount));
		if (_stage == ShaderStage::kPixel) {
			Tally(t_drawMetrics.restores, _bufferCount + _resourceCount + _samplerCount + (_blendCaptured ? 1u : 0u));
			Tally(t_drawMetrics.d3dBinds, calls);
		}
		finish();
	}

	void ScopedShaderInjectionBindings::Capture(
		ID3D11DeviceContext* a_context, ShaderResourceType a_type, std::uint32_t a_slot, bool a_frameOwned) noexcept
	{
		if (!a_context)
			return;
		if (!_context)
			_context = a_context;
		{
			if (!a_frameOwned && _stage == ShaderStage::kPixel && !EngineOwnsPixelSlot(a_type, a_slot))
				return;
			if (a_type == ShaderResourceType::kRenderTarget && !_targetsCaptured) {
				_context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, _targets, &_depth);
				_targetsCaptured = true;
				if (_stage == ShaderStage::kPixel)
					Tally(t_drawMetrics.captures);
			}
			if (a_type == ShaderResourceType::kBlendState && !_blendCaptured) {
				_context->OMGetBlendState(&_blend, _blendFactor, &_sampleMask);
				_blendCaptured = true;
				if (_stage == ShaderStage::kPixel)
					Tally(t_drawMetrics.captures);
			}
			if (a_type == ShaderResourceType::kShaderResource &&
				std::ranges::none_of(std::span(_resources).first(_resourceCount), [&](const auto& r) { return r.slot == a_slot; })) {
				auto& resource = _resources[_resourceCount++];
				resource = { a_slot, nullptr };
				if (_stage == ShaderStage::kPixel)
					Tally(t_drawMetrics.captures);
				GetStageBindings(_context, _stage, a_slot, 1, &resource.value);
			} else if (a_type == ShaderResourceType::kConstantBuffer &&
					   std::ranges::none_of(std::span(_buffers).first(_bufferCount), [&](const auto& b) { return b.slot == a_slot; })) {
				auto& buffer = _buffers[_bufferCount++];
				buffer = { a_slot, nullptr };
				if (_stage == ShaderStage::kPixel)
					Tally(t_drawMetrics.captures);
				GetStageBindings(_context, _stage, a_slot, 1, &buffer.value);
			}
		}
	}

	void ScopedShaderInjectionBindings::BindSampler(
		ID3D11DeviceContext* a_context, std::uint32_t a_slot, ID3D11SamplerState* a_sampler) noexcept
	{
		auto samplers = std::span(_samplers).first(_samplerCount);
		const auto found = std::ranges::find(samplers, a_slot, &Sampler::slot);
		auto* binding = found == samplers.end() ? nullptr : &*found;
		if (!binding) {
			ID3D11SamplerState* original = nullptr;
			GetStageBindings(a_context, _stage, a_slot, 1, &original);
			if (original == a_sampler) {
				if (original)
					original->Release();
				return;
			}
			_context = a_context;
			binding = &_samplers[_samplerCount++];
			*binding = { a_slot, original, original };
			if (_stage == ShaderStage::kPixel)
				Tally(t_drawMetrics.captures);
		}
		if (binding->current == a_sampler)
			return;
		// No engine flush; the override is undone after this draw.
		SetStageBindings(a_context, _stage, a_slot, 1, &a_sampler);
		binding->current = a_sampler;
		RecordShaderInjectionD3DBinds();
	}

	ShaderInjectionDrawMetrics injection::CompletedDrawMetrics() noexcept
	{
		std::scoped_lock lock(g_drawMetricsMutex);
		return g_completedDrawMetrics;
	}

	void injection::DispatchPublishedTarget(
		const PublishedTarget& a_target,
		ShaderStage a_stage,
		ID3D11DeviceContext* a_context) noexcept
	{
		auto& runtime = GetService().runtime[ToIndex(a_target.id)];
		for (const auto& bind : a_target.binds) {
			if ((bind.stages & ShaderStageBit(a_stage)) == 0)
				continue;
			if (bind.owner && !bind.whileDisabled && !bind.owner->IsEnabled())
				continue;
			render::RunRenderCallback(bind.owner, kTargets[ToIndex(a_target.id)].name, [&] {
				bind.callback(a_context);
				Tally(runtime.dispatches);
			});
		}
	}

	namespace
	{
		void DispatchTarget(
			const PublishedTarget& a_target,
			ID3D11DeviceContext* a_context,
			util::ShaderSamplerUse a_samplers) noexcept
		{
			const auto previousMask = std::exchange(t_samplerMask, a_samplers.declared);
			if (a_samplers.hostLinearClamp) {
				auto* sampler = render::GetLinearClampSampler();
				BindInjectionSamplers(a_context, render::kLinearClampSamplerSlot, 1, &sampler);
			}
			Tally(GetService().runtime[ToIndex(a_target.id)].draws);
			if (render::forward_draw::Covers(a_target.id))
				render::forward_draw::BindDescriptor(a_context);
			DispatchPublishedTarget(a_target, ShaderStage::kPixel, a_context);
			t_samplerMask = previousMask;
		}

		struct BindingKey
		{
			const void* vertex = nullptr;
			const void* pixel = nullptr;
			std::uint32_t vertexId = 0;
			std::uint32_t pixelId = 0;

			bool operator==(const BindingKey&) const = default;
		};

		struct BindingKeyHash
		{
			std::size_t operator()(const BindingKey& a_key) const noexcept
			{
				auto value = std::hash<const void*>{}(a_key.vertex);
				value = value * 131U + std::hash<const void*>{}(a_key.pixel);
				value = value * 131U + a_key.vertexId;
				return value * 131U + a_key.pixelId;
			}
		};

		// One SetShaders outcome; pending and disabled results are cached too.
		struct ResolvedBinding
		{
			NativeGraphicsShaderBinding native;
			NativeGraphicsShaderBinding replaced;
			std::shared_ptr<const NativeShaderFamilyContext> family;
			ShaderInjectionTarget target = ShaderInjectionTarget::kCount;
			std::uint32_t vertexId = 0;
			std::uint32_t pixelId = 0;
			std::uint8_t matches = 0;
			bool resolved = false;
			const PublishedTarget* published = nullptr;
			// Retain both variants only for stages actually substituted.
			std::shared_ptr<NativeVariant> vertexVariant;
			std::shared_ptr<NativeVariant> pixelVariant;
			std::array<PendingCompile, 2> pending;

			bool PendingDone() const noexcept
			{
				return std::ranges::any_of(pending, [](const auto& a_compile) {
					return a_compile.variant && a_compile.Done();
				});
			}
		};

		void ResolveBinding(const PublishedPlan* a_plan, ResolvedBinding& a_entry) noexcept
		{
			a_entry.resolved = true;
			a_entry.replaced = a_entry.native;
			a_entry.matches = 0;
			a_entry.published = nullptr;
			a_entry.vertexVariant.reset();
			a_entry.pixelVariant.reset();
			a_entry.pending = {};
			const auto& family = *a_entry.family;
			const auto& native = a_entry.native;
			try {
				const auto* target = a_plan ? FindPublishedTarget(*a_plan, family.target) : nullptr;
				if (!target)
					return;
				a_entry.published = target;
				const bool requiresGraphicsPair = std::ranges::any_of(target->contributions, [](const auto& contribution) {
					return contribution.requiresGraphicsPair;
				});
				std::size_t pendingCount = 0;
				const auto notePending = [&](AcquireOutcome& a_outcome) {
					if (a_outcome.pending.variant)
						a_entry.pending[pendingCount++] = std::move(a_outcome.pending);
				};

				AcquireOutcome vertex;
				AcquireOutcome pixel;
				if (native.vertex && native.vertex->id == a_entry.vertexId) {
					++a_entry.matches;
					if (auto* replacement =
							AcquireNativeReplacementWrapper<RE::BSGraphics::VertexShader, ID3D11VertexShader>(
								*a_plan, *target,
								NativeVariantKey{ family, ShaderStage::kVertex, a_entry.vertexId },
								native.vertex, &vertex)) {
						a_entry.replaced.vertex = replacement;
					}
					notePending(vertex);
				}
				if (native.pixel && native.pixel->id == a_entry.pixelId) {
					const NativeVariantKey pixelKey{ family, ShaderStage::kPixel, a_entry.pixelId, NativePixelForcesEarlyDepthStencil(native.pixel) };
					if (SemanticDynamicEyeEnabled())
						PrepareSemanticEyeVariant(*a_plan, *target, pixelKey);
					++a_entry.matches;
					if (auto* replacement =
							AcquireNativeReplacementWrapper<RE::BSGraphics::PixelShader, ID3D11PixelShader>(
								*a_plan, *target, pixelKey, native.pixel, &pixel)) {
						a_entry.replaced.pixel = replacement;
					}
					notePending(pixel);
				}
				// Host-added interpolators cannot pair a replacement with a native stage.
				if (requiresGraphicsPair && (a_entry.replaced.vertex == native.vertex || a_entry.replaced.pixel == native.pixel))
					a_entry.replaced = native;
				if (a_entry.replaced.vertex != native.vertex)
					a_entry.vertexVariant = std::move(vertex.variant);
				if (a_entry.replaced.pixel != native.pixel)
					a_entry.pixelVariant = std::move(pixel.variant);
			} catch (const std::exception& e) {
				a_entry.resolved = false;
				CS_LOG_EVERY_MS(
					L,
					2000,
					spdlog::level::warn,
					"Native shader descriptor routing failed: {}.",
					e.what());
			} catch (...) {
				a_entry.resolved = false;
				CS_LOG_EVERY_MS(
					L,
					2000,
					spdlog::level::warn,
					"Native shader descriptor routing failed.");
			}
		}

		// Per-thread so the per-draw path takes no lock; cleared when the epoch moves.
		struct BindingCache
		{
			std::uint64_t epoch = UINT64_MAX;
			// Keeps the targets that entries point into alive for the epoch.
			std::shared_ptr<const PublishedPlan> plan;
			std::unordered_map<BindingKey, ResolvedBinding, BindingKeyHash> entries;
		};
		thread_local BindingCache t_bindingCache;
	}

	NativeGraphicsShaderBinding ResolveNativeGraphicsShaderBinding(
		RE::BSShader* a_shader,
		std::uint32_t a_vertexShaderId,
		std::uint32_t a_pixelShaderId,
		RE::BSGraphics::VertexShader* a_nativeVertex,
		RE::BSGraphics::PixelShader* a_nativePixel) noexcept
	{
		const NativeGraphicsShaderBinding native{
			.vertex = a_nativeVertex,
			.pixel = a_nativePixel
		};
		auto& service = GetService();
		auto& cache = t_bindingCache;
		const auto epoch = service.bindingEpoch.load(std::memory_order_acquire);
		if (cache.epoch != epoch) {
			t_bound = nullptr;
			cache.entries.clear();
			cache.plan = service.published.load(std::memory_order_acquire);
			cache.epoch = epoch;
		}
		Tally(t_drawMetrics.bindResolves);
		const BindingKey key{ a_nativeVertex, a_nativePixel, a_vertexShaderId, a_pixelShaderId };
		bool miss = false;
		auto found = cache.entries.find(key);
		if (found == cache.entries.end()) {
			miss = true;
			try {
				ResolvedBinding fresh{ .native = native, .replaced = native, .family = FindShaderFamily(a_shader), .vertexId = a_vertexShaderId, .pixelId = a_pixelShaderId };
				if (fresh.family)
					fresh.target = fresh.family->target;
				found = cache.entries.emplace(key, std::move(fresh)).first;
			} catch (...) {
				t_bound = nullptr;
				return native;
			}
		}
		auto& entry = found->second;
		if (!entry.family || !ShaderEnabled(entry.target)) {
			if (miss)
				Tally(t_drawMetrics.bindResolveMisses);
			t_bound = nullptr;
			return native;
		}
		if (!entry.resolved || entry.PendingDone()) {
			miss = true;
			ResolveBinding(cache.plan.get(), entry);
		}
		if (miss)
			Tally(t_drawMetrics.bindResolveMisses);
		t_bound = &entry;
		auto& runtime = service.runtime[ToIndex(entry.target)];
		Tally(runtime.matches, entry.matches);
		Tally(runtime.substitutions, (entry.replaced.vertex != native.vertex) + (entry.replaced.pixel != native.pixel));
		return entry.replaced;
	}

	namespace
	{
		// The SetShaders binding, if the engine will still draw with it.
		const ResolvedBinding* FindBoundPixelBinding() noexcept
		{
			const auto* bound = t_bound;
			if (!bound || !bound->pixelVariant)
				return nullptr;
			// Direct state writes bypass SetShaders but not the shadow state.
			const auto* state = GetEngineShadowState();
			if (!state || state->currentPixelShader != bound->replaced.pixel)
				return nullptr;
			return bound;
		}
	}

	ScopedEngineDrawFlush::ScopedEngineDrawFlush(bool a_outputStateOnly, bool a_compute, bool a_dispatches) noexcept :
		_state(GetEngineShadowState())
	{
		if (!_state)
			return;
		using RE::BSGraphics::ShaderFlags;
		// Invalidate sets every flag after direct device work such as NVGodrays.
		const bool invalidated = _state->stateUpdateFlags == UINT32_MAX;
		if (invalidated || ((_state->stateUpdateFlags & std::to_underlying(ShaderFlags::DIRTY_RENDERTARGET)) && OutputsChanged(*_state)) || a_compute)
			InvalidateFrameBindings();
		// Output-only flushes skip the engine's slot masks.
		if (a_outputStateOnly || !g_engineSamplerRestore.load(std::memory_order_relaxed))
			return;
		const auto* bound = a_dispatches ? FindBoundPixelBinding() : nullptr;
		auto* variant = bound ? bound->pixelVariant.get() : nullptr;
		// Keep overrides this variant last requested; the engine restores the rest.
		auto& overrides = t_samplerOverrides;
		if (const auto release = static_cast<std::uint16_t>(overrides.mask & ~(variant ? variant->samplerRequests : 0))) {
			_released = release;
			_state->psSamplerModifiedBits |= release;
			overrides.mask &= static_cast<std::uint16_t>(~release);
		}
		if (variant) {
			_active = true;
			t_engineFlush = { .variant = variant, .resubmitted = static_cast<std::uint16_t>(_state->psSamplerModifiedBits) };
		}
	}

	ScopedEngineDrawFlush::~ScopedEngineDrawFlush() noexcept
	{
		const auto flush = _active ? std::exchange(t_engineFlush, {}) : EngineDrawFlushState{};
		if (!_state)
			return;
		if (_released && (_state->psSamplerModifiedBits & _released)) {
			// The flush used another shadow state; fall back to capture and restore.
			g_engineSamplerRestore.store(false, std::memory_order_relaxed);
			L->error("Engine sampler restore disabled: SetDirtyStates did not consume the dirtied PS sampler slots.");
		}
		if (!_active)
			return;
		flush.variant->samplerRequests = flush.requested;
		auto& overrides = t_samplerOverrides;
		// The engine resubmitted these slots over overrides this draw left unused.
		overrides.mask &= static_cast<std::uint16_t>(~(flush.resubmitted & ~flush.requested));
		if (const auto stale = static_cast<std::uint16_t>(overrides.mask & ~flush.requested)) {
			_state->psSamplerModifiedBits |= stale;
			overrides.mask &= static_cast<std::uint16_t>(~stale);
		}
	}

	namespace
	{
		struct WriterObservation
		{
			face_transport::WriterObservationKind kind{};
			ID3D11PixelShader* expectedPS{};
			std::uint8_t target{};
			std::uint32_t pixelId{};
		};

		WriterObservation CaptureWriterObservation(ID3D11DeviceContext* a_context, const ResolvedBinding* a_bound, bool a_observeWriter) noexcept
		{
			if (!a_observeWriter || !GetParallaxFaceTransportWritingRTV(a_context))
				return {};
			const bool recognizedPrepass = a_bound && a_bound->target == ShaderInjectionTarget::kDeferredPrepass;
			bool hasPayloadOutput = false;
			if (recognizedPrepass) {
				const auto& defines = a_bound->pixelVariant->effectiveDefines;
				hasPayloadOutput = defines.contains("FACE_SDF") || defines.contains("FACE_TRANSPORT_RGBA8") || defines.contains("EXTENDED_MATERIALS");
			}
			WriterObservation result;
			result.kind = face_transport::ClassifyWriterObservation(true, a_bound != nullptr, recognizedPrepass, hasPayloadOutput);
			using Kind = face_transport::WriterObservationKind;
			if (result.kind == Kind::kNonPrepass || result.kind == Kind::kPrepassCandidate) {
				if (a_bound->replaced.pixel)
					result.expectedPS = reinterpret_cast<ID3D11PixelShader*>(a_bound->replaced.pixel->shader);
				result.target = static_cast<std::uint8_t>(a_bound->target);
				result.pixelId = a_bound->pixelId;
			}
			// Always record a conservative veto BEFORE callbacks, including when
			// bounded sampling is exhausted or no replacement can dispatch.
			if (const auto reason = face_transport::WriterObservationVeto(result.kind))
				NotifyParallaxFaceTransportUnsupportedWriter(*reason);
			return result;
		}

		// Shadow sampling is bounded; a future coverage mode cannot inherit
		// this budget. No additional feature dispatch or GPU binding.
		std::optional<face_transport::exact_draw::FlushTicket> BeginExactWriterCapture(ID3D11DeviceContext* a_context) noexcept
		{
			using namespace face_transport::exact_draw;
			const auto route = RuntimeWriterScope::CurrentRoute();
			if (!IsImmediateRoute(route))
				return std::nullopt;
			const auto lease = GetExactDrawWritingLease(a_context);
			if (!lease)
				return std::nullopt;
			thread_local std::array<face_transport::OutputWitnessBudget, 7> budgets{};
			if (!budgets[static_cast<std::size_t>(route)].TryAcquire(lease->epoch))
				return std::nullopt;
			return RuntimeWriterScope::BeginFlush(*lease);
		}

		// Restore the existing outer vertex capture scope only for the
		// callback dispatch; its lifetime extends through the native draw.
		// Do not create a short-lived VS scope that restores b8/t68 early.
		void DispatchFaceSdfVertex(const ResolvedBinding& a_bound, ID3D11DeviceContext* a_context) noexcept
		{
			if (!a_context || a_bound.target != ShaderInjectionTarget::kDeferredPrepass || !a_bound.vertexVariant ||
				!a_bound.pixelVariant || !a_bound.replaced.vertex ||
				!face_transport::HasFaceSdfProfileInputs(a_bound.vertexVariant->effectiveDefines) ||
				!face_transport::HasFaceSdfProfileInputs(a_bound.pixelVariant->effectiveDefines))
				return;
			auto* vertexBindings = t_bindings ? t_bindings->GetPrevious() : nullptr;
			if (!t_bindings || t_bindings->GetStage() != ShaderStage::kPixel || !vertexBindings ||
				vertexBindings->GetStage() != ShaderStage::kVertex)
				return;
			winrt::com_ptr<ID3D11VertexShader> actualVS;
			UINT classes = 0;
			a_context->VSGetShader(actualVS.put(), nullptr, &classes);
			if (classes || actualVS.get() != reinterpret_cast<ID3D11VertexShader*>(a_bound.replaced.vertex->shader))
				return;
			const auto* variant = a_bound.vertexVariant.get();
			const util::ScopedValue stageScope{ t_bindings, vertexBindings };
			const util::ScopedValue variantScope{ t_activeVariant, variant };
			DispatchPublishedTarget(*a_bound.published, ShaderStage::kVertex, a_context);
		}

		// No feature callbacks, bindings or extra Draw calls in this observer.
		// The current caller still invokes it at the original flush/record point.
		void ObserveWriter(ID3D11DeviceContext* a_context, const WriterObservation& a_writer, bool a_recordDraw, bool a_matchedFace) noexcept
		{
			using Kind = face_transport::WriterObservationKind;
			if (a_writer.kind == Kind::kNonPrepass)
				ObserveParallaxFaceTransportNonPrepass(a_context, a_writer.expectedPS, a_writer.target, a_writer.pixelId, a_recordDraw);
			if (a_writer.kind == Kind::kPrepassCandidate && a_writer.expectedPS)
				ObserveParallaxFaceTransportOutputState(a_context, a_writer.expectedPS, a_recordDraw, a_matchedFace);
		}
	}

	void DispatchInjectionsForBoundPixelShader(
		ID3D11DeviceContext* a_context, bool a_observeWriter, bool a_recordDraw, bool a_captureExactWriter) noexcept
	{
		using namespace face_transport::exact_draw;
		const auto* bound = FindBoundPixelBinding();
		const auto writer = CaptureWriterObservation(a_context, bound, a_observeWriter);
		const auto ticket = a_captureExactWriter && a_observeWriter && !a_recordDraw ? BeginExactWriterCapture(a_context) : std::nullopt;
		RuntimeShaderRef owned;
		if (ticket && writer.expectedPS)
			owned.copy_from(writer.expectedPS);
		const bool prepassCandidate = writer.kind == face_transport::WriterObservationKind::kPrepassCandidate;
		face_transport::MatchedFaceDispatchScope matchedFace(prepassCandidate && writer.expectedPS ? a_context : nullptr);
		if (bound) {
			DispatchFaceSdfVertex(*bound, a_context);
			const auto* variant = bound->pixelVariant.get();
			const util::ScopedValue scope{ t_activeVariant, variant };
			DispatchTarget(*bound->published, a_context, variant->samplers.load(std::memory_order_relaxed));
			if (!a_recordDraw && bound->target == ShaderInjectionTarget::kBsdfComposite)
				BindSkinCompositeAmbient(a_context);
			StageFaceSdfMainWitness(a_context);
			StageFaceSdfShadowReceiver(a_context);
			if (bound->target == ShaderInjectionTarget::kBsdfLight && bound->pixelId == 0x01200202u && bound->replaced.pixel)
				ObserveSemanticEyeDirectionalConsumer(a_context, reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader), a_recordDraw);
		}
		// Feature callbacks may alter outputs, so sample after injection dispatch.
		ObserveWriter(a_context, writer, a_recordDraw, matchedFace.Matched());
		if (ticket) {
			const auto fresh = GetExactDrawWritingLease(a_context);
			if (fresh) {
				RuntimeWriterScope::FinishFlush(*ticket, { *fresh, writer.kind, std::move(owned), writer.target, writer.pixelId, matchedFace.Matched() });
			} else {
				RuntimeWriterScope::Invalidate();
			}
		}
	}
	void face_transport::exact_draw::ObserveExactDraw(void* a_context, std::uintptr_t a_originalTarget, std::uint32_t a_site, std::uint32_t a_method) noexcept
	{
		if (!a_originalTarget || a_site >= static_cast<std::uint32_t>(Site::kCount) || a_method > static_cast<std::uint32_t>(Method::kDrawIndexedInstanced)) {
			RuntimeWriterScope::Invalidate();
			return;
		}
		auto* context = static_cast<ID3D11DeviceContext*>(a_context);
		const auto lease = GetExactDrawWritingLease(context);
		if (!lease) {
			RuntimeWriterScope::Invalidate();
			return;
		}
		const auto site = static_cast<Site>(a_site);
		const auto token = RuntimeWriterScope::Take(site, static_cast<Method>(a_method), *lease);
		if (token)
			ReadExactWriterEvidence(context, site, *token);
	}

	void face_transport::exact_draw::ObserveCOMDraw(ID3D11DeviceContext* a_context, ID3D11DeviceContext* a_boundContext, std::uintptr_t a_originalTarget,
		RuntimeVersion a_version, std::uintptr_t a_imageBase, std::size_t a_imageSize, std::uintptr_t a_caller, Method a_method) noexcept
	{
		const auto route = RuntimeWriterScope::CurrentRoute();
		if (!IsImmediateRoute(route))
			return;
		ObserveSemanticEyeWriter(a_context, SemanticEyeWriterRoute::kImmediateCOMDraw);
		const auto site = ResolveCOMDrawSite(a_version, a_imageBase, a_imageSize, a_caller, a_method);
		if (!a_context || a_context != a_boundContext || !a_originalTarget || !site || !RouteMatches(route, *site, a_method)) {
			RuntimeWriterScope::InvalidateCaptured();
			return;
		}
		ObserveExactDraw(a_context, a_originalTarget, static_cast<std::uint32_t>(*site), static_cast<std::uint32_t>(a_method));
	}

	void ScopedShaderInjectionBindings::RestoreCompositeSlots() noexcept
	{
		if (!_compositeContext)
			return;
		_compositeContext->PSSetConstantBuffers1(8, 1, &_compositePreviousBuffer, &_compositeFirst, &_compositeCount);
		_compositeContext->PSSetShaderResources(66, 1, &_compositePreviousPayload);
		_compositeContext->PSSetShaderResources(68, 1, &_compositePreviousMatrix);
		if (_compositePreviousBuffer)
			std::exchange(_compositePreviousBuffer, nullptr)->Release();
		if (_compositePreviousPayload)
			std::exchange(_compositePreviousPayload, nullptr)->Release();
		if (_compositePreviousMatrix)
			std::exchange(_compositePreviousMatrix, nullptr)->Release();
		std::exchange(_compositeContext, nullptr)->Release();
	}

	bool ScopedShaderInjectionBindings::BindCompositeSlots(ID3D11DeviceContext* a_context, ID3D11Buffer* a_constants,
		ID3D11ShaderResourceView* a_payload, ID3D11ShaderResourceView* a_matrix) noexcept
	{
		if (_stage != ShaderStage::kPixel || _compositeContext || !a_context || !a_constants || !a_payload || !a_matrix ||
			FAILED(a_context->QueryInterface(IID_PPV_ARGS(&_compositeContext))))
			return false;
		_compositeContext->PSGetConstantBuffers1(8, 1, &_compositePreviousBuffer, &_compositeFirst, &_compositeCount);
		_compositeContext->PSGetShaderResources(66, 1, &_compositePreviousPayload);
		_compositeContext->PSGetShaderResources(68, 1, &_compositePreviousMatrix);
		a_context->PSSetShaderResources(66, 1, &a_payload);
		a_context->PSSetShaderResources(68, 1, &a_matrix);
		winrt::com_ptr<ID3D11ShaderResourceView> payload, matrix;
		a_context->PSGetShaderResources(66, 1, payload.put());
		a_context->PSGetShaderResources(68, 1, matrix.put());
		if (payload.get() != a_payload || matrix.get() != a_matrix) {
			RestoreCompositeSlots();
			return false;
		}
		a_context->PSSetConstantBuffers(8, 1, &a_constants);
		winrt::com_ptr<ID3D11Buffer> constants;
		UINT first = 0, count = 0;
		_compositeContext->PSGetConstantBuffers1(8, 1, constants.put(), &first, &count);
		if (constants.get() != a_constants || first != 0 || count < 3) {
			RestoreCompositeSlots();
			return false;
		}
		return true;
	}

	bool BindScopedFaceSdfCompositeSlots(ID3D11DeviceContext* a_context, ID3D11Buffer* a_constants,
		ID3D11ShaderResourceView* a_payload, ID3D11ShaderResourceView* a_matrix) noexcept
	{
		return t_bindings && t_bindings->BindCompositeSlots(a_context, a_constants, a_payload, a_matrix);
	}

	void DispatchFaceSdfCompositeForBoundShader(ID3D11DeviceContext* a_context) noexcept
	{
		const auto* bound = FindBoundPixelBinding();
		if (!a_context || !bound || bound->target != ShaderInjectionTarget::kBsdfComposite)
			return;
		const util::ScopedValue scope{ t_activeVariant, bound->pixelVariant.get() };
		// The enclosing composite path only adds the Face receiver callback.
		for (const auto& bind : bound->published->binds) {
			if (bind.owner && bind.owner->GetName() == "FaceSDF" && bind.owner->IsEnabled() &&
				(bind.stages & ShaderStageBit(ShaderStage::kPixel)) != 0) {
				render::RunRenderCallback(bind.owner, "Face SDF composite", [&] { bind.callback(a_context); });
			}
		}
		BindSkinCompositeAmbient(a_context);
	}

	static bool IsActualCompositeVariant(ID3D11DeviceContext* a_context, const char* a_define) noexcept
	{
		const auto* bound = FindBoundPixelBinding();
		if (!a_context || !t_bindings || t_bindings->GetStage() != ShaderStage::kPixel ||
			!bound || !bound->replaced.pixel || bound->target != ShaderInjectionTarget::kBsdfComposite ||
			t_activeVariant != bound->pixelVariant.get() || !bound->pixelVariant->effectiveDefines.contains(a_define))
			return false;
		winrt::com_ptr<ID3D11PixelShader> actual;
		winrt::com_ptr<ID3D11ClassInstance> instance;
		UINT count = 1;
		a_context->PSGetShader(actual.put(), instance.put(), &count);
		return count == 0 && !instance && actual.get() == reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader);
	}

	bool IsActualFaceSdfCompositeShader(ID3D11DeviceContext* a_context) noexcept
	{
		return IsActualCompositeVariant(a_context, "FACE_SDF_COMPOSITE_AMBIENT");
	}

	bool IsActualSkinAmbientCompositeShader(ID3D11DeviceContext* a_context) noexcept
	{
		return IsActualCompositeVariant(a_context, "F4SRF_SKIN_COMPOSITE_AMBIENT");
	}

	bool BindScopedSkinAmbientSlot(ID3D11DeviceContext* a_context, ID3D11ShaderResourceView* a_view) noexcept
	{
		if (!t_bindings || !a_context || t_bindings->GetStage() != ShaderStage::kPixel || !a_view)
			return false;
		const auto slot = render::kSkinCompositeAmbientSlot.first;
		winrt::com_ptr<ID3D11ShaderResourceView> before;
		a_context->PSGetShaderResources(slot, 1, before.put());
		if (before)
			return false;
		t_bindings->Capture(a_context, ShaderResourceType::kShaderResource, slot, true);
		a_context->PSSetShaderResources(slot, 1, &a_view);
		winrt::com_ptr<ID3D11ShaderResourceView> after;
		a_context->PSGetShaderResources(slot, 1, after.put());
		return after.get() == a_view;
	}

	bool BindScopedHairAmbientLut(ID3D11DeviceContext* a_context, ID3D11ShaderResourceView* a_lut) noexcept
	{
		auto* sampler = render::GetLinearClampSampler();
		if (!a_context || !a_lut || !sampler || !t_bindings || t_bindings->GetStage() != ShaderStage::kPixel)
			return false;
		const auto textureSlot = render::kHairAmbientLutSlot.first;
		const auto samplerSlot = render::kLinearClampSamplerSlot.first;
		winrt::com_ptr<ID3D11ShaderResourceView> texture;
		winrt::com_ptr<ID3D11SamplerState> existingSampler;
		a_context->PSGetShaderResources(textureSlot, 1, texture.put());
		a_context->PSGetSamplers(samplerSlot, 1, existingSampler.put());
		if (texture || (existingSampler && existingSampler.get() != sampler))
			return false;
		t_bindings->Capture(a_context, ShaderResourceType::kShaderResource, textureSlot, true);
		t_bindings->BindSampler(a_context, samplerSlot, sampler);
		a_context->PSSetShaderResources(textureSlot, 1, &a_lut);
		a_context->PSGetShaderResources(textureSlot, 1, texture.put());
		existingSampler = nullptr;
		a_context->PSGetSamplers(samplerSlot, 1, existingSampler.put());
		return texture.get() == a_lut && existingSampler.get() == sampler;
	}

	const char* AcquireSemanticEyeDrawShaders(ID3D11DeviceContext* a_context, const void* a_nativePixel,
		winrt::com_ptr<ID3D11PixelShader>& a_generic, winrt::com_ptr<ID3D11PixelShader>& a_eye, bool* a_rt7Candidate) noexcept
	{
		if (a_rt7Candidate)
			*a_rt7Candidate = false;
		if (!a_context || !a_nativePixel)
			return "MissingBindingInput";
		if (!t_bound || !t_bound->pixelVariant)
			return "BoundBindingMissing";
		const auto* bound = FindBoundPixelBinding();
		if (!bound)
			return "EngineShadowMismatch";
		if (bound->target != ShaderInjectionTarget::kDeferredPrepass || !native_eye::SupportsSemanticEyePixel(bound->pixelId))
			return "WrongShaderFamilyOrID";
		if (bound->native.pixel != a_nativePixel)
			return "NativePixelMismatch";
		if (!bound->replaced.pixel)
			return "GenericReplacementMissing";
		if (!bound->pixelVariant->effectiveDefines.contains("VANILLA_PBR"))
			return "MissingVanillaPBRDefine";
		if (const auto* rejection = render::EyeSemanticBufferRejection(a_context))
			return rejection;
		winrt::com_ptr<ID3D11ClassInstance> instance;
		UINT count = 1;
		a_context->PSGetShader(a_generic.put(), instance.put(), &count);
		if (count || instance)
			return "ClassInstanceMismatch";
		if (a_generic.get() != reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader))
			return "ActualGenericPSMismatch";
		const char* rejection = nullptr;
		try {
			a_eye = AcquireReadySemanticEyeVariant({ *bound->family, ShaderStage::kPixel, bound->pixelId,
													   NativePixelForcesEarlyDepthStencil(bound->native.pixel) },
				rejection, a_rt7Candidate);
		} catch (...) {
			return "MSSVariantAcquireFailed";
		}
		return !a_eye ? rejection : a_eye.get() == a_generic.get() ? "MSSVariantAliasedGeneric" :
		                                                             nullptr;
	}

	void SetSemanticEyeWriterScope(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_generic, ID3D11PixelShader* a_eye) noexcept
	{
		t_eyeWriterScope = { a_context, a_generic, a_eye };
	}

	bool HasSemanticEyeWriterScope(ID3D11DeviceContext* a_context) noexcept
	{
		return a_context && t_eyeWriterScope.context == a_context && t_eyeWriterScope.eye;
	}

	SemanticEyeWriterRole ClassifySemanticEyeWriter(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_actual) noexcept
	{
		using Role = SemanticEyeWriterRole;
		const auto* bound = FindBoundPixelBinding();
		if (!a_context || a_context != GetImmediateContext() || !a_actual || !bound ||
			bound->target != ShaderInjectionTarget::kDeferredPrepass || !bound->replaced.pixel)
			return Role::kUnknown;
		const auto& defines = bound->pixelVariant->effectiveDefines;
		if (!defines.contains("F4SRF_MSS_PIXEL_IDENTITY_PROTOTYPE") || !defines.contains("SUBSURFACE_SCATTERING") ||
			defines.contains("F4SRF_MSS_EYE_DRAW"))
			return Role::kUnknown;
		auto* generic = reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader);
		if (a_actual == generic)
			return Role::kOrdinaryZeroCandidate;
		const auto& scope = t_eyeWriterScope;
		if (scope.context == a_context && scope.generic == generic && scope.eye == a_actual &&
			native_eye::SupportsSemanticEyePixel(bound->pixelId))
			return Role::kEyeOneCandidate;
		return Role::kUnknown;
	}

	ID3D11PixelShader* GetActualSkinReceiverShader(ID3D11DeviceContext* a_context) noexcept
	{
		const auto* bound = FindBoundPixelBinding();
		if (!a_context || a_context != GetImmediateContext() || !bound || !bound->replaced.pixel ||
			bound->target != ShaderInjectionTarget::kBsdfLight || bound->pixelId != 0x01200202u ||
			!bound->pixelVariant->effectiveDefines.contains("F4SRF_SKIN_DIRECTIONAL_RECEIVER"))
			return nullptr;
		winrt::com_ptr<ID3D11PixelShader> actual;
		winrt::com_ptr<ID3D11ClassInstance> instance;
		UINT count = 1;
		a_context->PSGetShader(actual.put(), instance.put(), &count);
		auto* expected = reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader);
		return count == 0 && !instance && actual.get() == expected ? expected : nullptr;
	}

	bool IsActualFaceSdfReceiverShader(ID3D11DeviceContext* a_context, bool a_shadow) noexcept
	{
		const auto* bound = FindBoundPixelBinding();
		if (!a_context || !bound || !bound->replaced.pixel || bound->pixelId != (a_shadow ? 0x00250202u : 0x01200202u) ||
			bound->target != ShaderInjectionTarget::kBsdfLight || t_activeVariant != bound->pixelVariant.get())
			return false;
		const auto& defines = bound->pixelVariant->effectiveDefines;
		if (!defines.contains("DIRECTIONAL") || !defines.contains("FACE_SDF") || defines.contains("SHADOW_ONLY") != a_shadow ||
			(a_shadow && !defines.contains("FACE_SDF_INDEPENDENT_CASCADE_EXPERIMENT")))
			return false;
		winrt::com_ptr<ID3D11PixelShader> actual;
		winrt::com_ptr<ID3D11ClassInstance> instance;
		UINT count = 1;
		a_context->PSGetShader(actual.put(), instance.put(), &count);
		return count == 0 && !instance && actual.get() == reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader);
	}

	void ObserveFaceSdfLightingDrawBoundary(ID3D11DeviceContext* a_context, std::uintptr_t a_caller, unsigned a_method) noexcept
	{
		const auto* bound = t_bound;
		if (!a_context || !bound || bound->target != ShaderInjectionTarget::kBsdfLight ||
			bound != FindBoundPixelBinding() || !bound->replaced.pixel || a_context != GetImmediateContext())
			return;
		const auto& defines = bound->pixelVariant->effectiveDefines;
		const bool shadow = defines.contains("SHADOW_ONLY");
		if (!defines.contains("FACE_SDF") || !defines.contains("DIRECTIONAL") ||
			(shadow && (!defines.contains("BSDFLIGHT_PS_SHADOW_ONLY") || defines.contains("AMBIENT") || defines.contains("BLENDSPLIT"))))
			return;

		winrt::com_ptr<ID3D11PixelShader> actual;
		UINT classCount = 1;
		winrt::com_ptr<ID3D11ClassInstance> classInstance;
		a_context->PSGetShader(actual.put(), classInstance.put(), &classCount);
		if (classCount != 0 || classInstance || actual.get() != reinterpret_cast<ID3D11PixelShader*>(bound->replaced.pixel->shader))
			return;
		const auto expectedDescriptor = shadow ? 0x00250202u : 0x01200202u;
		static std::array<std::atomic_bool, 2> logged{};
		if (bound->pixelId == expectedDescriptor && !logged[shadow].load(std::memory_order_relaxed)) {
			MEMORY_BASIC_INFORMATION page{};
			if (VirtualQuery(reinterpret_cast<const void*>(a_caller), &page, sizeof(page)) == sizeof(page) &&
				page.State == MEM_COMMIT && page.Type == MEM_IMAGE) {
				const auto base = reinterpret_cast<std::uintptr_t>(page.AllocationBase);
				const auto region = reinterpret_cast<std::uintptr_t>(page.BaseAddress);
				if (a_caller >= base && a_caller >= region && !logged[shadow].exchange(true, std::memory_order_relaxed)) {
					std::array<wchar_t, MAX_PATH> module{};
					GetModuleFileNameW(static_cast<HMODULE>(page.AllocationBase), module.data(), static_cast<DWORD>(module.size()));
					std::array<unsigned char, 24> bytes{};
					const auto before = std::min<std::uintptr_t>(16, a_caller - region);
					const auto start = a_caller - before;
					const auto size = std::min<std::size_t>(before + 8, page.RegionSize - (start - region));
					SIZE_T read = 0;
					std::string hex;
					if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(start), bytes.data(), size, &read) && read == size) {
						for (std::size_t i = 0; i < read; ++i)
							hex += std::format("{:02X}", bytes[i]);
					}
					// Render the basename only. The address is the post-CALL continuation.
					std::string name;
					const auto path = std::wstring_view(module.data(), wcsnlen(module.data(), module.size()));
					for (auto ch : path.substr(path.find_last_of(L"/\\") + 1))
						name += ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?';
					cs::log::Get("cs.hooks.exactdraw")->info("FaceSDF native caller: family={} descriptor={:#x} actual_ps={} method={} continuation={:#x} module={} base={:#x} continuation_rva={:#x} window_rva={:#x} bytes={}", shadow ? "shadow" : "main", bound->pixelId, static_cast<const void*>(actual.get()), a_method, a_caller, name, base, a_caller - base, start - base, hex);
				}
			}
		}
		const util::ScopedValue scope{ t_activeVariant, bound->pixelVariant.get() };
		ObserveFaceSdfAccumulationDraw(a_context, shadow, bound->pixelId);
	}

	bool ActiveShaderInjectionVariantHasDefine(
		ShaderInjectionTarget a_target,
		std::string_view a_define) noexcept
	{
		const auto* defines = GetActiveShaderInjectionVariantDefines(a_target);
		return defines && defines->contains(a_define);
	}

	bool ActiveShaderInjectionVariantHasAnyDefine(
		ShaderInjectionTarget a_target,
		std::span<const std::string_view> a_defines) noexcept
	{
		const auto* defines = GetActiveShaderInjectionVariantDefines(a_target);
		return defines && std::ranges::any_of(a_defines, [&](std::string_view a_define) { return defines->contains(a_define); });
	}

	const ShaderInjectionDefines* GetActiveShaderInjectionVariantDefines(
		ShaderInjectionTarget a_target) noexcept
	{
		const auto* variant = t_activeVariant;
		return variant && variant->target == a_target ? &variant->effectiveDefines : nullptr;
	}

}
