#include "Render/PrepassExtraTargets.h"
#include <bit>

#include "BuildIdentity.h"
#include "Log.h"
#include "LogThrottle.h"
#include "Render/Annotation.h"
#include "Render/CanonicalDepth.h"
#include "Render/EffectDecalShaderMetadata.h"
#include "Render/Engine.h"
#include "Render/ExactDrawWriterRuntime.h"
#include "Render/FaceSdfShaderBindingContract.h"
#include "Render/FaceTransportOutputStateWitness.h"
#include "Render/FaceTransportPublicationContract.h"
#include "Render/FaceTransportViewWitness.h"
#include "Render/FrameBindings.h"
#include "Render/FrameProfiler.h"
#include "Render/RenderExtents.h"
#include "Render/RenderHooks.h"
#include "Render/RuntimeCallback.h"
#include "Render/SemanticEyePixelMetadata.h"
#include "Render/SemanticEyePublication.h"
#include "Render/ShaderInjection.h"
#include "Render/ShaderSubclassHooks.h"
#include "Render/SharedData.h"
#include "Render/SubstrateSlots.h"
#include "Utils/CSBuffer.h"
#include <nlohmann/json.hpp>

#include <d3d11.h>
#include <winrt/base.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace cs::engine
{
	namespace
	{
		auto* L = cs::log::Get("cs.render.prepassextratargets");

		std::atomic<SkinLightingVeto> g_skinLightingUiVeto{ SkinLightingVeto::kProducerUnavailable };

		enum class SkinPhase
		{
			kEmpty,
			kWriting,
			kProducerComplete,
			kLighting,
			kRetired
		};
		struct SkinView
		{
			SkinPhase phase{};
			std::uint32_t frame{};
			std::uint64_t epoch{}, generation{};
			ID3D11DeviceContext* context{};
			ID3D11Device* device{};
			winrt::com_ptr<ID3D11ShaderResourceView> markers;
			winrt::com_ptr<ID3D11Buffer> producerB13;
			face_transport::ViewWitness producer;
			skin_lighting::FinalAssociation finalAssociation{};
			bool decalOpen{}, decalCompleted{}, nested{};
			unsigned decalSubmissions{}, decalReplayBypasses{};
			std::array<unsigned, static_cast<std::size_t>(skin_lighting::WriterDepthStencil::kCount)> decalDepthStencil{};
		};
		thread_local SkinView t_skinView;
		thread_local std::uint64_t t_skinEpoch = 0;
		thread_local unsigned t_skinLightingDepth = 0;
		bool g_skinLightingLifecycle = false;
		std::atomic_uint g_skinDrawStatus{ 0 };
		struct SkinLightingRequest : skin_lighting::ReceiverConstants
		{
			skin_lighting::SelectionPolicy policy{};
			std::uint64_t revision{};
			HairPreviewSettings hair;
		};
		std::mutex g_previewStatusMutex;
		std::uint64_t g_nextPreviewRevision{};
		std::atomic<std::shared_ptr<const SkinAmbientSettings>> g_skinAmbientRequest;
		std::atomic_uint64_t g_skinAmbientBound{};
		std::mutex g_skinAmbientStatusMutex;
		SkinAmbientSettings g_skinAmbientStatus;
		std::uint64_t g_nextSkinAmbientRevision{};
		struct SkinCompositePublication
		{
			std::uint32_t frame{};
			std::uint64_t epoch{}, generation{};
			ID3D11DeviceContext* context{};
			ID3D11Device* device{};
			face_transport::ViewWitness producer;
			std::shared_ptr<const SkinAmbientSettings> request;
			UINT width{}, height{};
		};
		thread_local SkinCompositePublication t_skinComposite;

		void RetireSkinComposite() noexcept
		{
			if (const auto& view = t_skinComposite; view.request) {
				const std::scoped_lock lock(g_skinAmbientStatusMutex);
				if (g_skinAmbientStatus.revision == view.request->revision &&
					g_skinAmbientStatus.viewEpoch == view.epoch) {
					g_skinAmbientStatus.authorized = false;
					g_skinAmbientStatus.retired = true;
					g_skinAmbientStatus.status = "view_retired";
				}
			}
			t_skinComposite = {};
		}
		SkinLightingDrawStatus g_previewStatus;
		std::atomic<std::shared_ptr<const SkinLightingRequest>> g_skinLightingRequest;

		void RetirePreviewStatus() noexcept
		{
			const std::scoped_lock lock(g_previewStatusMutex);
			if (!g_previewStatus.requestedMode && !g_previewStatus.hairRequested)
				return;
			g_previewStatus.retired = true;
			g_previewStatus.effectiveMode = 0;
			g_previewStatus.hairAuthorized = false;
		}
		using skin_lighting::BindingResult;
		std::array<std::atomic_uint32_t, static_cast<std::size_t>(BindingResult::kCount)> g_skinResults{};
		std::atomic<BindingResult> g_skinLast{ BindingResult::kNotRequested };
		std::atomic_uint32_t g_skinRestored{}, g_skinReturned{};
		void NoteSkinResult(BindingResult a_result) noexcept
		{
			auto& count = g_skinResults[static_cast<std::size_t>(a_result)];
			auto previous = count.load(std::memory_order_relaxed);
			if (previous != UINT32_MAX)
				count.compare_exchange_strong(previous, previous + 1, std::memory_order_relaxed);
			g_skinLast.store(a_result, std::memory_order_release);
		}

		struct NativeSkinRoute
		{
			unsigned depth{};
			std::uint64_t requestRevision{}, epoch{};
			bool eligible{}, flushed{}, observed{};
			std::optional<skin_lighting::ScopedReceiverBindings> bindings;
			std::optional<render::annotation::ScopedEvent> annotation;
		};
		void RestoreNativeSkinScope(NativeSkinRoute& a_route) noexcept
		{
			const bool restore = a_route.bindings && a_route.bindings->WillRestore();
			a_route.annotation.reset();
			a_route.bindings.reset();
			if (a_route.requestRevision) {
				const std::scoped_lock lock(g_previewStatusMutex);
				if (g_previewStatus.requestRevision == a_route.requestRevision &&
					g_previewStatus.epoch == a_route.epoch)
					g_previewStatus.hairAuthorized = false;
			}
			a_route.requestRevision = 0;
			if (restore)
				g_skinRestored.fetch_add(1, std::memory_order_relaxed);
		}

		thread_local NativeSkinRoute t_nativeSkin;

		struct SemanticEyeWriterStats
		{
			unsigned observed{}, sampled{}, candidate{}, rejected{};
			unsigned ordinaryBudgetUsed{}, eyeBudgetUsed{};
			unsigned ordinaryZero{}, eyeOne{}, unknown{};
			unsigned signaturePassed{}, signatureUnknown{}, signatureRejected{};
			std::uint32_t outputRejectMask{};
			unsigned eyeOutputRejected{};
		};

		struct Entry
		{
			struct Contributor
			{
				Feature* owner = nullptr;
				std::function<bool()> active;
				std::function<bool()> requestRGBA8;
				PrepassExtraTargetPublicationCallback telemetry;
				face_transport::ContributorRegistration registration;
			};

			Feature* owner = nullptr;
			PrepassExtraTarget target;
			std::unique_ptr<cs::buffer::Texture2D> texture;
			std::vector<Contributor> contributors;
			ID3D11Device* device = nullptr;
			std::uint64_t resourceGeneration = 0;
			std::uint64_t publicationId = 0;
			std::uint32_t frameSerial = 0;
			bool sharedParallax = false;
			bool requestRGBA8 = false;
			bool rgbaFallback = false;
			bool writing = false;
			bool exactWriterLeaseOpen = false;
			bool ready = false;
			bool producerActive = false;
			bool telemetryRegistered = false;
			bool bindingAttempted = false;
			bool bindingConfirmed = false;
			bool srvBindingConfirmed = false;
			bool skinDecalBoundary = false;
			bool semanticEyeDecalBoundary = false;
			semantic_eye::WriterVetoState semanticEyeWriterVeto;
			std::array<SemanticEyeWriterStats, static_cast<std::size_t>(SemanticEyeWriterRoute::kCount)> semanticEyeWriters{};
			// Render-thread state of this prepass entry. The UI reads only the mirror.
			SkinLightingVeto skinLightingVeto = SkinLightingVeto::kProducerUnavailable;
			bool contextMatches = false;
			bool published = false;
			bool consumerEligible = false;
			// Existing callbacks expose SharedData and light data, but no stable view token
			// or proof that every RT6 writer invalidates the per-pixel marker.
			bool viewIdentityVerified = false;
			bool writerCoverageVerified = false;
			std::uint64_t beginResourceGeneration = 0;
			std::uintptr_t prepassContextIdentity = 0;
			winrt::com_ptr<ID3D11Buffer> producerSharedData;
			bool producerViewAmbiguous = false;
			render::DirectionalLightSnapshot producerLight{};
			bool producerLightSnapshotValid = false;
			bool producerLightSnapshotAmbiguous = false;
			face_transport::PublicationState publicationState;
			face_transport::PassLifetime passLifetime;
			face_transport::ViewWitness producerWitness;
			face_transport::AccumulationWitness accumulationWitness;
			face_transport::AccumulationWitness receiverWitness;
			winrt::com_ptr<ID3D11Buffer> shadowReceiverConstants;
			face_transport::MatrixSnapshot producerVertexMatrices;
			face_transport::MatrixSnapshot producerPixelMatrices;
			bool producerWitnessSeen = false;
			bool producerWitnessAmbiguous = false;
			PrepassExtraTargetPublication::Veto veto = PrepassExtraTargetPublication::Veto::kUnverifiedViewAndLightAssociation;
		};

		constexpr std::size_t kMaxRenderTargets = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;
		// Runs after the shared substrate resets the frame's bindings.
		constexpr auto kBeginPriority = static_cast<HookPriority>(101);

		// Entries are added only during Load, before rendering.
		std::vector<Entry> g_entries;
		bool g_hooked = false;
		bool g_lightingLifecycleAttempted = false;
		bool g_lightingLifecycleHooked = false;
		// Admission filter, not a substitute for render-owner serialization.
		std::atomic<DWORD> g_exactWriterOwner{};
		std::atomic_bool g_semanticEyeWriterProbe{};
		bool g_semanticEyeLightingLifecycle = false;
		struct SemanticEyeView
		{
			face_transport::ResourceIdentity material, depth, payload;
			face_transport::RasterMapping raster;
			winrt::com_ptr<ID3D11ShaderResourceView> markers;
			unsigned directionalSamples{};
		};
		thread_local semantic_eye::PublicationLifetime t_eyeLifetime;
		thread_local SemanticEyeView t_eyeView;

		void RetireSemanticEyePublication() noexcept
		{
			t_eyeLifetime.Retire();
			t_eyeView = {};
		}

		bool RegisterSemanticEyeLightingLifecycle()
		{
			const bool pre = RegisterPreDeferredLightsImpl([] {
				t_eyeLifetime.EnterLighting();
				if (t_eyeLifetime.phase != semantic_eye::PublicationPhase::kLighting)
					t_eyeView = {};
			},
				HookPriority::EnclosingPre);
			const bool post = RegisterPostDeferredLightsImpl([] {
				t_eyeLifetime.LeaveLighting();
				t_eyeView = {};
			},
				HookPriority::EnclosingPost);
			return pre && post;
		}
		std::uint32_t g_witnessLogSamples = 0;
		// Separate budgets for ordinary and profile-selected draws on each route.
		std::array<face_transport::OutputWitnessBudget, 4> g_outputWitnessBudgets{};
		std::array<face_transport::OutputWitnessBudget, 4> g_nonPrepassBudgets{};
		std::array<std::uint32_t, 3> g_terrainLogSamples{};

		struct CompositeFaceSnapshot
		{
			face_transport::AccumulationPublication key;
			face_transport::RasterMapping raster;
			face_transport::ResourceIdentity base, material, diffuse, secondary, sourceDepth;
			winrt::com_ptr<ID3D11ShaderResourceView> payload, matrix;
			winrt::com_ptr<ID3D11Buffer> constants;
			UINT width = 0, height = 0;
		};
		CompositeFaceSnapshot g_compositeFace;
		std::array<float, 4> g_compositeAmbient{ 1, 1, 1, 1 };
		bool g_compositeInside = false;
		bool g_compositeHooks = false;
		enum class AmbientStage
		{
			kRequested,
			kSnapshotCreated,
			kCompositeAttempted,
			kSnapshotRejected,
			kSnapshotExtentRejected,
			kShaderRejected,
			kResourceRejected,
			kRasterRejected,
			kBindingRejected,
			kBindingSuccess
		};

		void RecordAmbientStage(AmbientStage a_stage, std::uint64_t a_publication) noexcept
		{
			constexpr std::array names{ "requested", "snapshot_created", "composite_attempted", "snapshot_rejected", "snapshot_extent_rejected", "shader_rejected",
				"resource_rejected", "raster_rejected", "binding_rejected", "binding_success" };
			static std::array<std::atomic_uint64_t, names.size()> counts{};
			const auto index = static_cast<std::size_t>(a_stage);
			const auto count = counts[index].fetch_add(1, std::memory_order_relaxed) + 1;
			if (count <= 4 || (count & (count - 1)) == 0)
				L->info("Face SDF composite ambient: stage={} count={} publication={}", names[index], count, a_publication);
		}

		void FreezeCompositeFace(Entry& a_entry) noexcept;

		void BeginCompositeFace() { g_compositeInside = true; }
		void EndCompositeFace()
		{
			g_compositeInside = false;
			g_compositeFace.key = {};
			RetireSkinComposite();
		}

		void BeginFaceTransportLighting()
		{
			g_compositeFace.key = {};
			g_compositeAmbient = { 1, 1, 1, 1 };
			g_exactWriterOwner.store(0, std::memory_order_release);
			const auto* graphics = GetGraphicsState();
			for (auto& entry : g_entries) {
				if (!entry.sharedParallax)
					continue;
				entry.exactWriterLeaseOpen = false;
				if (!g_lightingLifecycleHooked || !graphics || !entry.passLifetime.EnterLighting(graphics->frameCount))
					entry.passLifetime.Retire();
			}
		}

		void RetireFaceTransportLighting()
		{
			g_exactWriterOwner.store(0, std::memory_order_release);
			for (auto& entry : g_entries) {
				if (!entry.sharedParallax)
					continue;
				entry.exactWriterLeaseOpen = false;
				FreezeCompositeFace(entry);
				entry.passLifetime.Retire();
				entry.producerVertexMatrices.Reset();
				entry.producerPixelMatrices.Reset();
				entry.producerWitness = {};
				entry.accumulationWitness.Reset();
				entry.receiverWitness.Reset();
				entry.producerWitnessSeen = false;
				entry.producerWitnessAmbiguous = false;
				entry.producerSharedData = nullptr;
				entry.consumerEligible = false;
			}
		}

		bool SupportsExperimentalTarget(ID3D11Device* a_device, DXGI_FORMAT a_format)
		{
			UINT support{};
			constexpr UINT required = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_RENDER_TARGET |
			                          D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_BLENDABLE;
			return a_format != DXGI_FORMAT_UNKNOWN && SUCCEEDED(a_device->CheckFormatSupport(a_format, &support)) &&
			       (support & required) == required;
		}

		bool EnsureTexture(Entry& a_entry, const RE::BSGraphics::State& a_graphics)
		{
			auto& texture = a_entry.texture;
			auto* const currentDevice = GetDevice();
			if (!currentDevice)
				return false;
			const auto experimentalFormat = a_entry.target.experimentalFormat;
			const bool useExperiment = experimentalFormat != DXGI_FORMAT_UNKNOWN &&
			                           SupportsExperimentalTarget(currentDevice, experimentalFormat);
			const auto requestedFormat = useExperiment ? experimentalFormat : a_entry.sharedParallax ? (a_entry.requestRGBA8 && !a_entry.rgbaFallback ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8_UNORM) :
			                                                                                           a_entry.target.format;
			if (texture && a_entry.device == currentDevice && texture->desc.Width == a_graphics.screenWidth &&
				texture->desc.Height == a_graphics.screenHeight && texture->desc.Format == requestedFormat) {
				winrt::com_ptr<ID3D11Device> resourceDevice;
				texture->resource->GetDevice(resourceDevice.put());
				if (resourceDevice.get() == currentDevice)
					return true;
			}
			if (a_entry.resourceGeneration == (std::numeric_limits<std::uint64_t>::max)())
				return false;
			const auto& name = a_entry.target.name;
			try {
				texture = cs::buffer::CreateRenderSizeTexture(
					a_graphics.screenWidth, a_graphics.screenHeight, requestedFormat,
					D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, name);
				a_entry.device = currentDevice;
				if (!useExperiment)
					a_entry.target.format = requestedFormat;
				a_entry.rgbaFallback = false;
				++a_entry.resourceGeneration;
				if (a_entry.target.coveragePreview)
					L->info("Coverage RT7: semantic_eye={} requested_format={} actual_format={} extent={}x{} generation={} reason={}",
						a_entry.target.semanticEyePreview, static_cast<unsigned>(experimentalFormat), static_cast<unsigned>(texture->desc.Format),
						texture->desc.Width, texture->desc.Height, a_entry.resourceGeneration, useExperiment ? "none" : "base_format_fallback");
				a_entry.published = false;
				a_entry.consumerEligible = false;
				return true;
			} catch (const std::exception& e) {
				CS_LOG_EVERY_MS(L, 2000, spdlog::level::warn, "Prepass target {} unavailable: {}", name, e.what());
			} catch (...) {
				CS_LOG_EVERY_MS(L, 2000, spdlog::level::warn, "Prepass target {} unavailable.", name);
			}
			if (a_entry.sharedParallax && a_entry.requestRGBA8) {
				try {
					texture = cs::buffer::CreateRenderSizeTexture(
						a_graphics.screenWidth, a_graphics.screenHeight, DXGI_FORMAT_R8_UNORM,
						D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, name + "/ParallaxFallback");
					a_entry.device = currentDevice;
					a_entry.target.format = DXGI_FORMAT_R8_UNORM;
					a_entry.rgbaFallback = true;
					++a_entry.resourceGeneration;
					a_entry.published = false;
					a_entry.consumerEligible = false;
					return true;
				} catch (...) {
					CS_LOG_EVERY_MS(L, 2000, spdlog::level::warn, "Shared RT6 RGBA8 and R8 fallback allocations failed.");
				}
			}
			if (useExperiment) {
				// Preserve the SSS R profile on the base allocation. Even a shader
				// compiled with the experimental macro emits the same R value.
				a_entry.target.experimentalFormat = DXGI_FORMAT_UNKNOWN;
				return EnsureTexture(a_entry, a_graphics);
			}
			return false;
		}

		void PublishDiagnosticSnapshots();

		void BeginPrepass()
		{
			g_semanticEyeWriterProbe.store(false, std::memory_order_release);
			RetireSkinComposite();
			g_compositeFace.key = {};
			g_exactWriterOwner.store(0, std::memory_order_release);
			const auto* graphics = GetGraphicsState();
			const auto frameSerial = graphics ? graphics->frameCount : 0;
			if (g_semanticEyeLightingLifecycle) {
				t_eyeView = {};
				t_eyeLifetime.Begin(frameSerial, reinterpret_cast<std::uintptr_t>(GetImmediateContext()), reinterpret_cast<std::uintptr_t>(GetDevice()));
			}
			if (g_skinLightingLifecycle) {
				RetirePreviewStatus();
				t_skinView = { .phase = SkinPhase::kWriting, .frame = frameSerial, .epoch = ++t_skinEpoch, .context = GetImmediateContext(), .device = GetDevice(), .nested = t_skinLightingDepth != 0 || t_skinView.phase == SkinPhase::kWriting };
				g_skinDrawStatus.store(0, std::memory_order_release);
			}
			for (auto& entry : g_entries) {
				if (entry.sharedParallax)
					entry.passLifetime.Begin(frameSerial);
				entry.producerVertexMatrices.Reset();
				entry.producerPixelMatrices.Reset();
				entry.producerWitness = {};
				entry.accumulationWitness.Reset();
				entry.receiverWitness.Reset();
				entry.producerWitnessSeen = false;
				entry.producerWitnessAmbiguous = false;
				entry.ready = false;
				entry.published = false;
				entry.consumerEligible = false;
				entry.viewIdentityVerified = false;
				entry.writerCoverageVerified = false;
				entry.writing = false;
				entry.exactWriterLeaseOpen = false;
				entry.producerActive = false;
				entry.telemetryRegistered = false;
				entry.bindingAttempted = false;
				entry.bindingConfirmed = false;
				entry.srvBindingConfirmed = false;
				entry.contextMatches = false;
				entry.prepassContextIdentity = 0;
				entry.skinDecalBoundary = false;
				entry.semanticEyeDecalBoundary = false;
				entry.semanticEyeWriters = {};
				entry.semanticEyeWriterVeto = {};
				entry.skinLightingVeto = SkinLightingVeto::kProducerUnavailable;
				if (entry.target.coveragePreview && !entry.target.semanticEyePreview)
					g_skinLightingUiVeto.store(SkinLightingVeto::kProducerUnavailable, std::memory_order_release);
				if (entry.target.coveragePreview)
					render::RunRenderCallback(entry.owner, "Invalidate experimental coverage", [&] {
						entry.target.coveragePreview(nullptr, frameSerial, 0);
					});
				entry.producerSharedData = nullptr;
				entry.producerViewAmbiguous = false;
				entry.producerLight = {};
				entry.producerLightSnapshotValid = false;
				entry.producerLightSnapshotAmbiguous = false;
				entry.beginResourceGeneration = entry.resourceGeneration;
				entry.frameSerial = frameSerial;
				entry.publicationState.BeginFrame(frameSerial, entry.resourceGeneration, false, entry.rgbaFallback, false);
				entry.veto = entry.sharedParallax && entry.requestRGBA8 ?
				                 PrepassExtraTargetPublication::Veto::kResourceUnavailable :
				                 PrepassExtraTargetPublication::Veto::kNoActiveProducer;
			}
			auto* context = GetImmediateContext();
			if (!context) {
				PublishDiagnosticSnapshots();
				return;
			}
			for (auto& entry : g_entries) {
				if (entry.sharedParallax || entry.target.coveragePreview)
					entry.prepassContextIdentity = reinterpret_cast<std::uintptr_t>(context);
			}
			// The prepass renders into the target, so no stage may still sample it.
			ID3D11ShaderResourceView* none = nullptr;
			for (const auto& entry : g_entries) {
				if (entry.target.publishSlot)
					BindFrameShaderResources(context, ShaderStage::kPixel, *entry.target.publishSlot, 1, &none);
			}
			if (!graphics) {
				PublishDiagnosticSnapshots();
				return;
			}
			for (auto& entry : g_entries) {
				face_transport::ContributorActivity contributorActivity{};
				if (entry.sharedParallax) {
					for (const auto& contributor : entry.contributors) {
						bool contributorActive = false;
						if (!cs::render::RunRenderCallback(contributor.owner, "ParallaxFaceTransportTarget", [&] { contributorActive = contributor.active(); }))
							continue;
						bool contributorRequestsRGBA8 = false;
						if (contributorActive && contributor.requestRGBA8)
							cs::render::RunRenderCallback(contributor.owner, "ParallaxFaceTransportFormat", [&] { contributorRequestsRGBA8 = contributor.requestRGBA8(); });
						const auto activity = face_transport::EvaluateContributorActivity(contributor.registration, contributorActive, contributorRequestsRGBA8);
						contributorActivity = face_transport::MergeContributorActivity(contributorActivity, activity);
					}
				} else {
					bool active = false;
					cs::render::RunRenderCallback(entry.owner, "PrepassExtraTarget", [&] { active = entry.target.active(); });
					contributorActivity.producerActive = active;
				}
				entry.producerActive = contributorActivity.producerActive;
				entry.telemetryRegistered = contributorActivity.telemetryRegistered;
				if (entry.sharedParallax)
					entry.requestRGBA8 = contributorActivity.requestRGBA8;
				if (!contributorActivity.producerActive || !EnsureTexture(entry, *graphics) ||
					!face_transport::CanWriteSharedTarget(entry.texture != nullptr, contributorActivity.producerActive))
					continue;
				context->ClearRenderTargetView(entry.texture->rtv.get(), entry.target.clear.data());
				entry.ready = true;
				entry.writing = true;
				if (entry.target.coveragePreview)
					entry.beginResourceGeneration = entry.resourceGeneration;
				entry.frameSerial = graphics->frameCount;
				entry.beginResourceGeneration = entry.resourceGeneration;
				if (entry.sharedParallax) {
					entry.publicationState.BeginFrame(entry.frameSerial, entry.resourceGeneration, true, entry.rgbaFallback, true);
					entry.exactWriterLeaseOpen = true;
				}
			}
			for (auto& entry : g_entries) {
				if (entry.sharedParallax && !entry.producerActive)
					entry.veto = PrepassExtraTargetPublication::Veto::kNoActiveProducer;
			}
			g_exactWriterOwner.store(GetCurrentThreadId(), std::memory_order_release);
			g_semanticEyeWriterProbe.store(std::ranges::any_of(g_entries, [](const Entry& a_entry) {
				return a_entry.target.semanticEyePreview && a_entry.ready && a_entry.writing && a_entry.texture &&
				       a_entry.texture->desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
			}),
				std::memory_order_release);
			PublishDiagnosticSnapshots();
		}

		void PublishDiagnosticSnapshots()
		{
			for (auto& entry : g_entries) {
				if (!entry.sharedParallax || !entry.telemetryRegistered)
					continue;
				PrepassExtraTargetPublication snapshot{
					.resourceGeneration = entry.resourceGeneration,
					.publishedGeneration = entry.publicationState.publishedGeneration,
					.publicationId = entry.publicationState.publicationId,
					.frameSerial = entry.publicationState.frameSerial,
					.requestedFormat = entry.requestRGBA8 ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8_UNORM,
					.actualFormat = entry.texture ? entry.texture->desc.Format : DXGI_FORMAT_UNKNOWN,
					.resourceReady = entry.publicationState.resourceReady,
					.bindingAttempted = entry.publicationState.bindingAttempted,
					.bindingConfirmed = entry.publicationState.bindingConfirmed,
					.srvBindingConfirmed = entry.publicationState.srvBindingConfirmed,
					.published = entry.publicationState.published,
					.consumerEligible = entry.consumerEligible,
					.viewIdentityConfirmed = entry.viewIdentityVerified,
					.writerCoverageConfirmed = entry.writerCoverageVerified,
					.rgba8Fallback = entry.publicationState.rgba8Fallback,
					.veto = entry.veto
				};
				for (const auto& contributor : entry.contributors) {
					if (!contributor.telemetry)
						continue;
					cs::render::RunRenderCallback(contributor.owner, "FaceTransportPublicationTelemetry", [&] {
						contributor.telemetry(snapshot);
					});
				}
			}
		}

		std::uint32_t ReadyRenderTargetCount() noexcept
		{
			std::uint32_t count = 0;
			for (const auto& entry : g_entries) {
				if (entry.ready)
					count = (std::max)(count, entry.target.rtvSlot + 1);
			}
			return count;
		}

		// Lets a_rebind edit the bound set for ready targets; one OMSet if any changed.
		template <class Rebind>
		void RebindReadyTargets(ID3D11DeviceContext* a_context, std::uint32_t a_count, Rebind&& a_rebind)
		{
			std::array<ID3D11RenderTargetView*, kMaxRenderTargets> targets{};
			winrt::com_ptr<ID3D11DepthStencilView> depth;
			a_context->OMGetRenderTargets(a_count, targets.data(), depth.put());
			auto next = targets;
			bool changed = false;
			for (const auto& entry : g_entries) {
				if (entry.ready)
					changed |= a_rebind(entry, next[entry.target.rtvSlot]);
			}
			if (changed)
				a_context->OMSetRenderTargets(a_count, next.data(), depth.get());
			for (auto* target : targets) {
				if (target)
					target->Release();
			}
		}

		void BindTargets(ID3D11DeviceContext* a_context)
		{
			// Only an engine output commit or plugin work can unbind a target.
			const auto epoch = GetFrameBindingEpoch();
			const auto count = ReadyRenderTargetCount();
			if (count == 0)
				return;
			for (auto& entry : g_entries) {
				if (!entry.sharedParallax || !entry.producerActive || !entry.ready || entry.target.rtvSlot >= count)
					continue;
				entry.bindingAttempted = true;
				entry.contextMatches = a_context && reinterpret_cast<std::uintptr_t>(a_context) == entry.prepassContextIdentity;
				entry.publicationState.MarkBindingAttempted(entry.contextMatches);
				if (!entry.contextMatches)
					entry.veto = PrepassExtraTargetPublication::Veto::kContextMismatch;
			}
			// FrameBindingEpoch is thread-local: include context and resource identity in this thread-local cache.
			struct BindCache
			{
				std::uint64_t epoch = UINT64_MAX;
				std::uint64_t resourceGeneration = UINT64_MAX;
				ID3D11DeviceContext* context = nullptr;
			};
			thread_local BindCache cache;
			std::uint64_t resourceGeneration = 0;
			for (const auto& entry : g_entries) {
				if (entry.sharedParallax && entry.ready) {
					resourceGeneration = entry.resourceGeneration;
					break;
				}
			}
			if (epoch != cache.epoch || resourceGeneration != cache.resourceGeneration || a_context != cache.context) {
				cache = { epoch, resourceGeneration, a_context };
				// FO4: extra slots follow the engine's six G-buffer targets, left as bound.
				RebindReadyTargets(a_context, count, [](const Entry& a_entry, ID3D11RenderTargetView*& a_slot) {
					auto* const rtv = a_entry.texture->rtv.get();
					const bool changed = a_slot != rtv;
					a_slot = rtv;
					return changed;
				});
			}
			for (auto& entry : g_entries) {
				const bool eye = entry.target.semanticEyePreview;
				const auto format = eye ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8G8_UNORM;
				const auto* producerDefine = eye ? "F4SRF_MSS_PIXEL_IDENTITY_PROTOTYPE" : "F4SRF_SKIN_PRODUCER_ISOLATED";
				if (!entry.target.coveragePreview || !entry.ready || !entry.writing || entry.bindingConfirmed ||
					entry.texture->desc.Format != format ||
					reinterpret_cast<std::uintptr_t>(a_context) != entry.prepassContextIdentity ||
					!ActiveShaderInjectionVariantHasDefine(ShaderInjectionTarget::kDeferredPrepass, producerDefine))
					continue;
				std::array<ID3D11RenderTargetView*, kMaxRenderTargets> targets{};
				a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
				winrt::com_ptr<ID3D11BlendState> blend;
				UINT sampleMask{};
				a_context->OMGetBlendState(blend.put(), nullptr, &sampleMask);
				D3D11_BLEND_DESC blendDesc{};
				if (blend)
					blend->GetDesc(&blendDesc);
				const auto& slot = blendDesc.RenderTarget[blendDesc.IndependentBlendEnable ? entry.target.rtvSlot : 0];
				const auto writeMask = eye ? D3D11_COLOR_WRITE_ENABLE_BLUE : D3D11_COLOR_WRITE_ENABLE_GREEN;
				entry.bindingConfirmed = targets[entry.target.rtvSlot] == entry.texture->rtv.get() && (sampleMask & 1) &&
				                         (!blend || (!slot.BlendEnable && (slot.RenderTargetWriteMask & writeMask)));
				if (eye && entry.bindingConfirmed && g_semanticEyeLightingLifecycle &&
					t_eyeLifetime.phase == semantic_eye::PublicationPhase::kWriting) {
					const auto& desc = entry.texture->desc;
					winrt::com_ptr<ID3D11DepthStencilView> depth;
					a_context->OMGetRenderTargets(0, nullptr, depth.put());
					t_eyeView.material = face_transport::RenderTargetIdentity(targets[3], desc.Width, desc.Height);
					t_eyeView.depth = face_transport::DepthIdentity(depth.get(), desc.Width, desc.Height);
					t_eyeView.payload = face_transport::RenderTargetIdentity(targets[entry.target.rtvSlot], desc.Width, desc.Height);
					t_eyeView.raster = face_transport::ReadRasterMapping(a_context);
				}
				if (!eye && entry.bindingConfirmed && g_skinLightingLifecycle && t_skinView.phase == SkinPhase::kWriting &&
					t_skinView.context == a_context) {
					const auto& desc = entry.texture->desc;
					t_skinView.producer = face_transport::ReadProducerWitness(a_context, desc.Width, desc.Height, t_skinView.epoch);
					// Witness only the first confirmed producer binding in this view.
					a_context->PSGetConstantBuffers(render::kSkinDirectionalConstantsSlot, 1, t_skinView.producerB13.put());
				}
				for (auto* target : targets)
					if (target)
						target->Release();
			}
		}

		void LogTerrainEntry(const Entry& a_entry)
		{
			using face_transport::TerrainEvent;
			const auto& pass = a_entry.passLifetime;
			if (!a_entry.sharedParallax || !a_entry.requestRGBA8 || pass.phase != face_transport::PassPhase::kWriting)
				return;
			const auto replay = pass.TerrainCount(TerrainEvent::kReplay);
			const auto eligible = pass.TerrainCount(TerrainEvent::kLandscapeEligible);
			const auto unavailable = pass.TerrainCount(TerrainEvent::kLandscapeNotOperational);
			const std::size_t bucket = replay ? 2u : (eligible || unavailable ? 1u : 0u);
			if (g_terrainLogSamples[bucket] >= 4)
				return;
			++g_terrainLogSamples[bucket];
			L->info("Face terrain boundary: epoch={} frame={} world_batch={} world_bucket={} hold_checked={} landscape_eligible={} landscape_not_operational={} held={} decal_boundary={} replay={} depth_ready={} depth_fallback={} opaque_cb={} color_cb={} data_cb={} no_target={} queue_wrong_route={} queue_no_scope={} queue_occupied={} queued={} executed={} execution_rejected={} native_color_marker_candidate={}",
				pass.epoch, a_entry.frameSerial, pass.TerrainCount(TerrainEvent::kWorldBatch), pass.TerrainCount(TerrainEvent::kWorldBucket),
				pass.TerrainCount(TerrainEvent::kHoldChecked), eligible, unavailable, pass.TerrainCount(TerrainEvent::kHeld), pass.TerrainCount(TerrainEvent::kDecalBoundary),
				replay, pass.TerrainCount(TerrainEvent::kDepthCopyReady), pass.TerrainCount(TerrainEvent::kDepthCopyFallback),
				pass.TerrainCount(TerrainEvent::kOpaqueCallback), pass.TerrainCount(TerrainEvent::kColorCallback), pass.TerrainCount(TerrainEvent::kDataCallback),
				pass.TerrainCount(TerrainEvent::kNoTarget), pass.TerrainCount(TerrainEvent::kQueueWrongRoute), pass.TerrainCount(TerrainEvent::kQueueNoScope),
				pass.TerrainCount(TerrainEvent::kQueueOccupied), pass.TerrainCount(TerrainEvent::kQueued), pass.TerrainCount(TerrainEvent::kExecuted), pass.TerrainCount(TerrainEvent::kExecutionRejected), pass.TerrainCount(TerrainEvent::kNativeColorMarkerCandidate));
		}

		void PublishTargets()
		{
			g_semanticEyeWriterProbe.store(false, std::memory_order_release);
			g_exactWriterOwner.store(0, std::memory_order_release);
			// Close before any publication work, including early failure paths.
			for (auto& entry : g_entries)
				entry.exactWriterLeaseOpen = false;
			for (const auto& entry : g_entries)
				LogTerrainEntry(entry);
			auto* context = GetImmediateContext();
			const auto count = ReadyRenderTargetCount();
			if (!context || count == 0) {
				if (g_semanticEyeLightingLifecycle)
					RetireSemanticEyePublication();
				for (auto& entry : g_entries) {
					if (entry.sharedParallax && entry.producerActive)
						entry.veto = context ? PrepassExtraTargetPublication::Veto::kResourceUnavailable : PrepassExtraTargetPublication::Veto::kContextMismatch;
				}
				PublishDiagnosticSnapshots();
				return;
			}
			// Confirm the shared diagnostic RTV on this immediate context before unbinding it.
			for (auto& entry : g_entries) {
				if (!entry.sharedParallax || !entry.producerActive || !entry.ready || entry.target.rtvSlot >= count)
					continue;
				entry.contextMatches = reinterpret_cast<std::uintptr_t>(context) == entry.prepassContextIdentity;
				entry.publicationState.contextMatches = entry.contextMatches;
				if (!entry.contextMatches || !entry.bindingAttempted || !entry.texture)
					continue;
				std::array<ID3D11RenderTargetView*, kMaxRenderTargets> outputs{};
				winrt::com_ptr<ID3D11DepthStencilView> depth;
				context->OMGetRenderTargets(entry.target.rtvSlot + 1, outputs.data(), depth.put());
				entry.bindingConfirmed = outputs[entry.target.rtvSlot] == entry.texture->rtv.get();
				entry.publicationState.MarkBindingConfirmed(entry.bindingConfirmed);
				for (auto* output : outputs) {
					if (output)
						output->Release();
				}
			}
			RebindReadyTargets(context, count, [](const Entry& a_entry, ID3D11RenderTargetView*& a_slot) {
				const bool changed = a_slot == a_entry.texture->rtv.get();
				if (changed)
					a_slot = nullptr;
				return changed;
			});
			for (auto& entry : g_entries) {
				if (!entry.target.coveragePreview)
					continue;
				const auto* graphics = GetGraphicsState();
				const bool current = graphics && entry.frameSerial == graphics->frameCount && entry.ready &&
				                     entry.bindingConfirmed && entry.texture && entry.device == GetDevice() &&
				                     entry.resourceGeneration == entry.beginResourceGeneration &&
				                     reinterpret_cast<std::uintptr_t>(context) == entry.prepassContextIdentity;
				if (entry.target.semanticEyePreview) {
					const bool rawReady = current && entry.texture->desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
					bool diagnosticPublished = false;
					if (g_semanticEyeLightingLifecycle) {
						auto key = t_eyeLifetime.key;
						key.generation = entry.resourceGeneration;
						key.frame = entry.frameSerial;
						key.context = reinterpret_cast<std::uintptr_t>(context);
						key.device = reinterpret_cast<std::uintptr_t>(GetDevice());
						bool resourceValid = false;
						if (rawReady) {
							const auto& desc = entry.texture->desc;
							const auto identity = face_transport::ShaderResourceIdentity(entry.texture->srv.get(), desc.Width, desc.Height);
							std::array<ID3D11RenderTargetView*, kMaxRenderTargets> outputs{};
							context->OMGetRenderTargets(static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
							bool unbound = true;
							for (auto* output : outputs) {
								if (!output)
									continue;
								winrt::com_ptr<ID3D11Resource> outputResource;
								output->GetResource(outputResource.put());
								const auto outputIdentity = outputResource.try_as<IUnknown>();
								if (!outputIdentity || (identity && outputIdentity.get() == identity.get()))
									unbound = false;
								output->Release();
							}
							resourceValid = identity && t_eyeView.payload && identity.get() == t_eyeView.payload.get() && unbound &&
							                t_eyeView.material && t_eyeView.depth && t_eyeView.raster.valid;
						}
						diagnosticPublished = t_eyeLifetime.Publish(key, resourceValid);
						if (diagnosticPublished)
							t_eyeView.markers.copy_from(entry.texture->srv.get());
						else
							t_eyeView = {};
					}
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 diagnostic lifetime: frame={} epoch={} generation={} published={} lighting_authorized=false",
							entry.frameSerial, t_eyeLifetime.epoch, entry.resourceGeneration, diagnosticPublished);
					const auto& flush = entry.semanticEyeWriters[static_cast<std::size_t>(SemanticEyeWriterRoute::kImmediateFlush)];
					const auto& record = entry.semanticEyeWriters[static_cast<std::size_t>(SemanticEyeWriterRoute::kCommandBufferDraw)];
					const auto& com = entry.semanticEyeWriters[static_cast<std::size_t>(SemanticEyeWriterRoute::kImmediateCOMDraw)];
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 writer observations: frame={} generation={} flush={}/{}/{}/{} record={}/{}/{}/{} com={}/{}/{}/{} decal_boundary={} order=observed/sampled/om_candidate/rejected coverage_verified=false",
							entry.frameSerial, entry.resourceGeneration, flush.observed, flush.sampled, flush.candidate, flush.rejected,
							record.observed, record.sampled, record.candidate, record.rejected, com.observed, com.sampled, com.candidate, com.rejected, entry.semanticEyeDecalBoundary);
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 writer roles: frame={} flush={}/{}/{} record={}/{}/{} com={}/{}/{} order=zero_candidate/one_candidate/unknown coverage_verified=false",
							entry.frameSerial, flush.ordinaryZero, flush.eyeOne, flush.unknown, record.ordinaryZero, record.eyeOne, record.unknown,
							com.ordinaryZero, com.eyeOne, com.unknown);
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 sample budgets: frame={} flush={}/{} record={}/{} com={}/{} order=ordinary_hint/eye_hint",
							entry.frameSerial, flush.ordinaryBudgetUsed, flush.eyeBudgetUsed, record.ordinaryBudgetUsed, record.eyeBudgetUsed, com.ordinaryBudgetUsed, com.eyeBudgetUsed);
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 signatures: frame={} flush={}/{}/{} record={}/{}/{} com={}/{}/{} order=passed/unknown/rejected writer_veto={:#x} coverage_verified=false",
							entry.frameSerial, flush.signaturePassed, flush.signatureUnknown, flush.signatureRejected,
							record.signaturePassed, record.signatureUnknown, record.signatureRejected,
							com.signaturePassed, com.signatureUnknown, com.signatureRejected, entry.semanticEyeWriterVeto.mask);
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 output rejection detail: frame={} flush_mask={:#x} record_mask={:#x} com_mask={:#x} eye_rejected={}/{}/{}",
							entry.frameSerial, flush.outputRejectMask, record.outputRejectMask, com.outputRejectMask,
							flush.eyeOutputRejected, record.eyeOutputRejected, com.eyeOutputRejected);
					if (entry.producerActive)
						CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye raw RT7 publication: frame={} generation={} raw_ready={} final_ownership=false lighting_authorized=false",
							entry.frameSerial, entry.resourceGeneration, rawReady);
					render::RunRenderCallback(entry.owner, "MSS Eye raw coverage", [&] {
						entry.target.coveragePreview(rawReady ? entry.texture->srv.get() : nullptr, entry.frameSerial, entry.resourceGeneration);
					});
					continue;
				}
				if (g_skinLightingLifecycle && current && !t_skinView.nested && t_skinView.phase == SkinPhase::kWriting &&
					t_skinView.context == context && t_skinView.frame == entry.frameSerial &&
					entry.texture->desc.Format == DXGI_FORMAT_R8G8_UNORM) {
					t_skinView.phase = SkinPhase::kProducerComplete;
					t_skinView.generation = entry.resourceGeneration;
					t_skinView.markers.copy_from(entry.texture->srv.get());
				}
				entry.skinLightingVeto = !current                ? SkinLightingVeto::kProducerUnavailable :
				                         entry.skinDecalBoundary ? SkinLightingVeto::kDecalBoundaryUnverified :
				                                                   SkinLightingVeto::kWriterCoverageUnverified;
				g_skinLightingUiVeto.store(entry.skinLightingVeto, std::memory_order_release);
				if (entry.producerActive)
					CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "Skin Lighting rejected: frame={} generation={} reason={} effective=Native",
						entry.frameSerial, entry.resourceGeneration, !current ? "producer_unavailable" : entry.skinDecalBoundary ? "decal_boundary_unverified" :
																																   "writer_coverage_unverified");
				if (entry.producerActive)
					CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "Skin Coverage publication: frame={} generation={} accepted={} define_and_binding_witness={} reason={}",
						entry.frameSerial, entry.resourceGeneration, current, entry.bindingConfirmed,
						current ? "none" : !entry.ready        ? "resource_unavailable" :
									   !entry.bindingConfirmed ? "variant_or_output_unverified" :
																 "stale_pass");
				render::RunRenderCallback(entry.owner, "Prepass experimental coverage", [&] {
					entry.target.coveragePreview(current ? entry.texture->srv.get() : nullptr, entry.frameSerial, entry.resourceGeneration);
				});
			}

			for (const auto& entry : g_entries) {
				if (!entry.ready || !entry.target.publishSlot)
					continue;
				auto* srv = entry.texture->srv.get();
				BindFrameShaderResources(context, ShaderStage::kPixel, *entry.target.publishSlot, 1, &srv);
			}
			for (auto& entry : g_entries) {
				if (!entry.sharedParallax || !entry.producerActive)
					continue;
				const auto setVeto = [&entry](PrepassExtraTargetPublication::Veto a_veto) { entry.veto = a_veto; };
				if (!entry.ready || !entry.writing || !entry.texture || entry.device != GetDevice()) {
					setVeto(PrepassExtraTargetPublication::Veto::kResourceUnavailable);
					continue;
				}
				if (!entry.contextMatches) {
					setVeto(PrepassExtraTargetPublication::Veto::kContextMismatch);
					continue;
				}
				if (!face_transport::PublicationGenerationMatches(entry.beginResourceGeneration, entry.resourceGeneration)) {
					setVeto(PrepassExtraTargetPublication::Veto::kGenerationMismatch);
					continue;
				}
				if (!entry.bindingAttempted) {
					setVeto(PrepassExtraTargetPublication::Veto::kBindingNotAttempted);
					continue;
				}
				if (!entry.bindingConfirmed) {
					setVeto(PrepassExtraTargetPublication::Veto::kBindingNotConfirmed);
					continue;
				}
				D3D11_TEXTURE2D_DESC actual{};
				entry.texture->resource->GetDesc(&actual);
				if (actual.Width != entry.texture->desc.Width || actual.Height != entry.texture->desc.Height ||
					actual.Format != entry.target.format || actual.Format == DXGI_FORMAT_UNKNOWN) {
					setVeto(PrepassExtraTargetPublication::Veto::kPublicationFailed);
					continue;
				}
				bool srvBound = true;
				if (entry.target.publishSlot) {
					ID3D11ShaderResourceView* bound = nullptr;
					GetStageBindings(context, ShaderStage::kPixel, *entry.target.publishSlot, 1, &bound);
					srvBound = bound == entry.texture->srv.get();
					if (bound)
						bound->Release();
				}
				std::array<ID3D11RenderTargetView*, kMaxRenderTargets> outputs{};
				winrt::com_ptr<ID3D11DepthStencilView> depth;
				context->OMGetRenderTargets(entry.target.rtvSlot + 1, outputs.data(), depth.put());
				const bool rtvUnbound = outputs[entry.target.rtvSlot] != entry.texture->rtv.get();
				for (auto* output : outputs) {
					if (output)
						output->Release();
				}
				entry.srvBindingConfirmed = srvBound;
				entry.publicationState.srvBindingConfirmed = srvBound;
				const bool resourceMatches = actual.Width == entry.texture->desc.Width && actual.Height == entry.texture->desc.Height &&
				                             actual.Format == entry.target.format && actual.Format != DXGI_FORMAT_UNKNOWN &&
				                             entry.resourceGeneration == entry.beginResourceGeneration;
				if (!srvBound || !rtvUnbound || entry.publicationId == (std::numeric_limits<std::uint64_t>::max)() ||
					!entry.publicationState.TryPublish(entry.writing, resourceMatches, srvBound, rtvUnbound)) {
					setVeto(PrepassExtraTargetPublication::Veto::kPublicationFailed);
					continue;
				}
				entry.published = true;
				entry.writing = false;
				entry.accumulationWitness.Reset();
				entry.receiverWitness.Reset();
				++entry.publicationId;
				entry.publicationState.publicationId = entry.publicationId;
				if (g_lightingLifecycleHooked)
					entry.passLifetime.Publish(entry.frameSerial, entry.resourceGeneration, entry.publicationId);
				// Consumer view/light association is checked at the DFLight bind; no publication alone enables sampling.
				entry.consumerEligible = false;
				entry.veto = entry.requestRGBA8 && actual.Format != DXGI_FORMAT_R8G8B8A8_UNORM ?
				                 PrepassExtraTargetPublication::Veto::kDiagnosticFormatUnavailable :
				                 PrepassExtraTargetPublication::Veto::kUnverifiedViewAndLightAssociation;
			}
			PublishDiagnosticSnapshots();
		}
	}

	std::optional<PrepassExtraTargetId> RegisterPrepassExtraTarget(Feature& a_owner, PrepassExtraTarget a_target)
	{
		if (a_target.rtvSlot >= kMaxRenderTargets || !a_target.active ||
			std::ranges::any_of(g_entries, [&](const Entry& a_entry) { return a_entry.target.rtvSlot == a_target.rtvSlot; })) {
			L->error("Prepass target {} has an invalid or taken render target slot {}.", a_target.name, a_target.rtvSlot);
			return std::nullopt;
		}
		if (!g_hooked) {
			if (!RegisterPreDeferredPrePass(&BeginPrepass, kBeginPriority) ||
				!RegisterPostDeferredPrePass(&PublishTargets)) {
				return std::nullopt;
			}
			g_hooked = true;
		}
		if (a_target.semanticEyePreview) {
			g_semanticEyeLightingLifecycle = RegisterSemanticEyeLightingLifecycle();
			if (!g_semanticEyeLightingLifecycle)
				L->warn("MSS Eye RT7 diagnostic lighting lifecycle unavailable");
		}
		g_entries.push_back({ .owner = &a_owner, .target = std::move(a_target) });
		return g_entries.size() - 1;
	}

	std::optional<PrepassExtraTargetId> RegisterParallaxFaceTransportTarget(
		Feature& a_owner, std::function<bool()> a_active, std::function<bool()> a_requestRGBA8,
		PrepassExtraTargetPublicationCallback a_publication)
	{
		const auto contributorRegistration = face_transport::RegisterContributorContract(
			static_cast<bool>(a_active), static_cast<bool>(a_publication));
		if (!RenderHookRegistrationAllowed("RegisterParallaxFaceTransportTarget") || !contributorRegistration.producerCallbackRegistered)
			return std::nullopt;
		auto found = std::ranges::find_if(g_entries, [](const Entry& a_entry) { return a_entry.sharedParallax; });
		if (found == g_entries.end()) {
			if (std::ranges::any_of(g_entries, [](const Entry& a_entry) { return a_entry.target.rtvSlot == render::kParallaxShadowTargetSlot; }))
				return std::nullopt;
			if (!g_hooked) {
				if (!RegisterPreDeferredPrePass(&BeginPrepass, kBeginPriority) || !RegisterPostDeferredPrePass(&PublishTargets))
					return std::nullopt;
				g_hooked = true;
			}
			g_entries.push_back({ .owner = &a_owner,
				.target = { .name = "Shared/ParallaxFaceTransport", .rtvSlot = render::kParallaxShadowTargetSlot, .format = DXGI_FORMAT_R8_UNORM, .clear = { 1, 0, 0, 0 }, .publishSlot = render::kParallaxShadowSlot },
				.sharedParallax = true });
			found = std::prev(g_entries.end());
		}
		if (!g_lightingLifecycleAttempted) {
			g_lightingLifecycleAttempted = true;
			const bool pre = RegisterPreDeferredLightsImpl(&BeginFaceTransportLighting, HookPriority::EnclosingPre);
			const bool post = RegisterPostDeferredLightsImpl(&RetireFaceTransportLighting, HookPriority::EnclosingPost);
			g_lightingLifecycleHooked = pre && post;
			const bool compositePre = RegisterPreDeferredComposite(&BeginCompositeFace, HookPriority::EnclosingPre);
			const bool compositePost = RegisterPostDeferredComposite(&EndCompositeFace, HookPriority::EnclosingPost);
			const bool secondCompositePre = RegisterPreSecondDeferredComposite(&EndCompositeFace, HookPriority::EnclosingPre);
			g_compositeHooks = compositePre && compositePost && secondCompositePre;
			if (!g_lightingLifecycleHooked)
				L->warn("Face transport lighting lifetime unavailable; Consumer remains Native.");
		}
		found->contributors.push_back({ .owner = &a_owner,
			.active = std::move(a_active),
			.requestRGBA8 = std::move(a_requestRGBA8),
			.telemetry = std::move(a_publication),
			.registration = contributorRegistration });
		return static_cast<PrepassExtraTargetId>(std::distance(g_entries.begin(), found));
	}

	void AttachParallaxFaceTransportTarget(ShaderReplacementRegistration& a_registration)
	{
		AttachParallaxFaceTransportTargetWithCallback(a_registration, {});
	}

	void CaptureParallaxFaceTransportProducerView(ID3D11DeviceContext* a_context) noexcept
	{
		if (!a_context || a_context != GetImmediateContext())
			return;
		ID3D11Buffer* sharedData = nullptr;
		a_context->PSGetConstantBuffers(render::kSharedDataSlot, 1, &sharedData);
		for (auto& entry : g_entries) {
			if (!entry.sharedParallax || !entry.ready || !entry.writing)
				continue;
			if (!sharedData) {
				entry.producerViewAmbiguous = true;
				entry.producerLightSnapshotAmbiguous = true;
				continue;
			}
			if (!entry.producerSharedData)
				entry.producerSharedData.copy_from(sharedData);
			else if (entry.producerSharedData.get() != sharedData)
				entry.producerViewAmbiguous = true;
			render::DirectionalLightSnapshot snapshot{};
			if (!render::GetDirectionalLightSnapshot(sharedData, snapshot) || snapshot.frameSerial != entry.frameSerial) {
				entry.producerLightSnapshotAmbiguous = true;
				continue;
			}
			if (!entry.producerLightSnapshotValid) {
				entry.producerLight = snapshot;
				entry.producerLightSnapshotValid = true;
			} else if (entry.producerLight.frameSerial != snapshot.frameSerial ||
					   entry.producerLight.directionWS != snapshot.directionWS) {
				entry.producerLightSnapshotAmbiguous = true;
			}
		}
		if (sharedData)
			sharedData->Release();
	}

	void ObserveParallaxFaceTransportMatchedDraw(ID3D11DeviceContext* a_context) noexcept
	{
		if (!g_lightingLifecycleHooked || !a_context || a_context != GetImmediateContext())
			return;
		face_transport::MatchedFaceDispatchScope::Mark(a_context);
		for (auto& entry : g_entries) {
			if (!entry.sharedParallax || !entry.ready || !entry.writing || !entry.texture ||
				entry.passLifetime.phase != face_transport::PassPhase::kWriting || entry.producerWitnessAmbiguous)
				continue;
			const auto& desc = entry.texture->desc;
			auto witness = face_transport::ReadProducerWitness(a_context, desc.Width, desc.Height, entry.passLifetime.epoch);
			const auto expected = face_transport::RenderTargetIdentity(entry.texture->rtv.get(), desc.Width, desc.Height);
			if (!witness.Valid() || !expected || witness.resources[4].get() != expected.get()) {
				entry.producerWitnessAmbiguous = true;
				continue;
			}
			if (!entry.producerWitnessSeen) {
				entry.producerWitness = std::move(witness);
				entry.producerWitnessSeen = true;
				// First matched draw only. These ordered copies are inputs for
				// the later GPU matrix comparison, not proof of equality.
				const bool vertexFrozen = entry.producerVertexMatrices.Get(entry.passLifetime.epoch) != nullptr;
				const bool pixelFrozen = entry.producerPixelMatrices.Freeze(a_context, false, entry.passLifetime.epoch);
				if (!vertexFrozen || !pixelFrozen) {
					entry.producerVertexMatrices.Reset();
					entry.producerPixelMatrices.Reset();
				}
			} else if (!entry.producerWitness.Matches(witness) || entry.producerWitness.producerMRT3.get() != witness.producerMRT3.get()) {
				entry.producerWitnessAmbiguous = true;
			}
		}
	}

	ID3D11ShaderResourceView* GetParallaxFaceTransportMatrixWitness(ID3D11DeviceContext* a_context, bool a_vertex, bool a_lighting) noexcept
	{
		if (!g_lightingLifecycleHooked || !a_context || a_context != GetImmediateContext())
			return nullptr;
		for (auto& entry : g_entries) {
			if (!entry.sharedParallax || !entry.ready || !entry.texture || entry.producerWitnessAmbiguous)
				continue;
			const auto epoch = entry.passLifetime.epoch;
			if (a_lighting) {
				if (!entry.passLifetime.Matches(entry.frameSerial, epoch, entry.resourceGeneration, entry.publicationId) || !entry.producerWitnessSeen || !entry.producerPixelMatrices.Get(epoch))
					return nullptr;
			} else {
				if (!entry.writing || entry.passLifetime.phase != face_transport::PassPhase::kWriting)
					return nullptr;
				if (a_vertex && !entry.producerVertexMatrices.Get(epoch) && !entry.producerWitnessSeen) {
					if (!entry.producerVertexMatrices.Freeze(a_context, true, epoch))
						return nullptr;
				}
				if (!a_vertex && (!entry.producerWitnessSeen || !entry.producerPixelMatrices.Get(epoch)))
					return nullptr;
			}
			return entry.producerVertexMatrices.View(epoch);
		}
		return nullptr;
	}

	ID3D11RenderTargetView* GetParallaxFaceTransportWritingRTV(ID3D11DeviceContext* a_context) noexcept
	{
		if (!a_context || a_context != GetImmediateContext())
			return nullptr;
		for (const auto& entry : g_entries) {
			if (entry.sharedParallax && entry.ready && entry.writing && entry.texture && entry.target.format == DXGI_FORMAT_R8G8B8A8_UNORM && !entry.rgbaFallback)
				return entry.texture->rtv.get();
		}
		return nullptr;
	}

	std::optional<face_transport::exact_draw::WritingLease> GetExactDrawWritingLease(ID3D11DeviceContext* a_context) noexcept
	{
		using namespace face_transport::exact_draw;
		if (g_exactWriterOwner.load(std::memory_order_acquire) != GetCurrentThreadId())
			return std::nullopt;
		if (!g_lightingLifecycleHooked || !a_context || a_context != GetImmediateContext())
			return std::nullopt;
		const auto* graphics = GetGraphicsState();
		const auto* device = GetDevice();
		if (!graphics || !device)
			return std::nullopt;

		std::optional<WritingLease> result;
		for (const auto& entry : g_entries) {
			if (!entry.sharedParallax)
				continue;
			// The registry has one shared target. Do not select arbitrarily
			// if this invariant is violated.
			if (result || !entry.texture)
				return std::nullopt;
			const bool live = entry.ready && entry.writing && entry.producerActive && !entry.published && entry.device == device;
			const bool rgba8 = entry.target.rtvSlot == 6 && entry.requestRGBA8 && entry.target.format == DXGI_FORMAT_R8G8B8A8_UNORM && !entry.rgbaFallback;
			const WritingLeaseFacts facts{
				.identity = { a_context, entry.texture->rtv.get(), entry.passLifetime.epoch, entry.resourceGeneration, entry.frameSerial },
				.immediateContext = GetImmediateContext(),
				.prepassContextIdentity = entry.prepassContextIdentity,
				.beginGeneration = entry.beginResourceGeneration,
				.currentFrame = graphics->frameCount,
				.open = entry.exactWriterLeaseOpen,
				.eligible = live && rgba8
			};
			result = SelectWritingLease(facts, entry.passLifetime, entry.publicationState);
			if (!result)
				return std::nullopt;
		}
		return result;
	}

	// Separate diagnostic samples from the existing flush/record budgets.
	// This entry has no production call site until installation is verified.
	void face_transport::exact_draw::ReadExactWriterEvidence(ID3D11DeviceContext* a_context, Site a_site, const RuntimeWriterToken& a_token) noexcept
	{
		const auto lease = GetExactDrawWritingLease(a_context);
		if (!lease || *lease != a_token.lease)
			return;
		for (const auto& entry : g_entries) {
			if (!entry.sharedParallax || !entry.texture || entry.texture->rtv.get() != lease->payloadView)
				continue;
			using Kind = face_transport::WriterObservationKind;
			if (a_token.kind == Kind::kPrepassCandidate) {
				const auto result = face_transport::ReadOutputStateWitness(a_context, a_token.expectedPS.get(), entry.texture->rtv.get());
				L->info("Face exact draw prepass: site={} epoch={} frame={} pixel_id={:#x} matched_face={} output={} coverage_verified=false",
					static_cast<unsigned>(a_site), lease->epoch, lease->frame, a_token.pixelId, a_token.matchedFace, static_cast<unsigned>(result));
			} else if (a_token.kind == Kind::kNonPrepass) {
				const bool known = entry.producerWitnessSeen && !entry.producerWitnessAmbiguous;
				const face_transport::ViewWitness unknownProducer{};
				const auto scope = face_transport::ReadWriterScope(a_context, known ? entry.producerWitness : unknownProducer,
					entry.texture->rtv.get(), entry.texture->desc.Width, entry.texture->desc.Height);
				const auto om = face_transport::ReadWriterOMState(a_context, a_token.expectedPS.get());
				const bool effect = static_cast<ShaderInjectionTarget>(a_token.target) == ShaderInjectionTarget::kEffect;
				const auto signature = effect && om.pixelMatches ? face_transport::ReadEffectPixelSignature(a_token.expectedPS.get()) : face_transport::EffectPixelSignature::kUnknown;
				const bool omCandidate = face_transport::IsEffectDecalOMCandidate(effect && signature == face_transport::EffectPixelSignature::kColorOnly, scope, om);
				L->info("Face exact draw nonprepass: site={} epoch={} frame={} target={} pixel_id={:#x} ps_match={} producer_known={} identities_complete={} target0_is_albedo={} exact_depth={} exact_payload_slot6={} signature={} om_candidate_only={} other_stage_verified=false coverage_verified=false",
					static_cast<unsigned>(a_site), lease->epoch, lease->frame, a_token.target, a_token.pixelId, om.pixelMatches,
					scope.producerKnown, scope.identitiesComplete, scope.target0IsAlbedo, scope.exactDepth, scope.exactPayloadSlot6, static_cast<unsigned>(signature), omCandidate);
			} else {
				L->info("Face exact draw unsupported: site={} epoch={} frame={} kind={} coverage_verified=false",
					static_cast<unsigned>(a_site), lease->epoch, lease->frame, static_cast<unsigned>(a_token.kind));
			}
			return;
		}
	}

	void ObserveParallaxFaceTransportOutputState(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedPS, bool a_recordDraw, bool a_matchedFace) noexcept
	{
		if (!a_context || a_context != GetImmediateContext())
			return;
		auto& budget = g_outputWitnessBudgets[face_transport::OutputWitnessBudgetIndex(a_recordDraw, a_matchedFace)];
		if (budget.total >= face_transport::OutputWitnessBudget::kTotalLimit)
			return;
		for (auto& entry : g_entries) {
			if (!entry.sharedParallax || !entry.ready || !entry.writing || !entry.texture || entry.rgbaFallback ||
				entry.target.format != DXGI_FORMAT_R8G8B8A8_UNORM || entry.passLifetime.phase != face_transport::PassPhase::kWriting)
				continue;
			if (!budget.TryAcquire(entry.passLifetime.epoch))
				return;
			const auto result = face_transport::ReadOutputStateWitness(a_context, a_expectedPS, entry.texture->rtv.get());
			if (result != face_transport::OutputStateWitness::kCandidate)
				entry.passLifetime.ObserveUnsupportedWriter(face_transport::WriterVetoReason::kOutputState);
			L->info("Face output witness: epoch={} frame={} record={} matched_face={} sample={} result={} coverage_verified=false",
				entry.passLifetime.epoch, entry.frameSerial, a_recordDraw, a_matchedFace, budget.total, static_cast<unsigned>(result));
			return;
		}
	}

	void ObserveParallaxFaceTransportNonPrepass(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedPS, std::uint8_t a_target, std::uint32_t a_pixelId, bool a_recordDraw) noexcept
	{
		if (!a_context || a_context != GetImmediateContext())
			return;
		for (const auto& entry : g_entries) {
			if (!entry.sharedParallax || !entry.ready || !entry.writing || !entry.texture || entry.rgbaFallback ||
				entry.target.format != DXGI_FORMAT_R8G8B8A8_UNORM || entry.passLifetime.phase != face_transport::PassPhase::kWriting)
				continue;
			const bool known = entry.producerWitnessSeen && !entry.producerWitnessAmbiguous;
			auto& budget = g_nonPrepassBudgets[face_transport::OutputWitnessBudgetIndex(a_recordDraw, known)];
			if (!budget.TryAcquire(entry.passLifetime.epoch))
				return;
			const face_transport::ViewWitness unknownProducer{};
			const auto scope = face_transport::ReadWriterScope(a_context, known ? entry.producerWitness : unknownProducer, entry.texture->rtv.get(), entry.texture->desc.Width, entry.texture->desc.Height);
			const auto* target = GetShaderInjectionTarget(static_cast<ShaderInjectionTarget>(a_target));
			L->info("Face nonprepass witness: epoch={} frame={} record={} target={} pixel_id={:#x} producer_known={} rtvs={:#x} overlap={:#x} depth_bound={} depth_overlap={} payload_bound={} identities_complete={} target0_is_albedo={} exact_depth={} exact_payload_slot6={} coverage_verified=false",
				entry.passLifetime.epoch, entry.frameSerial, a_recordDraw, target ? target->name : "unknown", a_pixelId, scope.producerKnown,
				scope.boundRTVs, scope.overlappingRTVs, scope.depthBound, scope.depthOverlap, scope.payloadBound, scope.identitiesComplete, scope.target0IsAlbedo, scope.exactDepth, scope.exactPayloadSlot6);
			const auto om = face_transport::ReadWriterOMState(a_context, a_expectedPS);
			L->info("Face nonprepass OM: epoch={} frame={} record={} pixel_id={:#x} ps_match={} independent_blend={} alpha_to_coverage={} sample_mask={:#x} write_masks={:#x} blend_slots={:#x} logic_slots={:#x} rt0_src={} rt0_dst={} rt0_op={} depth_bound={} depth_enabled={} depth_write_enabled={} depth_read_only={} depth_func={} stencil_enabled={} stencil_write_mask={:#x} coverage_verified=false",
				entry.passLifetime.epoch, entry.frameSerial, a_recordDraw, a_pixelId, om.pixelMatches, om.independentBlend, om.alphaToCoverage,
				om.sampleMask, om.writeMasks, om.blendSlots, om.logicSlots, om.rt0SrcBlend, om.rt0DstBlend, om.rt0BlendOp,
				om.depthBound, om.depthEnabled, om.depthWriteEnabled, om.depthReadOnly, om.depthFunc, om.stencilEnabled, om.stencilWriteMask);
			if (static_cast<ShaderInjectionTarget>(a_target) == ShaderInjectionTarget::kEffect) {
				const auto signature = om.pixelMatches ? face_transport::ReadEffectPixelSignature(a_expectedPS) : face_transport::EffectPixelSignature::kUnknown;
				const bool omCandidate = face_transport::IsEffectDecalOMCandidate(signature == face_transport::EffectPixelSignature::kColorOnly, scope, om);
				winrt::com_ptr<ID3D11GeometryShader> geometry;
				winrt::com_ptr<ID3D11HullShader> hull;
				winrt::com_ptr<ID3D11DomainShader> domain;
				a_context->GSGetShader(geometry.put(), nullptr, nullptr);
				a_context->HSGetShader(hull.put(), nullptr, nullptr);
				a_context->DSGetShader(domain.put(), nullptr, nullptr);
				L->info("Face effect signature: epoch={} frame={} record={} pixel_id={:#x} ps_match={} signature={} om_candidate_only={} gs_bound={} hs_bound={} ds_bound={} other_stage_verified=false coverage_verified=false",
					entry.passLifetime.epoch, entry.frameSerial, a_recordDraw, a_pixelId, om.pixelMatches, static_cast<unsigned>(signature),
					omCandidate, static_cast<bool>(geometry), static_cast<bool>(hull), static_cast<bool>(domain));
			}
			return;
		}
	}

	bool RegisterSkinLightingLifecycle() noexcept
	{
		const bool pre = RegisterPreDeferredLightsImpl([] {
			++t_skinLightingDepth;
			if (t_skinLightingDepth != 1)
				t_skinView.nested = true;
			if (t_skinView.phase == SkinPhase::kProducerComplete)
				t_skinView.phase = SkinPhase::kLighting;
		},
			HookPriority::EnclosingPre);
		const bool post = RegisterPostDeferredLightsImpl([] {
			if (t_skinLightingDepth && --t_skinLightingDepth == 0) {
				RetireSkinComposite();
				const auto ambient = g_skinAmbientRequest.load(std::memory_order_acquire);
				if (ambient && t_skinView.phase == SkinPhase::kLighting &&
					!t_skinView.nested && t_skinView.frame == GetFrameCount() && t_skinView.markers) {
					const auto entry = std::ranges::find_if(g_entries, [](const Entry& e) {
						return e.target.coveragePreview && e.owner->IsEnabled() && e.ready && e.texture &&
						       e.texture->srv.get() == t_skinView.markers.get() && e.resourceGeneration == t_skinView.generation;
					});
					if (entry != g_entries.end())
						t_skinComposite = { t_skinView.frame, t_skinView.epoch, t_skinView.generation, t_skinView.context,
							t_skinView.device, t_skinView.producer, ambient, entry->texture->desc.Width, entry->texture->desc.Height };
				}
				t_skinView.phase = SkinPhase::kRetired;
				RetirePreviewStatus();
				t_skinView.markers = nullptr;
				t_skinView.producerB13 = nullptr;
			}
		},
			HookPriority::EnclosingPost);
		g_skinLightingLifecycle = pre && post;
		return g_skinLightingLifecycle;
	}

	HairPreviewSettings GetHairPreviewSettings() noexcept
	{
		const auto request = g_skinLightingRequest.load(std::memory_order_acquire);
		return request ? request->hair : HairPreviewSettings{};
	}

	void SetHairPreviewSettings(const HairPreviewSettings& a_settings)
	{
		const auto valid = [](float value, float minimum) {
			return std::isfinite(value) && value >= minimum && value <= 1.0f;
		};
		if (a_settings.mode > 3 || !valid(a_settings.threshold, 0.0f) || !valid(a_settings.softness, 0.001f) ||
			!valid(a_settings.influence, 0.0f) ||
			!valid(a_settings.scalarThreshold, 0.0f) || !valid(a_settings.scalarSoftness, 0.001f) ||
			!(a_settings.diffuseStrength >= 0 && a_settings.diffuseStrength <= 4) ||
			!(a_settings.specularStrength >= 0 && a_settings.specularStrength <= 4) ||
			!(a_settings.specularWidth >= 0.5f && a_settings.specularWidth <= 2.0f) ||
			!std::ranges::all_of(a_settings.tint, [&](float value) { return valid(value, 0.0f); }) ||
			!std::ranges::all_of(a_settings.lightTint, [&](float value) { return valid(value, 0.0f); }) ||
			!std::ranges::all_of(a_settings.specularTint, [&](float value) { return valid(value, 0.0f); }))
			return;
		const std::scoped_lock lock(g_previewStatusMutex);
		const auto previous = g_skinLightingRequest.load(std::memory_order_acquire);
		auto request = previous ? *previous : SkinLightingRequest{};
		if (previous && previous->hair == a_settings)
			return;
		request.hair = a_settings;
		request.revision = ++g_nextPreviewRevision;
		g_previewStatus = { .requestRevision = request.revision, .requestedMode = request.mode, .hairRequested = a_settings.enabled && a_settings.mode >= 2, .policy = request.policy, .request = request };
		g_skinLightingRequest.store(std::make_shared<const SkinLightingRequest>(request), std::memory_order_release);
	}

	void SetSkinLightingRequest(const skin_lighting::ReceiverConstants& a_request, skin_lighting::SelectionPolicy a_policy)
	{
		const auto inRange = [](float a_value, float a_min, float a_max) {
			return std::isfinite(a_value) && a_value >= a_min && a_value <= a_max;
		};
		const auto tintValid = [&](const auto& a_tint) {
			return std::ranges::all_of(a_tint, [&](float value) { return inRange(value, 0.0f, 1.0f); });
		};
		const bool valid = a_request.mode <= 3 && inRange(a_request.ramp[0], 0.0f, 1.0f) &&
		                   inRange(a_request.ramp[1], 0.001f, 1.0f) && inRange(a_request.ramp[2], 0.0f, 4.0f) &&
		                   inRange(a_request.ramp[3], 0.0f, 1.0f) && tintValid(a_request.lightTint) && tintValid(a_request.shadowTint);
		const std::scoped_lock lock(g_previewStatusMutex);
		const auto revision = ++g_nextPreviewRevision;
		const auto values = valid ? a_request : skin_lighting::ReceiverConstants{};
		const auto hair = GetHairPreviewSettings();
		g_previewStatus = { .requestRevision = revision, .requestedMode = values.mode, .hairRequested = hair.enabled && hair.mode >= 2, .policy = a_policy, .lastResult = valid ? BindingResult::kNotRequested : BindingResult::kInvalidArguments, .request = values };
		g_skinLightingRequest.store(std::make_shared<const SkinLightingRequest>(SkinLightingRequest{ values, a_policy, revision, hair }), std::memory_order_release);
	}

	void BeginSkinDecalPhase() noexcept
	{
		if (g_skinLightingLifecycle && t_skinView.phase == SkinPhase::kWriting)
			t_skinView.decalOpen = true;
	}

	void ObserveSkinDecalReplayBypass(ID3D11DeviceContext* a_context) noexcept
	{
		if (g_skinLightingLifecycle && t_skinView.decalOpen && a_context == t_skinView.context)
			++t_skinView.decalReplayBypasses;
	}

	void EndSkinDecalPhase() noexcept
	{
		if (g_skinLightingLifecycle && t_skinView.decalOpen) {
			t_skinView.decalOpen = false;
			t_skinView.decalCompleted = true;
			CS_LOG_EVERY_MS(L, 2000, spdlog::level::info,
				"Skin decal audit: frame={} epoch={} observed_draws={} replay_invalidation_bypasses={} state_unobserved={} depth_writable={} front_stencil_writable={} back_stencil_writable={} preserving_depth_stencil={} full_phase_coverage=false",
				t_skinView.frame, t_skinView.epoch, t_skinView.decalSubmissions, t_skinView.decalReplayBypasses,
				t_skinView.decalDepthStencil[0], t_skinView.decalDepthStencil[1], t_skinView.decalDepthStencil[2],
				t_skinView.decalDepthStencil[3], t_skinView.decalDepthStencil[4]);
		}
	}

	void StageSkinLightingDraw(ID3D11DeviceContext* a_context, std::optional<skin_lighting::ScopedReceiverBindings>& a_scope,
		bool (*a_ownsLiveSlots)(ID3D11DeviceContext*) noexcept, bool a_record) noexcept
	{
		if (!g_skinLightingLifecycle)
			return;
		if ((a_ownsLiveSlots || a_record) && t_skinView.decalOpen && a_context == t_skinView.context) {
			++t_skinView.decalSubmissions;
			winrt::com_ptr<ID3D11DepthStencilState> state;
			UINT reference = 0;
			a_context->OMGetDepthStencilState(state.put(), &reference);
			D3D11_DEPTH_STENCIL_DESC desc{};
			if (state)
				state->GetDesc(&desc);
			const auto result = skin_lighting::ClassifyWriterDepthStencil(state ? &desc : nullptr);
			++t_skinView.decalDepthStencil[static_cast<std::size_t>(result)];
		}
		if (t_skinView.phase != SkinPhase::kLighting || t_skinView.nested || t_skinLightingDepth != 1 ||
			t_skinView.context != a_context || t_skinView.device != GetDevice() ||
			t_skinView.frame != GetFrameCount() || !t_skinView.markers)
			return NoteSkinResult(BindingResult::kPublicationUnavailable);
		const auto request = g_skinLightingRequest.load(std::memory_order_acquire);
		if (!request || (request->mode == 0 && (!request->hair.enabled || request->hair.mode < 2)))
			return NoteSkinResult(BindingResult::kNotRequested);
		const auto current = std::ranges::find_if(g_entries, [](const Entry& entry) {
			return entry.target.coveragePreview && entry.ready && entry.texture &&
			       entry.device == t_skinView.device && entry.resourceGeneration == t_skinView.generation &&
			       entry.frameSerial == t_skinView.frame && entry.texture->srv.get() == t_skinView.markers.get();
		});
		if (current == g_entries.end() || !current->owner->IsEnabled())
			return NoteSkinResult(BindingResult::kGenerationMismatch);
		auto* shader = GetActualSkinReceiverShader(a_context);
		if (!shader)
			return NoteSkinResult(BindingResult::kShaderMismatch);
		if (a_ownsLiveSlots && !a_ownsLiveSlots(a_context))
			return NoteSkinResult(BindingResult::kObserverUnavailable);
		const auto& textureDesc = current->texture->desc;
		const auto consumer = face_transport::ReadConsumerWitness(a_context, textureDesc.Width, textureDesc.Height, t_skinView.epoch);
		const auto accumulation = face_transport::ReadAccumulationTargets(a_context, textureDesc.Width, textureDesc.Height);
		const auto& producer = t_skinView.producer;
		winrt::com_ptr<ID3D11DepthStencilView> drawDepth;
		a_context->OMGetRenderTargets(0, nullptr, drawDepth.put());
		const auto depthIdentity = face_transport::DepthIdentity(drawDepth.get(), textureDesc.Width, textureDesc.Height);
		const bool directDepthMatch = producer.resources[3] &&
		                              producer.resources[3].get() == consumer.resources[3].get() &&
		                              producer.resources[3].get() == depthIdentity.get();
		const bool rasterMatch = producer.mapping.Matches(consumer.mapping) &&
		                         consumer.mapping.Matches(accumulation.raster);
		const bool accumulationMatch = accumulation.views[0] && accumulation.views[1] &&
		                               accumulation.views[0].get() != accumulation.views[1].get();
		winrt::com_ptr<ID3D11BlendState> blend;
		UINT sampleMask = 0;
		a_context->OMGetBlendState(blend.put(), nullptr, &sampleMask);
		D3D11_BLEND_DESC blendDesc{};
		if (blend)
			blend->GetDesc(&blendDesc);
		const auto additiveTarget = [](const D3D11_RENDER_TARGET_BLEND_DESC& a_target) {
			return a_target.BlendEnable && a_target.SrcBlend == D3D11_BLEND_ONE &&
			       a_target.DestBlend == D3D11_BLEND_ONE && a_target.BlendOp == D3D11_BLEND_OP_ADD &&
			       a_target.RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL;
		};
		const bool additiveBlend = blend && !blendDesc.AlphaToCoverageEnable && (sampleMask & 1) &&
		                           additiveTarget(blendDesc.RenderTarget[0]) &&
		                           additiveTarget(blendDesc.RenderTarget[blendDesc.IndependentBlendEnable ? 1 : 0]);
		const bool materialMatch = producer.producerMRT3 && producer.producerMRT3.get() == consumer.resources[2].get();
		CS_LOG_EVERY_MS(L, 2000, spdlog::level::info,
			"Skin BlendSplit draw: frame={} epoch={} generation={} descriptor=0x01200202 boundary={} material_mrt3_match={} direct_depth_match={} raster_match={} two_accumulation_targets={} additive_blend={} writer_certified=false",
			t_skinView.frame, t_skinView.epoch, t_skinView.generation, a_record ? "native record Draw" : a_ownsLiveSlots ? "COM Draw" :
																														   "TriShape flush",
			materialMatch, directDepthMatch,
			rasterMatch, accumulationMatch, additiveBlend);
		g_skinDrawStatus.fetch_or(a_ownsLiveSlots || a_record ? 1u : 5u, std::memory_order_release);
		if (!materialMatch)
			return NoteSkinResult(BindingResult::kMaterialMismatch);
		if (!directDepthMatch)
			return NoteSkinResult(BindingResult::kDepthMismatch);
		if (!rasterMatch)
			return NoteSkinResult(BindingResult::kRasterMismatch);
		if (!accumulationMatch)
			return NoteSkinResult(BindingResult::kAccumulationMismatch);
		if (!additiveBlend)
			return NoteSkinResult(BindingResult::kBlendMismatch);
		winrt::com_ptr<ID3D11Buffer> occupiedConstants;
		winrt::com_ptr<ID3D11ShaderResourceView> occupiedMarkers;
		a_context->PSGetConstantBuffers(render::kSkinDirectionalConstantsSlot, 1, occupiedConstants.put());
		a_context->PSGetShaderResources(render::kSkinFinalMarkersSlot, 1, occupiedMarkers.put());
		// The observed native instance CB stays in the engine-owned slot.
		// Only this view's witnessed buffer may be borrowed.
		const bool witnessedPrepassBuffer = occupiedConstants &&
		                                    occupiedConstants.get() == t_skinView.producerB13.get();
		if (occupiedConstants && !witnessedPrepassBuffer) {
			D3D11_BUFFER_DESC occupied{};
			occupiedConstants->GetDesc(&occupied);
			winrt::com_ptr<ID3D11DeviceContext1> extended;
			winrt::com_ptr<ID3D11Buffer> ranged;
			UINT first{}, count{};
			if (SUCCEEDED(a_context->QueryInterface(IID_PPV_ARGS(extended.put()))))
				extended->PSGetConstantBuffers1(render::kSkinDirectionalConstantsSlot, 1, ranged.put(), &first, &count);
			CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "Skin b13 occupied: buffer={} bytes={} first={} count={} range_buffer_matches={}",
				static_cast<void*>(occupiedConstants.get()), occupied.ByteWidth, first, count, ranged.get() == occupiedConstants.get());
			return NoteSkinResult(BindingResult::kB13Occupied);
		}
		if (occupiedMarkers) {
			D3D11_SHADER_RESOURCE_VIEW_DESC occupied{};
			occupiedMarkers->GetDesc(&occupied);
			CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "Skin t69 occupied: srv={} format={} dimension={}",
				static_cast<void*>(occupiedMarkers.get()), static_cast<unsigned>(occupied.Format), static_cast<unsigned>(occupied.ViewDimension));
			return NoteSkinResult(BindingResult::kT69Occupied);
		}
		thread_local winrt::com_ptr<ID3D11Buffer> constants;
		winrt::com_ptr<ID3D11Device> bufferDevice;
		if (constants)
			constants->GetDevice(bufferDevice.put());
		if (bufferDevice.get() != t_skinView.device) {
			constants = nullptr;
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = sizeof(skin_lighting::ReceiverConstants);
			desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			if (FAILED(t_skinView.device->CreateBuffer(&desc, nullptr, constants.put())))
				return NoteSkinResult(BindingResult::kAllocationFailed);
		}
		// The current native observation routes do not close the producer and
		// post-prepass writer interval, including root-level instanced draws and clears.
		t_skinView.finalAssociation = skin_lighting::CertifyFinalAssociation(
			false, materialMatch && directDepthMatch && rasterMatch, false);
		auto values = skin_lighting::AuthorizeReceiver(*request, t_skinView.finalAssociation, {});
		const bool hairRequested = request->hair.enabled && request->hair.mode >= 2;
		const bool skinPreview = request->policy == skin_lighting::SelectionPolicy::kFinalMaterialClassPreview;
		if (skinPreview || hairRequested) {
			using RE::BSGraphics::RenderTargetID;
			const auto* diffuse = ResolveRenderTarget(RenderTargetID::kDiffuseLight);
			const auto* specular = ResolveRenderTarget(RenderTargetID::kDiffuseSpecular);
			const auto* material = ResolveRenderTarget(RenderTargetID::kGBufferAmbient);
			winrt::com_ptr<ID3D11ShaderResourceView> materialView;
			a_context->PSGetShaderResources(2, 1, materialView.put());
			if (!material || materialView.get() != reinterpret_cast<ID3D11ShaderResourceView*>(material->srView))
				return NoteSkinResult(BindingResult::kMaterialMismatch);
			if (!diffuse || !specular ||
				accumulation.views[0].get() != reinterpret_cast<ID3D11RenderTargetView*>(diffuse->rtView) ||
				accumulation.views[1].get() != reinterpret_cast<ID3D11RenderTargetView*>(specular->rtView))
				return NoteSkinResult(BindingResult::kAccumulationMismatch);
			if (a_ownsLiveSlots || a_record || !GetSceneDepthSRV() ||
				consumer.resources[3].get() != face_transport::ShaderResourceIdentity(GetSceneDepthSRV(), textureDesc.Width, textureDesc.Height).get() ||
				!face_transport::CompositeRasterMismatch(consumer.mapping, consumer.mapping, textureDesc.Width, textureDesc.Height).empty())
				return NoteSkinResult(BindingResult::kRasterMismatch);
			const std::array extents{ textureDesc.Width, textureDesc.Height, static_cast<UINT>(consumer.mapping.viewport.Width),
				static_cast<UINT>(consumer.mapping.viewport.Height) };
			if (skinPreview)
				values = skin_lighting::AuthorizeMaterialPreview(*request, true, extents);
			if (hairRequested) {
				values.extents = extents;
				values.hairHeader = { skin_lighting::kHairPreviewAbi, 0, 0, 0 };
				values.hairSettings = { request->hair.threshold, request->hair.softness, request->hair.scalarThreshold,
					request->hair.separateScalar ? request->hair.scalarSoftness : 0.0f };
				const auto& hair = request->hair;
				values.hairColorHeader = { 0x48434C31, hair.chromatic, hair.scalar, hair.specular };
				values.hairLightTint = { hair.lightTint[0], hair.lightTint[1], hair.lightTint[2], 0 };
				values.hairSpecularTint = { hair.specularTint[0], hair.specularTint[1], hair.specularTint[2], hair.specularWidth };
				values.hairColorSettings = { hair.influence, hair.diffuseStrength, hair.specularStrength, hair.legacy ? 1.0f : 0.0f };
				for (std::size_t i = 0; i < request->hair.tint.size(); ++i)
					values.hairHeader[i + 1] = std::bit_cast<std::uint32_t>(request->hair.tint[i]);
			}
		}
		{
			const std::scoped_lock lock(g_previewStatusMutex);
			if (g_skinLightingRequest.load(std::memory_order_acquire) != request)
				return NoteSkinResult(BindingResult::kNotRequested);
			a_scope.emplace(a_context, shader, constants.get(), t_skinView.markers.get(), values);
		}
		NoteSkinResult(a_scope->Result());
		if (!a_record && !a_ownsLiveSlots) {
			const std::scoped_lock lock(g_previewStatusMutex);
			if (g_previewStatus.requestRevision == request->revision) {
				t_nativeSkin.requestRevision = request->revision;
				t_nativeSkin.epoch = t_skinView.epoch;
				g_previewStatus.epoch = t_skinView.epoch;
				g_previewStatus.generation = t_skinView.generation;
				g_previewStatus.retired = false;
				g_previewStatus.scopeBound = a_scope->Bound();
				g_previewStatus.authorizedMode = a_scope->PreviewMode();
				g_previewStatus.hairAuthorized = a_scope->HairPreviewAuthorized();
				g_previewStatus.lastResult = a_scope->Result();
			}
		}
	}

	void FinishSkinLightingDraw(bool a_bound) noexcept
	{
		if (a_bound)
			g_skinDrawStatus.fetch_or(2u, std::memory_order_release);
	}

	void BeginNativeSkinReceiverRoute(bool a_triShape) noexcept
	{
		if (!g_skinLightingLifecycle)
			return;
		auto& route = t_nativeSkin;
		RestoreNativeSkinScope(route);
		if (++route.depth == 1) {
			route.eligible = a_triShape && t_skinView.phase == SkinPhase::kLighting;
			route.flushed = false;
			route.observed = false;
		} else {
			NoteSkinResult(BindingResult::kNestedRoute);
			route.eligible = false;
		}
	}

	void BeginNativeSkinReceiverFlush(bool a_graphics) noexcept
	{
		auto& route = t_nativeSkin;
		if (!route.eligible)
			return;
		if (!a_graphics || std::exchange(route.flushed, true)) {
			NoteSkinResult(BindingResult::kRepeatedFlush);
			RestoreNativeSkinScope(route);
			route.eligible = false;
		}
	}

	void StageNativeSkinReceiverFlush(ID3D11DeviceContext* a_context) noexcept
	{
		auto& route = t_nativeSkin;
		if (!route.eligible || !route.flushed || route.depth != 1 || !a_context)
			return;
		// TriShape return is not an actual Draw witness. Capture the scoped
		// state to distinguish an authorized preview from disabled strict binding.
		StageSkinLightingDraw(a_context, route.bindings, nullptr);
		route.observed = route.bindings.has_value();
		if (route.bindings && route.bindings->Bound())
			route.annotation.emplace(route.bindings->HairPreviewAuthorized() ? (route.bindings->PreviewMode() ? "F4SRF Skin + Hair Material Preview" : "F4SRF Hair Material Class 1 Preview") : route.bindings->PreviewMode() ? "F4SRF Material Class 5 Preview (Valid=1)" :
																																																								"F4SRF Skin receiver b13/t69 (Valid=0)",
				false);
	}

	void EndNativeSkinReceiverRoute(bool a_normalReturn) noexcept
	{
		auto& route = t_nativeSkin;
		if (!route.depth)
			return;
		if (--route.depth == 0) {
			if (route.eligible && route.observed && a_normalReturn) {
				g_skinDrawStatus.fetch_or(8u, std::memory_order_release);
				g_skinReturned.fetch_add(1, std::memory_order_relaxed);
				FinishSkinLightingDraw(route.bindings && route.bindings->Bound());
				const std::scoped_lock lock(g_previewStatusMutex);
				if (route.requestRevision && route.requestRevision == g_previewStatus.requestRevision &&
					route.epoch == t_skinView.epoch && !g_previewStatus.retired) {
					g_previewStatus.nativeRouteReturned = true;
					g_previewStatus.hairScopeReturned |= route.bindings && route.bindings->HairPreviewAuthorized();
					g_previewStatus.hairAuthorized = false;
					g_previewStatus.effectiveMode = g_previewStatus.authorizedMode;
				}
			}
			RestoreNativeSkinScope(route);
			route.eligible = false;
		}
	}

	bool NativeSkinReceiverScopePresent() noexcept
	{
		return t_nativeSkin.bindings.has_value();
	}

	SkinLightingDrawStatus GetSkinLightingDrawStatus() noexcept
	{
		const auto state = g_skinDrawStatus.load(std::memory_order_acquire);
		const std::scoped_lock lock(g_previewStatusMutex);
		auto result = g_previewStatus;
		result.shaderObserved = (state & 1) != 0;
		result.nativeFlushObserved = (state & 4) != 0;
		return result;
	}

	SkinLightingVeto GetSkinLightingVeto() noexcept
	{
		return g_skinLightingUiVeto.load(std::memory_order_acquire);
	}

	void ObserveSemanticEyeDirectionalConsumer(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expected, bool a_record) noexcept
	{
		if (!g_semanticEyeLightingLifecycle || t_eyeLifetime.phase != semantic_eye::PublicationPhase::kLighting ||
			!a_context || a_context != GetImmediateContext() || !a_expected || t_eyeView.directionalSamples >= 4)
			return;
		++t_eyeView.directionalSamples;
		const auto entry = std::ranges::find_if(g_entries, [](const Entry& e) {
			return e.target.semanticEyePreview && e.ready && e.texture && e.owner->IsEnabled() &&
			       e.texture->srv.get() == t_eyeView.markers.get();
		});
		if (entry == g_entries.end()) {
			RetireSemanticEyePublication();
			return;
		}
		const semantic_eye::PublicationKey key{ t_eyeLifetime.epoch, entry->resourceGeneration, GetFrameCount(),
			reinterpret_cast<std::uintptr_t>(a_context), reinterpret_cast<std::uintptr_t>(GetDevice()) };
		if (!t_eyeLifetime.MatchesLighting(key) || entry->frameSerial != key.frame || entry->device != GetDevice()) {
			RetireSemanticEyePublication();
			return;
		}
		winrt::com_ptr<ID3D11PixelShader> actual;
		winrt::com_ptr<ID3D11ClassInstance> instance;
		UINT classes = 1;
		a_context->PSGetShader(actual.put(), instance.put(), &classes);
		const auto& desc = entry->texture->desc;
		winrt::com_ptr<ID3D11ShaderResourceView> material, depth;
		a_context->PSGetShaderResources(2, 1, material.put());
		a_context->PSGetShaderResources(3, 1, depth.put());
		const auto materialIdentity = face_transport::ShaderResourceIdentity(material.get(), desc.Width, desc.Height);
		const auto depthIdentity = face_transport::ShaderResourceIdentity(depth.get(), desc.Width, desc.Height);
		const bool materialMatch = materialIdentity && materialIdentity.get() == t_eyeView.material.get();
		const bool depthMatch = depthIdentity && depthIdentity.get() == t_eyeView.depth.get();
		const bool rasterMatch = t_eyeView.raster.Matches(face_transport::ReadRasterMapping(a_context));
		CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "MSS Eye RT7 directional candidate: frame={} epoch={} generation={} record_callback={} ps_match={} material_mrt3_match={} depth_match={} raster_match={} writer_veto={:#x} lighting_authorized=false",
			key.frame, key.epoch, key.generation, a_record, !classes && !instance && actual.get() == a_expected,
			materialMatch, depthMatch, rasterMatch, entry->semanticEyeWriterVeto.mask);
	}

	bool SemanticEyeCaptureOutputReady(ID3D11DeviceContext* a_context) noexcept
	{
		if (!g_semanticEyeWriterProbe.load(std::memory_order_acquire) ||
			g_exactWriterOwner.load(std::memory_order_acquire) != GetCurrentThreadId() ||
			!a_context || a_context != GetImmediateContext())
			return false;
		for (const auto& entry : g_entries) {
			if (!entry.target.semanticEyePreview || !entry.ready || !entry.writing || !entry.texture ||
				entry.target.rtvSlot != 7 || entry.texture->desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM ||
				entry.device != GetDevice() || entry.frameSerial != GetFrameCount() ||
				entry.beginResourceGeneration != entry.resourceGeneration ||
				entry.prepassContextIdentity != reinterpret_cast<std::uintptr_t>(a_context))
				continue;
			std::array<ID3D11RenderTargetView*, kMaxRenderTargets> targets{};
			a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
			winrt::com_ptr<ID3D11BlendState> blend;
			UINT sampleMask{};
			a_context->OMGetBlendState(blend.put(), nullptr, &sampleMask);
			D3D11_BLEND_DESC desc{};
			if (blend)
				blend->GetDesc(&desc);
			const auto& slot = desc.RenderTarget[desc.IndependentBlendEnable ? 7 : 0];
			const bool ready = targets[7] == entry.texture->rtv.get() && (sampleMask & 1) &&
			                   (!blend || (!desc.AlphaToCoverageEnable && !slot.BlendEnable && (slot.RenderTargetWriteMask & D3D11_COLOR_WRITE_ENABLE_BLUE)));
			for (auto* target : targets)
				if (target)
					target->Release();
			return ready;
		}
		return false;
	}

	void ObserveSemanticEyeWriter(ID3D11DeviceContext* a_context, SemanticEyeWriterRoute a_route) noexcept
	{
		if (!g_semanticEyeWriterProbe.load(std::memory_order_acquire) ||
			g_exactWriterOwner.load(std::memory_order_acquire) != GetCurrentThreadId())
			return;
		const auto route = static_cast<std::size_t>(a_route);
		if (route >= static_cast<std::size_t>(SemanticEyeWriterRoute::kCount))
			return;
		for (auto& entry : g_entries) {
			if (!entry.target.semanticEyePreview || !entry.ready || !entry.writing || !entry.texture ||
				entry.texture->desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
				continue;
			auto& stats = entry.semanticEyeWriters[route];
			if (stats.observed != UINT32_MAX)
				++stats.observed;
			// Reserve independent samples for late MSS eye draws. Scope is only a
			// sampling hint, never a substitute for actual PS/OM/signature checks.
			const bool eyeHint = HasSemanticEyeWriterScope(a_context);
			auto& used = eyeHint ? stats.eyeBudgetUsed : stats.ordinaryBudgetUsed;
			const unsigned limit = eyeHint ? 8 : 16;
			if (used >= limit) {
				entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kSampleBudget);
				return;
			}
			++used;
			++stats.sampled;
			if (!a_context || a_context != GetImmediateContext() ||
				reinterpret_cast<std::uintptr_t>(a_context) != entry.prepassContextIdentity) {
				++stats.rejected;
				entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kContext);
				return;
			}
			std::array<ID3D11RenderTargetView*, kMaxRenderTargets> targets{};
			a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
			winrt::com_ptr<ID3D11BlendState> blend;
			UINT sampleMask{};
			a_context->OMGetBlendState(blend.put(), nullptr, &sampleMask);
			D3D11_BLEND_DESC blendDesc{};
			if (blend)
				blend->GetDesc(&blendDesc);
			const auto& slot = blendDesc.RenderTarget[blendDesc.IndependentBlendEnable ? entry.target.rtvSlot : 0];
			winrt::com_ptr<ID3D11PixelShader> actual;
			winrt::com_ptr<ID3D11ClassInstance> instance;
			UINT classes = 1;
			a_context->PSGetShader(actual.put(), instance.put(), &classes);
			const auto outputReject = semantic_eye::OutputRejectMask(static_cast<bool>(actual), !classes && !instance,
				targets[entry.target.rtvSlot] == entry.texture->rtv.get(), (sampleMask & 1) != 0,
				!blend || !blendDesc.AlphaToCoverageEnable, !blend || !slot.BlendEnable,
				!blend || (slot.RenderTargetWriteMask & D3D11_COLOR_WRITE_ENABLE_BLUE));
			for (auto* target : targets)
				if (target)
					target->Release();
			if (outputReject) {
				++stats.rejected;
				stats.outputRejectMask |= outputReject;
				if (eyeHint)
					++stats.eyeOutputRejected;
				entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kOutputState);
				return;
			}
			++stats.candidate;
			const auto signature = semantic_eye::ReadPixelSignature(actual.get());
			if (signature != semantic_eye::PixelSignature::kTarget7RGBA) {
				if (signature == semantic_eye::PixelSignature::kUnknown)
					++stats.signatureUnknown;
				else
					++stats.signatureRejected;
				entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kSignature);
				++stats.unknown;
				return;
			}
			++stats.signaturePassed;
			switch (ClassifySemanticEyeWriter(a_context, actual.get())) {
			case SemanticEyeWriterRole::kOrdinaryZeroCandidate:
				++stats.ordinaryZero;
				break;
			case SemanticEyeWriterRole::kEyeOneCandidate:
				++stats.eyeOne;
				break;
			default:
				++stats.unknown;
				entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kRole);
				break;
			}
			return;
		}
	}

	void ObserveParallaxFaceTransportTerrainEvent(face_transport::TerrainEvent a_event) noexcept
	{
		for (auto& entry : g_entries) {
			if (entry.target.semanticEyePreview && g_semanticEyeWriterProbe.load(std::memory_order_acquire) &&
				g_exactWriterOwner.load(std::memory_order_acquire) == GetCurrentThreadId()) {
				using Event = face_transport::TerrainEvent;
				if (a_event == Event::kDecalBoundary) {
					entry.semanticEyeDecalBoundary = true;
					entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kDecal);
				}
				if (a_event == Event::kHeld || a_event == Event::kReplay || a_event == Event::kExecuted || a_event == Event::kExecutionRejected)
					entry.semanticEyeWriterVeto.Reject(semantic_eye::WriterVeto::kTerrainReplay);
			}
			if (entry.target.coveragePreview && !entry.target.semanticEyePreview && entry.writing && a_event == face_transport::TerrainEvent::kDecalBoundary) {
				entry.skinDecalBoundary = true;
				entry.skinLightingVeto = SkinLightingVeto::kDecalBoundaryUnverified;
				g_skinLightingUiVeto.store(entry.skinLightingVeto, std::memory_order_release);
			}
			if (entry.sharedParallax && entry.requestRGBA8)
				entry.passLifetime.ObserveTerrainEvent(a_event);
		}
	}

	void NotifyParallaxFaceTransportUnsupportedWriter(face_transport::WriterVetoReason a_reason) noexcept
	{
		for (auto& entry : g_entries)
			if (entry.sharedParallax)
				entry.passLifetime.ObserveUnsupportedWriter(a_reason);
	}

	static Entry* FindCurrentFacePublication(ID3D11DeviceContext* a_context, bool a_requirePayloadBinding = true) noexcept
	{
		if (!a_context || a_context != GetImmediateContext())
			return nullptr;
		const auto found = std::ranges::find_if(g_entries, [](const Entry& a_entry) { return a_entry.sharedParallax; });
		if (found == g_entries.end() || !found->published || !found->publicationState.GenerationMatches() ||
			found->frameSerial != (GetGraphicsState() ? GetGraphicsState()->frameCount : 0) ||
			found->target.format != DXGI_FORMAT_R8G8B8A8_UNORM || found->rgbaFallback ||
			!found->producerSharedData || found->producerViewAmbiguous || !found->texture ||
			found->resourceGeneration != found->beginResourceGeneration)
			return nullptr;

		const bool passMatches = found->passLifetime.Matches(found->frameSerial, found->producerWitness.epoch, found->resourceGeneration, found->publicationId);
		if (!g_lightingLifecycleHooked || !passMatches || !found->producerWitnessSeen || found->producerWitnessAmbiguous)
			return nullptr;

		ID3D11ShaderResourceView* target = nullptr;
		a_context->PSGetShaderResources(*found->target.publishSlot, 1, &target);
		const bool targetMatches = target && target == found->texture->srv.get();
		if (target)
			target->Release();
		if (a_requirePayloadBinding && !targetMatches)
			return nullptr;

		D3D11_TEXTURE2D_DESC descriptor{};
		found->texture->resource->GetDesc(&descriptor);
		if (descriptor.Width != found->texture->desc.Width || descriptor.Height != found->texture->desc.Height ||
			descriptor.Format != DXGI_FORMAT_R8G8B8A8_UNORM || descriptor.SampleDesc.Count != 1)
			return nullptr;
		return &*found;
	}

	bool ValidateParallaxFaceTransportConsumerView(
		ID3D11DeviceContext* a_context,
		std::uint64_t* a_resourceGeneration,
		std::uint64_t* a_publicationId, bool a_preview) noexcept
	{
		if (a_resourceGeneration)
			*a_resourceGeneration = 0;
		if (a_publicationId)
			*a_publicationId = 0;
		const auto* found = FindCurrentFacePublication(a_context);
		if (!found || !found->producerLightSnapshotValid || found->producerLightSnapshotAmbiguous)
			return false;

		ID3D11Buffer* consumerSharedData = nullptr;
		a_context->PSGetConstantBuffers(render::kSharedDataSlot, 1, &consumerSharedData);
		const bool viewMatches = consumerSharedData && consumerSharedData == found->producerSharedData.get();
		if (consumerSharedData)
			consumerSharedData->Release();
		render::DirectionalLightSnapshot consumerLight{};
		const bool lightMatches = render::GetDirectionalLightSnapshot(found->producerSharedData.get(), consumerLight) &&
		                          consumerLight.frameSerial == found->producerLight.frameSerial &&
		                          consumerLight.frameSerial == found->frameSerial &&
		                          consumerLight.directionWS == found->producerLight.directionWS;

		const auto& desc = found->texture->desc;
		const auto consumerWitness = face_transport::ReadConsumerWitness(a_context, desc.Width, desc.Height, found->passLifetime.epoch);
		const auto hasDefine = [](const char* a_name) {
			return ActiveShaderInjectionVariantHasDefine(ShaderInjectionTarget::kBsdfLight, a_name);
		};
		const auto family = face_transport::ClassifyFaceReceiver(hasDefine("DIRECTIONAL"), hasDefine("SHADOW_ONLY"),
			hasDefine("BSDFLIGHT_PS_SHADOW_ONLY"), hasDefine("BSDFLIGHT_PS_AMBIENT"), hasDefine("AMBIENT"), hasDefine("BLENDSPLIT"));
		const auto mapping = face_transport::SelectDirectionalResourceMapping(
			REX::FModule::IsRuntimeOG(), family == face_transport::FaceReceiverFamily::kDirectionalMain, hasDefine("SHADOW_ONLY"));
		const bool resourceAndRasterMatch = found->producerWitness.MatchesDirectional(consumerWitness, mapping);
		// The b12 COM identity is observational, not evidence that the mutable
		// constant-buffer contents match. Do not promote this witness to a View proof.
		if (g_witnessLogSamples < 4) {
			++g_witnessLogSamples;
			const auto& producer = found->producerWitness;
			const auto resourceMatches = [&](std::size_t a_index) {
				return producer.resources[a_index] && consumerWitness.resources[a_index] && producer.resources[a_index].get() == consumerWitness.resources[a_index].get();
			};
			L->info("Face witness attribution: epoch={} producer_valid={} consumer_valid={} b12_match={} raster_match={} mrt0_t0={} mrt1_t1={} mrt2_t2={} mrt3_t2={} depth_t3={} rt6_t66={} directional_mrt3_candidate={} mapping_contract={} writer_veto_mask={:#x}",
				found->passLifetime.epoch, producer.Valid(), consumerWitness.Valid(), producer.perFrame.get() == consumerWitness.perFrame.get(),
				producer.mapping.Matches(consumerWitness.mapping), resourceMatches(0), resourceMatches(1), resourceMatches(2),
				producer.producerMRT3 && producer.producerMRT3.get() == consumerWitness.resources[2].get(), resourceMatches(3), resourceMatches(4),
				producer.MatchesDirectionalMRT3Candidate(consumerWitness), static_cast<unsigned>(mapping), found->passLifetime.writerVetoReasons);
			using face_transport::TerrainEvent;
			const auto& pass = found->passLifetime;
			L->info("Face terrain attribution: epoch={} replay={} depth_ready={} depth_fallback={} opaque_cb={} color_cb={} data_cb={} no_target={} queue_wrong_route={} queue_no_scope={} queue_occupied={} queued={} executed={} execution_rejected={} native_color_marker_candidate={}",
				pass.epoch, pass.TerrainCount(TerrainEvent::kReplay), pass.TerrainCount(TerrainEvent::kDepthCopyReady), pass.TerrainCount(TerrainEvent::kDepthCopyFallback),
				pass.TerrainCount(TerrainEvent::kOpaqueCallback), pass.TerrainCount(TerrainEvent::kColorCallback), pass.TerrainCount(TerrainEvent::kDataCallback),
				pass.TerrainCount(TerrainEvent::kNoTarget), pass.TerrainCount(TerrainEvent::kQueueWrongRoute), pass.TerrainCount(TerrainEvent::kQueueNoScope),
				pass.TerrainCount(TerrainEvent::kQueueOccupied), pass.TerrainCount(TerrainEvent::kQueued), pass.TerrainCount(TerrainEvent::kExecuted), pass.TerrainCount(TerrainEvent::kExecutionRejected), pass.TerrainCount(TerrainEvent::kNativeColorMarkerCandidate));
			L->info("Face transport witness: epoch={} frame={} publication={} resource_raster_match={} shared_data_match={} light_match={} unsupported_writer={} vertex_matrix_snapshot={} pixel_matrix_snapshot={} matrix_values_verified=false",
				found->passLifetime.epoch, found->frameSerial, found->publicationId, resourceAndRasterMatch,
				viewMatches, lightMatches, found->passLifetime.unsupportedWriter,
				found->producerVertexMatrices.Get(found->passLifetime.epoch) != nullptr, found->producerPixelMatrices.Get(found->passLifetime.epoch) != nullptr);
		}
		const bool verifiedView = found->viewIdentityVerified && resourceAndRasterMatch && viewMatches;
		const bool verifiedWriters = found->writerCoverageVerified && !found->passLifetime.unsupportedWriter;
		const bool production = face_transport::CanConsume(found->published, found->publicationState.GenerationMatches(), verifiedView, lightMatches, verifiedWriters, true);
		const auto epoch = found->passLifetime.epoch;
		const bool snapshotsReady = found->producerVertexMatrices.Get(epoch) && found->producerPixelMatrices.Get(epoch);
		const bool preview = face_transport::CanPreviewDirectionalLighting(a_preview, resourceAndRasterMatch,
			viewMatches, lightMatches, snapshotsReady, found->passLifetime.writerVetoReasons,
			found->passLifetime.TerrainCount(face_transport::TerrainEvent::kReplay) != 0);
		if (!production && !preview)
			return false;

		if (a_resourceGeneration)
			*a_resourceGeneration = found->resourceGeneration;
		if (a_publicationId)
			*a_publicationId = found->publicationId;
		return true;
	}

	namespace
	{
		struct PendingFaceSdfMain
		{
			face_transport::AccumulationPublication key;
			face_transport::AccumulationTargets targets;
			ID3D11DeviceContext* context = nullptr;
		};

		thread_local unsigned t_receiverRouteDepth = 0;
		thread_local bool t_receiverEligible = false;
		thread_local bool t_receiverFlushed = false;
		thread_local bool t_receiverRequested = false;
		thread_local bool t_shadowRequested = false;
		thread_local std::optional<face_transport::ScopedIndependentShadowBindings> t_shadowScope;
		std::atomic<std::uint64_t> g_shadowBindingSuccess{ 0 };
		thread_local PendingFaceSdfMain t_pendingFaceSdfMain;

		face_transport::AccumulationPublication ReceiverPublicationKey(const Entry& a_entry) noexcept
		{
			return { a_entry.frameSerial, a_entry.passLifetime.epoch, a_entry.resourceGeneration, a_entry.publicationId };
		}
	}

	void BeginFaceSdfReceiverRoute(bool a_triShape) noexcept
	{
		t_shadowScope.reset();
		++t_receiverRouteDepth;
		if (t_receiverRouteDepth == 1) {
			t_receiverEligible = a_triShape && REX::FModule::IsRuntimeOG();
			t_receiverFlushed = false;
			t_receiverRequested = false;
			t_shadowRequested = false;
		} else {
			t_receiverEligible = false;
			t_pendingFaceSdfMain = {};
		}
	}

	void FaceSdfReceiverFlush(bool a_graphics) noexcept
	{
		t_shadowScope.reset();
		t_shadowRequested = false;
		if (!t_receiverEligible)
			return;
		if (std::exchange(t_receiverFlushed, true) || !a_graphics) {
			t_receiverEligible = false;
			t_pendingFaceSdfMain = {};
		}
	}

	void RequestFaceSdfMainWitness() noexcept
	{
		if (t_receiverEligible && t_receiverFlushed && t_receiverRouteDepth == 1)
			t_receiverRequested = true;
	}

	void StageFaceSdfMainWitness(ID3D11DeviceContext* a_context) noexcept
	{
		if (!std::exchange(t_receiverRequested, false) || !t_receiverEligible || !t_receiverFlushed || t_receiverRouteDepth != 1)
			return;
		auto* publication = FindCurrentFacePublication(a_context);
		if (!publication)
			return;
		if (!IsActualFaceSdfReceiverShader(a_context, false))
			return;
		winrt::com_ptr<ID3D11BlendState> blend;
		UINT mask = 0;
		a_context->OMGetBlendState(blend.put(), nullptr, &mask);
		auto extended = blend.try_as<ID3D11BlendState1>();
		if (!extended || !(mask & 1u))
			return;
		D3D11_BLEND_DESC1 desc{};
		extended->GetDesc1(&desc);
		const auto& rt = desc.RenderTarget[0];
		if (desc.AlphaToCoverageEnable || desc.IndependentBlendEnable || !rt.BlendEnable || rt.LogicOpEnable ||
			rt.SrcBlend != D3D11_BLEND_ONE || rt.DestBlend != D3D11_BLEND_ONE || rt.BlendOp != D3D11_BLEND_OP_ADD ||
			rt.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL)
			return;
		const auto& extent = publication->texture->desc;
		t_pendingFaceSdfMain = { ReceiverPublicationKey(*publication),
			face_transport::ReadAccumulationTargets(a_context, extent.Width, extent.Height), a_context };
	}

	void RequestFaceSdfShadowReceiver() noexcept
	{
		if (t_receiverEligible && t_receiverFlushed && t_receiverRouteDepth == 1)
			t_shadowRequested = true;
	}

	std::uint64_t FaceSdfShadowBindingsSucceeded() noexcept
	{
		return g_shadowBindingSuccess.load(std::memory_order_relaxed);
	}

	void StageFaceSdfShadowReceiver(ID3D11DeviceContext* a_context) noexcept
	{
		if (!std::exchange(t_shadowRequested, false) || !t_receiverEligible || !t_receiverFlushed ||
			t_receiverRouteDepth != 1 || !a_context || a_context != GetImmediateContext() ||
			!IsActualFaceSdfReceiverShader(a_context, true))
			return;

		thread_local unsigned samples = 0;
		const auto report = [&](const char* a_status) {
			if (samples < 12) {
				++samples;
				L->info("FaceSDF independent shadow receiver: status={} experimental_receiver=true production_coverage_verified=false", a_status);
			}
		};
		auto* publication = FindCurrentFacePublication(a_context, false);
		if (!publication)
			return report("publication_reject");
		const auto epoch = publication->passLifetime.epoch;
		const auto& extent = publication->texture->desc;
		const auto targets = face_transport::ReadAccumulationTargets(a_context, extent.Width, extent.Height);
		if (!publication->receiverWitness.Matches(ReceiverPublicationKey(*publication), targets))
			return report("accumulation_identity_reject");

		const auto shadow = face_transport::ReadConsumerWitness(a_context, extent.Width, extent.Height, epoch);
		const auto& producer = publication->producerWitness;
		if (!shadow.mapping.Matches(producer.mapping) ||
			shadow.resources[1].get() != producer.resources[1].get() ||
			shadow.resources[2].get() != producer.producerMRT3.get() ||
			shadow.resources[3].get() != producer.resources[3].get() ||
			!shadow.resources[1] || !shadow.resources[2] || !shadow.resources[3])
			return report("gbuffer_or_raster_reject");

		winrt::com_ptr<ID3D11BlendState> blend;
		UINT mask = 0;
		a_context->OMGetBlendState(blend.put(), nullptr, &mask);
		auto extended = blend.try_as<ID3D11BlendState1>();
		D3D11_BLEND_DESC1 desc{};
		if (!extended || !(mask & 1u))
			return report("blend_reject");
		extended->GetDesc1(&desc);
		if (!face_transport::IsIndependentCascadeBlend(desc))
			return report("blend_reject");
		auto* matrix = GetParallaxFaceTransportMatrixWitness(a_context, false, true);
		if (!matrix || !face_transport::CanPreviewDirectionalLighting(true, true, true, true, true,
						   publication->passLifetime.writerVetoReasons, publication->passLifetime.TerrainCount(face_transport::TerrainEvent::kReplay) != 0))
			return report("matrix_or_preview_veto");

		winrt::com_ptr<ID3D11Device> device;
		a_context->GetDevice(device.put());
		if (publication->shadowReceiverConstants) {
			winrt::com_ptr<ID3D11Device> bufferDevice;
			publication->shadowReceiverConstants->GetDevice(bufferDevice.put());
			if (bufferDevice.get() != device.get())
				publication->shadowReceiverConstants = nullptr;
		}
		if (!publication->shadowReceiverConstants) {
			D3D11_BUFFER_DESC buffer{};
			buffer.ByteWidth = sizeof(face_transport::IndependentShadowConstants);
			buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			if (!device || FAILED(device->CreateBuffer(&buffer, nullptr, publication->shadowReceiverConstants.put())))
				return report("buffer_creation_failed");
		}

		t_shadowScope.emplace(a_context, publication->shadowReceiverConstants.get(), publication->texture->srv.get(), matrix, true);
		if (t_shadowScope->GetStatus() != face_transport::ScopedIndependentShadowBindings::Status::kBound) {
			t_shadowScope.reset();
			return report("binding_failed");
		}
		g_shadowBindingSuccess.fetch_add(1, std::memory_order_relaxed);
		report("binding_success accumulation_identity_match=true accumulation_content_continuity_verified=false");
	}

	void EndFaceSdfReceiverRoute(bool a_normalReturn) noexcept
	{
		t_shadowScope.reset();
		if (--t_receiverRouteDepth != 0)
			return;
		auto pending = std::exchange(t_pendingFaceSdfMain, {});
		t_receiverEligible = false;
		if (!a_normalReturn || !pending.context)
			return;
		auto* publication = FindCurrentFacePublication(pending.context);
		if (!publication || ReceiverPublicationKey(*publication) != pending.key)
			return;
		const auto& extent = publication->texture->desc;
		const auto after = face_transport::ReadAccumulationTargets(pending.context, extent.Width, extent.Height);
		if (pending.targets.Matches(after)) {
			publication->receiverWitness.Observe(pending.key, std::move(pending.targets));
			thread_local unsigned samples = 0;
			if (samples < 4 && publication->receiverWitness.Matches(pending.key, after)) {
				++samples;
				L->info("FaceSDF independent cascade main_witness_committed=true publication={} epoch={} production_coverage_verified=false",
					pending.key.publication, pending.key.epoch);
			}
		} else {
			publication->receiverWitness.Reset();
		}
	}

	namespace
	{
		struct alignas(16) CompositeAmbientConstants
		{
			std::array<float, 4> values;
			std::uint32_t valid, abi, width, height;
			std::array<std::uint32_t, 4> activeExtent;
		};
		static_assert(sizeof(CompositeAmbientConstants) == 48);

		void FreezeCompositeFace(Entry& a_entry) noexcept
		{
			g_compositeFace.key = {};
			if (!g_compositeHooks || g_compositeAmbient == std::array<float, 4>{ 1, 1, 1, 1 })
				return;
			auto* context = GetImmediateContext();
			if (FindCurrentFacePublication(context, false) != &a_entry)
				return;
			const auto key = ReceiverPublicationKey(a_entry);
			const auto* targets = a_entry.receiverWitness.Get(key);
			auto* sourceMatrix = a_entry.producerVertexMatrices.Get(key.epoch);
			if (!targets || !sourceMatrix || !face_transport::CanPreviewDirectionalLighting(true, true, true, true, true, a_entry.passLifetime.writerVetoReasons, a_entry.passLifetime.TerrainCount(face_transport::TerrainEvent::kReplay) != 0))
				return;
			auto& snap = g_compositeFace;
			const auto extent = a_entry.texture->desc;
			snap.base = a_entry.producerWitness.resources[0];
			snap.material = a_entry.producerWitness.producerMRT3;
			snap.sourceDepth = a_entry.producerWitness.resources[3];
			snap.diffuse = face_transport::RenderTargetIdentity(targets->views[0].get(), extent.Width, extent.Height);
			snap.secondary = face_transport::RenderTargetIdentity(targets->views[1].get(), extent.Width, extent.Height);
			snap.raster = targets->raster;
			const auto active = render::GetRenderResolution().render;
			if (snap.raster.viewport.Width != static_cast<float>(active.width) ||
				snap.raster.viewport.Height != static_cast<float>(active.height) ||
				!face_transport::CompositeRasterMismatch(snap.raster, snap.raster, extent.Width, extent.Height).empty()) {
				RecordAmbientStage(AmbientStage::kSnapshotExtentRejected, key.publication);
				return;
			}
			winrt::com_ptr<ID3D11Device> device;
			context->GetDevice(device.put());
			if (!device || !snap.base || !snap.material || !snap.sourceDepth || !snap.diffuse || !snap.secondary)
				return;
			const auto reuse = [&](auto* a_srv) {
				if (!a_srv)
					return false;
				winrt::com_ptr<ID3D11Device> owner;
				a_srv->GetDevice(owner.put());
				return owner.get() == device.get();
			};
			if (snap.width != extent.Width || snap.height != extent.Height || !reuse(snap.payload.get())) {
				snap.payload = nullptr;
				D3D11_TEXTURE2D_DESC desc = extent;
				desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				desc.MiscFlags = 0;
				winrt::com_ptr<ID3D11Texture2D> texture;
				if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.put())) ||
					FAILED(device->CreateShaderResourceView(texture.get(), nullptr, snap.payload.put())))
					return;
			}
			D3D11_BUFFER_DESC matrixDesc{};
			sourceMatrix->GetDesc(&matrixDesc);
			winrt::com_ptr<ID3D11Resource> matrixResource;
			if (reuse(snap.matrix.get()))
				snap.matrix->GetResource(matrixResource.put());
			auto matrixBuffer = matrixResource.try_as<ID3D11Buffer>();
			D3D11_BUFFER_DESC existing{};
			if (matrixBuffer)
				matrixBuffer->GetDesc(&existing);
			if (!matrixBuffer || existing.ByteWidth != matrixDesc.ByteWidth) {
				snap.matrix = nullptr;
				matrixBuffer = nullptr;
				D3D11_SHADER_RESOURCE_VIEW_DESC view{};
				view.Format = DXGI_FORMAT_R32_TYPELESS;
				view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
				view.BufferEx.NumElements = matrixDesc.ByteWidth / 4;
				view.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
				if (FAILED(device->CreateBuffer(&matrixDesc, nullptr, matrixBuffer.put())) ||
					FAILED(device->CreateShaderResourceView(matrixBuffer.get(), &view, snap.matrix.put())))
					return;
			}
			if (!reuse(snap.constants.get())) {
				snap.constants = nullptr;
				D3D11_BUFFER_DESC desc{};
				desc.ByteWidth = sizeof(CompositeAmbientConstants);
				desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
				if (FAILED(device->CreateBuffer(&desc, nullptr, snap.constants.put())))
					return;
			}
			winrt::com_ptr<ID3D11Resource> payload;
			snap.payload->GetResource(payload.put());
			context->CopyResource(payload.get(), a_entry.texture->resource.get());
			context->CopyResource(matrixBuffer.get(), sourceMatrix);
			const CompositeAmbientConstants constants{ g_compositeAmbient, 1, 0x46414332u, extent.Width, extent.Height, { active.width, active.height, 0, 0 } };
			context->UpdateSubresource(snap.constants.get(), 0, nullptr, &constants, 0, 0);
			snap.width = extent.Width;
			snap.height = extent.Height;
			snap.key = key;
			RecordAmbientStage(AmbientStage::kSnapshotCreated, key.publication);
		}
	}

	void SetFaceSdfCompositeAmbient(std::array<float, 4> a_values) noexcept
	{
		g_compositeAmbient = a_values;
		if (a_values != std::array<float, 4>{ 1, 1, 1, 1 })
			RecordAmbientStage(AmbientStage::kRequested, 0);
	}

	namespace
	{
		void PublishCharacterAmbientSettings(SkinAmbientSettings state)
		{
			state.authorized = state.retired = false;
			state.viewEpoch = 0;
			const bool enabled = state.enabled || state.hairEnabled || (state.lutEnabled && state.lutStrength > 0);
			state.revision = ++g_nextSkinAmbientRevision;
			state.status = enabled ? "awaiting_view" : "disabled";
			g_skinAmbientRequest.store(enabled ? std::make_shared<const SkinAmbientSettings>(state) : nullptr,
				std::memory_order_release);
			g_skinAmbientStatus = state;
		}

		winrt::com_ptr<ID3D11ShaderResourceView> CreateHairAmbientLut(ID3D11Device* a_device)
		{
			// Original R5 cool transform, generated in RGBA8 sRGB at the authored 32^3 nodes.
			std::array<std::uint32_t, 1024 * 32> texels{};
			const auto decode = [](float x) { return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); };
			const auto encode = [](float x) {
				x = std::clamp(x, 0.0f, 1.0f);
				return static_cast<std::uint32_t>(std::lround(255.0f * (x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f)));
			};
			for (unsigned b = 0; b < 32; ++b)
				for (unsigned g = 0; g < 32; ++g)
					for (unsigned r = 0; r < 32; ++r) {
						const float red = decode(r / 31.0f), green = decode(g / 31.0f), blue = decode(b / 31.0f);
						const float weight = std::pow(1.0f - std::max({ red, green, blue }), 1.4f);
						texels[g * 1024 + b * 32 + r] = 0xff000000u |
						                                encode(red * (1.0f - 0.24f * weight)) |
						                                (encode(green * (1.0f - 0.13f * weight)) << 8) |
						                                (encode(blue * (1.0f + 0.05f * weight)) << 16);
					}
			const D3D11_TEXTURE2D_DESC descriptor{ 1024, 32, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
				{ 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
			const D3D11_SUBRESOURCE_DATA initial{ texels.data(), 1024 * sizeof(std::uint32_t), 0 };
			winrt::com_ptr<ID3D11Texture2D> texture;
			winrt::com_ptr<ID3D11ShaderResourceView> view;
			if (SUCCEEDED(a_device->CreateTexture2D(&descriptor, &initial, texture.put())))
				a_device->CreateShaderResourceView(texture.get(), nullptr, view.put());
			return view;
		}
	}

	void ResetAllHairNprSettings()
	{
		SetHairPreviewSettings({});
		render::SetHairMaterialColorSettings({});
		const std::scoped_lock lock(g_skinAmbientStatusMutex);
		auto state = g_skinAmbientStatus;
		state.hairEnabled = false;
		state.hairIntensity = 1.0f;
		state.hairTint = { 1.0f, 1.0f, 1.0f };
		state.lutEnabled = false;
		state.lutStrength = 1.0f;
		PublishCharacterAmbientSettings(state);
	}

	void SetHairAmbientLutSettings(bool a_enabled, float a_strength)
	{
		if (!(a_strength >= 0 && a_strength <= 1))
			return;
		const std::scoped_lock lock(g_skinAmbientStatusMutex);
		auto state = g_skinAmbientStatus;
		state.lutEnabled = a_enabled;
		state.lutStrength = a_strength;
		PublishCharacterAmbientSettings(state);
	}

	void SetSkinAmbientSettings(bool a_enabled, float a_intensity, std::array<float, 3> a_tint, bool a_hair)
	{
		const std::scoped_lock lock(g_skinAmbientStatusMutex);
		auto state = g_skinAmbientStatus;
		if (a_hair) {
			state.hairEnabled = a_enabled;
			state.hairIntensity = a_intensity;
			state.hairTint = a_tint;
		} else {
			state.enabled = a_enabled;
			state.intensity = a_intensity;
			state.tint = a_tint;
		}
		PublishCharacterAmbientSettings(state);
	}

	SkinAmbientSettings GetSkinAmbientSettings() noexcept
	{
		const std::scoped_lock lock(g_skinAmbientStatusMutex);
		auto state = g_skinAmbientStatus;
		state.boundCount = g_skinAmbientBound.load(std::memory_order_relaxed);
		return state;
	}

	void BindSkinCompositeAmbient(ID3D11DeviceContext* a_context) noexcept
	{
		const auto request = g_skinAmbientRequest.load(std::memory_order_acquire);
		if (!request || !g_compositeInside)
			return;
		const auto& view = t_skinComposite;
		const auto reject = [&](const char* a_result) {
			const std::scoped_lock lock(g_skinAmbientStatusMutex);
			if (g_skinAmbientStatus.revision != request->revision || view.request != request)
				return;
			g_skinAmbientStatus.viewEpoch = view.epoch;
			g_skinAmbientStatus.authorized = false;
			g_skinAmbientStatus.retired = false;
			g_skinAmbientStatus.status = a_result;
		};
		if (!IsActualSkinAmbientCompositeShader(a_context))
			return reject("shader_rejected");

		if (!view.epoch || view.request != request || view.frame != GetFrameCount() || view.context != a_context || view.device != GetDevice())
			return reject("publication_rejected");
		const auto live = std::ranges::find_if(g_entries, [&](const Entry& e) {
			return e.target.coveragePreview && e.owner->IsEnabled() && e.ready && e.resourceGeneration == view.generation &&
			       e.frameSerial == view.frame && e.device == view.device;
		});
		if (live == g_entries.end())
			return reject("generation_rejected");
		const auto at = [&](UINT a_slot) {
			winrt::com_ptr<ID3D11ShaderResourceView> resource;
			a_context->PSGetShaderResources(a_slot, 1, resource.put());
			return resource;
		};
		const auto identity = [&](ID3D11ShaderResourceView* a_srv) {
			return face_transport::ShaderResourceIdentity(a_srv, view.width, view.height);
		};
		using RT = RE::BSGraphics::RenderTargetID;
		const auto base = identity(at(0).get());
		const auto material = identity(at(3).get());
		const auto diffuse = identity(at(5).get());
		const auto secondary = identity(at(6).get());
		const auto nativeDepth = identity(GetSceneDepthSRV());
		const auto canonical = at(17);
		if (!base || base.get() != view.producer.resources[0].get() ||
			!material || material.get() != view.producer.producerMRT3.get() ||
			!diffuse || diffuse.get() != identity(GetRenderTargetSRV(RT::kDiffuseLight)).get() ||
			!secondary || secondary.get() != identity(GetRenderTargetSRV(RT::kDiffuseSpecular)).get() ||
			!nativeDepth || nativeDepth.get() != view.producer.resources[3].get() ||
			!identity(canonical.get()) || canonical.get() != render::GetCanonicalSceneDepthSRV() ||
			!identity(at(4).get()) || identity(at(4).get()).get() != identity(GetRenderTargetSRV(RT::kGBufferEmissive)).get() ||
			!identity(at(26).get()) || !identity(at(29).get()) || !identity(at(27).get()) || !identity(at(28).get()))
			return reject("resource_rejected");
		const auto raster = face_transport::ReadRasterMapping(a_context);
		if (!face_transport::CompositeRasterMismatch(view.producer.mapping, raster, view.width, view.height).empty())
			return reject("raster_rejected");
		struct Constants
		{
			std::array<UINT, 4> header, extent;
			std::array<float, 4> values, hairValues;
		};
		static_assert(sizeof(Constants) == 64);
		thread_local winrt::com_ptr<ID3D11Buffer> buffer;
		thread_local winrt::com_ptr<ID3D11ShaderResourceView> srv, hairLut;
		winrt::com_ptr<ID3D11Device> owner;
		if (buffer)
			buffer->GetDevice(owner.put());
		if (owner.get() != view.device || !srv) {
			buffer = nullptr;
			srv = nullptr;
			hairLut = nullptr;
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = sizeof(Constants);
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			D3D11_SHADER_RESOURCE_VIEW_DESC resource{};
			resource.Format = DXGI_FORMAT_R32G32B32A32_UINT;
			resource.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
			resource.Buffer.NumElements = 4;
			if (FAILED(view.device->CreateBuffer(&desc, nullptr, buffer.put())) ||
				FAILED(view.device->CreateShaderResourceView(buffer.get(), &resource, srv.put())))
				return reject("allocation_rejected");
		}
		Constants data{ { 0x53414D32, request->enabled, request->hairEnabled, 0 },
			{ view.width, view.height, static_cast<UINT>(raster.viewport.Width), static_cast<UINT>(raster.viewport.Height) },
			{ request->tint[0], request->tint[1], request->tint[2], request->intensity },
			{ request->hairTint[0], request->hairTint[1], request->hairTint[2], request->hairIntensity } };
		{
			const std::scoped_lock lock(g_skinAmbientStatusMutex);
			if (g_skinAmbientStatus.revision != request->revision)
				return;
			if (BindScopedSkinAmbientSlot(a_context, srv.get())) {
				if (request->lutEnabled && request->lutStrength > 0) {
					if (!hairLut)
						hairLut = CreateHairAmbientLut(view.device);
					if (hairLut && BindScopedHairAmbientLut(a_context, hairLut.get())) {
						data.header[3] = std::bit_cast<UINT>(request->lutStrength);
						++g_skinAmbientStatus.lutBoundCount;
					}
				}
				a_context->UpdateSubresource(buffer.get(), 0, nullptr, &data, 0, 0);
				g_skinAmbientBound.fetch_add(1, std::memory_order_relaxed);
				g_skinAmbientStatus.viewEpoch = view.epoch;
				g_skinAmbientStatus.authorized = true;
				g_skinAmbientStatus.retired = false;
				g_skinAmbientStatus.status = request->lutEnabled && request->lutStrength > 0 && !data.header[3] ? "bound_without_lut" : "bound";
				return;
			}
		}
		reject("slot_rejected");
	}

	bool BindFaceSdfCompositeAmbient(ID3D11DeviceContext* a_context) noexcept
	{
		auto& snap = g_compositeFace;
		const auto* graphics = GetGraphicsState();
		if (!g_compositeInside || g_compositeAmbient == std::array<float, 4>{ 1, 1, 1, 1 })
			return false;
		const auto record = [&](AmbientStage a_stage) { RecordAmbientStage(a_stage, snap.key.publication); };
		record(AmbientStage::kCompositeAttempted);
		if (!snap.key.epoch || !graphics ||
			graphics->frameCount != snap.key.frame || !a_context || a_context != GetImmediateContext()) {
			record(AmbientStage::kSnapshotRejected);
			return false;
		}
		if (!IsActualFaceSdfCompositeShader(a_context)) {
			record(AmbientStage::kShaderRejected);
			return false;
		}
		const auto identity = [&](ID3D11ShaderResourceView* a_view) {
			return face_transport::ShaderResourceIdentity(a_view, snap.width, snap.height);
		};
		const auto at = [&](UINT a_slot) {
			winrt::com_ptr<ID3D11ShaderResourceView> view;
			a_context->PSGetShaderResources(a_slot, 1, view.put());
			return view;
		};
		if (identity(at(0).get()).get() != snap.base.get() || identity(at(3).get()).get() != snap.material.get() ||
			identity(at(5).get()).get() != snap.diffuse.get() || identity(at(6).get()).get() != snap.secondary.get() ||
			identity(GetSceneDepthSRV()).get() != snap.sourceDepth.get() ||
			!identity(at(4).get()) || !identity(at(29).get()) || !identity(at(17).get()) || at(17).get() != render::GetCanonicalSceneDepthSRV()) {
			record(AmbientStage::kResourceRejected);
			return false;
		}
		const auto raster = face_transport::ReadRasterMapping(a_context);
		if (const auto mismatch = face_transport::CompositeRasterMismatch(snap.raster, raster, snap.width, snap.height); !mismatch.empty()) {
			static std::uint64_t samples = 0;
			++samples;
			if (samples <= 4 || (samples & (samples - 1)) == 0) {
				const auto describe = [](const face_transport::RasterMapping& a_mapping) {
					const auto& v = a_mapping.viewport;
					const auto& r = a_mapping.scissor;
					return std::format("valid={} viewport_count={} viewport=({},{},{},{},{},{}) scissor_enabled={} scissor_count={} rect=({},{},{},{})",
						a_mapping.valid, a_mapping.viewportCount, v.TopLeftX, v.TopLeftY, v.Width, v.Height, v.MinDepth, v.MaxDepth,
						a_mapping.scissorEnabled, a_mapping.scissorCount, r.left, r.top, r.right, r.bottom);
				};
				L->info("Face SDF composite raster mismatch: publication={} reason={} texture={}x{} main=[{}] composite=[{}]",
					snap.key.publication, mismatch, snap.width, snap.height, describe(snap.raster), describe(raster));
			}
			record(AmbientStage::kRasterRejected);
			return false;
		}
		// A flush can precede another flush without submitting a draw. Revalidate
		// each graphics flush in the first Composite scope. The shader always
		// reads the original lighting accumulators; the scope never writes them.
		const bool bound = BindScopedFaceSdfCompositeSlots(a_context, snap.constants.get(), snap.payload.get(), snap.matrix.get());
		record(bound ? AmbientStage::kBindingSuccess : AmbientStage::kBindingRejected);
		return bound;
	}

	void ObserveFaceSdfAccumulationDraw(ID3D11DeviceContext* a_context, bool a_shadowOnly, std::uint32_t a_descriptor) noexcept
	{
		if (!REX::FModule::IsRuntimeOG())
			return;
		thread_local unsigned samples = 0;
		auto* publication = FindCurrentFacePublication(a_context, !a_shadowOnly);
		if (!publication) {
			if (samples < 8) {
				++samples;
				L->info("FaceSDF COM draw: descriptor={:#x} shadow_only={} publication_rejected=true observation_only=true", a_descriptor, a_shadowOnly);
			}
			return;
		}
		const auto epoch = publication->passLifetime.epoch;
		const face_transport::AccumulationPublication key{
			publication->frameSerial, epoch, publication->resourceGeneration, publication->publicationId
		};
		const auto& extent = publication->texture->desc;
		if (!a_shadowOnly) {
			// This diagnostic records preview-eligible observations without changing draw bindings.
			if (ValidateParallaxFaceTransportConsumerView(a_context, nullptr, nullptr, true))
				publication->accumulationWitness.Observe(key, face_transport::ReadAccumulationTargets(a_context, extent.Width, extent.Height));
		}
		if (samples < 8) {
			++samples;
			L->info("FaceSDF COM draw: descriptor={:#x} shadow_only={} epoch={} publication={} accumulation_match={} observation_only=true",
				a_descriptor, a_shadowOnly, epoch, publication->publicationId,
				publication->accumulationWitness.Matches(key, face_transport::ReadAccumulationTargets(a_context, extent.Width, extent.Height)));
		}
	}

	void AttachParallaxFaceTransportTargetWithCallback(ShaderReplacementRegistration& a_registration, std::function<void(ID3D11DeviceContext*)> a_afterBind)
	{
		if (a_registration.targetId != ShaderInjectionTarget::kDeferredPrepass)
			return;
		a_registration.bind = [afterBind = std::move(a_afterBind)](ID3D11DeviceContext* a_context) {
			if (GetActiveShaderInjectionStage() == ShaderStage::kPixel) {
				BindTargets(a_context);
				CaptureParallaxFaceTransportProducerView(a_context);
			}
			if (afterBind)
				afterBind(a_context);
		};
	}

	void AttachPrepassExtraTargets(ShaderReplacementRegistration& a_registration)
	{
		if (a_registration.targetId == ShaderInjectionTarget::kDeferredPrepass)
			a_registration.bind = &BindTargets;
	}

	ID3D11ShaderResourceView* GetPrepassExtraTargetSRV(PrepassExtraTargetId a_id) noexcept
	{
		if (a_id >= g_entries.size())
			return nullptr;
		const auto& entry = g_entries[a_id];
		return entry.ready ? entry.texture->srv.get() : nullptr;
	}

}

// Harness calls these exports on the game thread; they never access the GPU.
namespace cs::engine
{
	extern "C" __declspec(dllexport) const char* F4SRF_TestSkinNprV1(const char* a_params) noexcept
	{
		try {
			wchar_t enabled[2]{};
			if (GetEnvironmentVariableW(L"F4SRF_TEST_API", enabled, 2) != 1 || enabled[0] != L'1')
				return R"({"error":"Skin test API is disabled"})";
			using Json = nlohmann::json;
			const auto params = Json::parse(a_params ? a_params : "{}");
			if (!params.is_object())
				return R"({"error":"Expected an object"})";
			if (params.contains("observeEyeRef")) {
				const auto& reference = params["observeEyeRef"];
				if (params.size() != 1 || !reference.is_number_unsigned() ||
					reference.get<std::uint64_t>() > 0xFFFFFFFFULL)
					return R"({"error":"Expected standalone unsigned observeEyeRef FormID"})";
				return ArmNpcEyeObservation(reference.get<std::uint32_t>()) ?
				           R"({"armed":true})" :
				           R"({"error":"Expected a loaded OG actor reference with FaceGen"})";
			}
			if (params.contains("profile")) {
				if (params.size() != 1 || !params["profile"].is_number_integer())
					return R"({"error":"Expected standalone integer profile request"})";
				const auto count = params["profile"].get<std::int64_t>();
				if (count < 0 || count > 600)
					return R"({"error":"Expected profile sample count 0-600"})";
				static thread_local std::string profileResponse;
				if (count) {
					profileResponse = Json{ { "started", render::profiling::StartBoundedSamples(static_cast<UINT>(count)) } }.dump();
				} else {
					auto samples = Json::array();
					for (const auto& sample : render::profiling::ReadBoundedSamples())
						samples.push_back({ sample.sequence, sample.intervalMs, sample.profiledCpuMs, sample.profiledGpuMs,
							sample.compositeCpuMs, sample.compositeGpuMs, sample.compositeSample });
					profileResponse = Json{ { "columns", { "sequence", "intervalMs", "profiledCpuMs", "profiledGpuMs", "compositeCpuMs", "compositeGpuMs", "validTimings" } },
						{ "samples", std::move(samples) },
						{ "timingProvenance", "Composite freshness only; aggregate pass timings have no verified common source frame" } }
					                      .dump();
				}
				return profileResponse.c_str();
			}
			if (params.contains("eyeLighting")) {
				const auto& input = params["eyeLighting"];
				if (params.size() != 1 || !input.is_object() || !input.contains("enabled") || !input["enabled"].is_boolean())
					return R"({"error":"Expected standalone eyeLighting object with boolean enabled"})";
				for (const auto& [key, value] : input.items()) {
					if (key != "enabled" && ((key != "specularStrength" && key != "roughnessMultiplier" && key != "reflectionStrength") || !value.is_number()))
						return R"({"error":"Invalid eyeLighting parameter"})";
				}
				if (!render::SetEyeLighting(input["enabled"].get<bool>(), input.value("specularStrength", 1.0f),
						input.value("roughnessMultiplier", 1.0f), input.value("reflectionStrength", 1.0f)))
					return R"({"error":"Eye Lighting settings rejected"})";
				return R"({"accepted":true,"scope":"native-class-254-ggx","reflectionScope":"opaque-eye-prepass-environment-amplitude-experimental","applied":null})";
			}
			const bool eyeRequest = params.contains("eyeMaterial") || params.contains("resetEyeNpr");
			if (!g_skinLightingLifecycle && !eyeRequest && !params.empty())
				return R"({"error":"Skin test API is disabled"})";
			if (params.contains("resetAllHair")) {
				if (params.size() != 1 || !params["resetAllHair"].is_boolean() || params["resetAllHair"] != true)
					return R"({"error":"Expected standalone resetAllHair=true"})";
				ResetAllHairNprSettings();
			}
			if (params.contains("hairAmbientLut")) {
				const auto& input = params["hairAmbientLut"];
				if (params.size() != 1 || !input.is_object() || !input.contains("enabled") || !input["enabled"].is_boolean())
					return R"({"error":"Expected standalone hairAmbientLut object with boolean enabled"})";
				const auto strength = input.value("strength", 1.0f);
				if (!(strength >= 0 && strength <= 1))
					return R"({"error":"Invalid Hair Ambient LUT strength"})";
				SetHairAmbientLutSettings(input["enabled"].get<bool>(), strength);
			}
			if (params.contains("resetEyeNpr")) {
				if (params.size() != 1 || !params["resetEyeNpr"].is_boolean() || params["resetEyeNpr"] != true)
					return R"({"error":"Expected standalone resetEyeNpr=true"})";
				if (!render::SetEyeMaterialColorSettings({}))
					return R"({"error":"Eye NPR is unsupported on this runtime"})";
				std::ignore = render::SetEyeLighting(false, 1.0f, 1.0f);
			}
			if (params.contains("eyeMaterial") || params.contains("hairMaterial")) {
				const bool eye = params.contains("eyeMaterial");
				const auto& input = params[eye ? "eyeMaterial" : "hairMaterial"];
				if (params.size() != 1 || !input.is_object())
					return R"({"error":"Expected standalone eyeMaterial or hairMaterial object"})";
				if (eye) {
					for (const auto& [key, value] : input.items())
						if (key != "enabled" && key != "brightness" && key != "saturation" && key != "tint")
							return R"({"error":"Unknown eyeMaterial parameter"})";
				}
				auto material = eye ? render::GetEyeMaterialColorSettings() : render::GetHairMaterialColorSettings();
				material.enabled = input.value("enabled", material.enabled);
				material.brightness = input.value("brightness", material.brightness);
				material.saturation = input.value("saturation", material.saturation);
				material.tint = input.value("tint", material.tint);
				if (!(eye ? render::SetEyeMaterialColorSettings(material) : render::SetHairMaterialColorSettings(material)))
					return R"({"error":"Unsupported runtime or invalid material color settings"})";
			}
			if (params.contains("hair")) {
				const auto& input = params["hair"];
				if (params.size() != 1 || !input.is_object())
					return R"({"error":"Expected standalone hair object"})";
				auto hair = GetHairPreviewSettings();
				hair.enabled = input.value("enabled", hair.enabled);
				hair.mode = input.value("mode", hair.mode);
				hair.threshold = input.value("threshold", hair.threshold);
				hair.softness = input.value("softness", hair.softness);
				hair.tint = input.value("tint", hair.tint);
				hair.legacy = input.value("legacy", hair.legacy);
				hair.chromatic = input.value("chromatic", hair.chromatic);
				hair.scalar = input.value("scalar", hair.scalar);
				hair.separateScalar = input.value("separateScalar", hair.separateScalar);
				hair.scalarThreshold = input.value("scalarThreshold", hair.scalarThreshold);
				hair.scalarSoftness = input.value("scalarSoftness", hair.scalarSoftness);
				hair.specular = input.value("specular", hair.specular);
				hair.influence = input.value("influence", hair.influence);
				hair.diffuseStrength = input.value("diffuseStrength", hair.diffuseStrength);
				hair.specularStrength = input.value("specularStrength", hair.specularStrength);
				hair.specularWidth = input.value("specularWidth", hair.specularWidth);
				hair.lightTint = input.value("lightTint", hair.lightTint);
				hair.specularTint = input.value("specularTint", hair.specularTint);
				SetHairPreviewSettings(hair);
			}
			if (params.contains("ambient") || params.contains("hairAmbient")) {
				const bool hairAmbient = params.contains("hairAmbient");
				const auto& ambient = params[hairAmbient ? "hairAmbient" : "ambient"];
				if (params.size() != 1 || !ambient.is_object() || !ambient.contains("enabled") || !ambient["enabled"].is_boolean())
					return R"({"error":"Expected standalone ambient object with boolean enabled"})";
				const auto intensity = ambient.value("intensity", 1.0f);
				const auto tint = ambient.value("tint", std::array<float, 3>{ 1, 1, 1 });
				if (!std::isfinite(intensity) || intensity < 0 || intensity > 2 ||
					!std::ranges::all_of(tint, [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; }))
					return R"({"error":"Invalid ambient intensity or tint"})";
				SetSkinAmbientSettings(ambient["enabled"].get<bool>(), intensity, tint, hairAmbient);
			}
			for (const auto& [key, value] : params.items())
				if (key != "mode" && key != "ramp" && key != "lightTint" && key != "shadowTint" && key != "policy" && key != "ambient" && key != "hairAmbient" && key != "hair" && key != "hairMaterial" && key != "hairAmbientLut" && key != "resetAllHair" && key != "eyeMaterial" && key != "resetEyeNpr")
					return R"({"error":"Unknown parameter"})";
			if (!params.empty() && !params.contains("ambient") && !params.contains("hairAmbient") && !params.contains("hair") && !params.contains("hairMaterial") && !params.contains("hairAmbientLut") && !params.contains("resetAllHair") && !params.contains("eyeMaterial") && !params.contains("resetEyeNpr")) {
				if (!params.contains("mode") || !params["mode"].is_number_integer())
					return R"({"error":"Expected integer mode 0-3"})";
				const auto mode = params["mode"].get<std::int64_t>();
				if (mode < 0 || mode > 3)
					return R"({"error":"Invalid mode"})";
				const bool hard = mode == 3;
				skin_lighting::ReceiverConstants request{};
				request.mode = static_cast<unsigned>(mode);
				request.ramp = hard ? std::array{ 0.50f, 0.01f, 1.35f, 0.05f } : std::array{ 0.40f, 0.20f, 1.0f, 0.10f };
				request.lightTint = hard ? std::array{ 1.0f, 0.81f, 0.58f, 0.0f } : std::array{ 1.0f, 0.93f, 0.83f, 0.0f };
				request.shadowTint = hard ? std::array{ 0.54f, 0.30f, 0.63f, 0.0f } : std::array{ 0.86f, 0.59f, 0.75f, 0.0f };
				const auto read = [&](const char* a_key, auto& a_target, std::size_t a_count) {
					const auto it = params.find(a_key);
					if (it == params.end())
						return true;
					if (!it->is_array() || it->size() != a_count)
						return false;
					for (std::size_t i = 0; i < a_count; ++i) {
						const float min = a_count == 4 && i == 1 ? 0.001f : 0.0f;
						const float max = a_count == 4 && i == 2 ? 4.0f : 1.0f;
						if (!(*it)[i].is_number())
							return false;
						const auto value = (*it)[i].get<float>();
						if (!std::isfinite(value) || value < min || value > max)
							return false;
						a_target[i] = value;
					}
					return true;
				};
				if (!read("ramp", request.ramp, 4) || !read("lightTint", request.lightTint, 3) ||
					!read("shadowTint", request.shadowTint, 3))
					return R"({"error":"Invalid ramp or tint"})";
				const auto policy = params.value("policy", std::string("strict"));
				if (policy != "strict" && policy != "material5")
					return R"({"error":"Expected policy strict or material5"})";
				SetSkinLightingRequest(request, policy == "material5" ?
													skin_lighting::SelectionPolicy::kFinalMaterialClassPreview :
													skin_lighting::SelectionPolicy::kStrictSkinMarker);
			}
			const auto status = GetSkinLightingDrawStatus();
			static thread_local std::string response;
			constexpr std::array names{ "NotRequested", "PublicationUnavailable", "GenerationMismatch", "ShaderMismatch", "ObserverUnavailable", "MaterialMismatch", "DepthMismatch", "RasterMismatch", "AccumulationMismatch", "BlendMismatch", "B13Occupied", "T69Occupied", "AllocationFailed", "InvalidArguments", "InvalidBuffer", "InvalidSrv", "DeviceMismatch", "InvalidTexture", "ClassInstance", "Context1Unavailable", "NestedBinding", "ConstantReadbackMismatch", "MarkerReadbackMismatch", "Opened", "RepeatedFlush", "NestedRoute" };
			static_assert(names.size() == g_skinResults.size());
			Json counts = Json::object();
			for (std::size_t i = 0; i < names.size(); ++i)
				counts[names[i]] = g_skinResults[i].load(std::memory_order_relaxed);
			const auto ambient = GetSkinAmbientSettings();
			const auto hair = GetHairPreviewSettings();
			const auto material = render::GetHairMaterialColorSettings();
			const auto eye = render::GetEyeMaterialColorSettings();
			const auto eyeLighting = render::GetEyeLightingSettings();
			response = Json{
				{ "eyeLighting", { { "enabled", eyeLighting.enabled }, { "specularStrength", eyeLighting.specularStrength },
									 { "roughnessMultiplier", eyeLighting.roughnessMultiplier }, { "reflectionStrength", eyeLighting.reflectionStrength },
									 { "applied", nullptr } } },
				{ "eyeMaterial", { { "enabled", eye.enabled }, { "requested", eye.enabled },
									 { "runtimeSupported", render::IsCharacterMaterialColorSupported() }, { "applied", nullptr }, { "brightness", eye.brightness }, { "saturation", eye.saturation }, { "tint", eye.tint } } },
				{ "hairMaterial", { { "enabled", material.enabled }, { "brightness", material.brightness },
									  { "saturation", material.saturation }, { "tint", material.tint } } },
				{ "hair", { { "enabled", hair.enabled }, { "mode", hair.mode }, { "threshold", hair.threshold }, { "softness", hair.softness }, { "tint", hair.tint }, { "legacy", hair.legacy }, { "chromatic", hair.chromatic }, { "scalar", hair.scalar }, { "separateScalar", hair.separateScalar }, { "scalarThreshold", hair.scalarThreshold }, { "scalarSoftness", hair.scalarSoftness }, { "specular", hair.specular }, { "influence", hair.influence }, { "diffuseStrength", hair.diffuseStrength }, { "specularStrength", hair.specularStrength }, { "specularWidth", hair.specularWidth }, { "lightTint", hair.lightTint }, { "specularTint", hair.specularTint }, { "requested", status.hairRequested }, { "authorized", status.hairAuthorized }, { "scopeReturned", status.hairScopeReturned } } },
				{ "ambient", { { "enabled", ambient.enabled }, { "intensity", ambient.intensity }, { "tint", ambient.tint },
								 { "boundCount", ambient.boundCount }, { "status", ambient.status },
								 { "revision", ambient.revision }, { "viewEpoch", ambient.viewEpoch },
								 { "authorized", ambient.authorized }, { "retired", ambient.retired } } },
				{ "hairAmbientLut", { { "enabled", ambient.lutEnabled }, { "strength", ambient.lutStrength }, { "boundCount", ambient.lutBoundCount } } },
				{ "hairAmbient", { { "enabled", ambient.hairEnabled }, { "intensity", ambient.hairIntensity }, { "tint", ambient.hairTint },
									 { "boundCount", ambient.boundCount }, { "status", ambient.status }, { "revision", ambient.revision }, { "viewEpoch", ambient.viewEpoch } } },
				{ "bindingLastResult", names[static_cast<std::size_t>(g_skinLast.load(std::memory_order_acquire))] },
				{ "bindingResultCounts", std::move(counts) },
				{ "nativeRestored", g_skinRestored.load(std::memory_order_relaxed) },
				{ "nativeReturned", g_skinReturned.load(std::memory_order_relaxed) },
				{ "build", CS_BUILD_DESCRIBE }, { "commit", CS_BUILD_GIT_SHA },
				{ "frame", GetFrameCount() }, { "requested", status.requestedMode },
				{ "effective", status.effectiveMode }, { "shaderObserved", status.shaderObserved },
				{ "bindingObserved", status.scopeBound }, { "nativeFlushObserved", status.nativeFlushObserved },
				{ "policy", status.policy == skin_lighting::SelectionPolicy::kFinalMaterialClassPreview ? "material5" : "strict" },
				{ "requestRevision", status.requestRevision }, { "viewEpoch", status.epoch }, { "resourceGeneration", status.generation },
				{ "viewRetired", status.retired }, { "authorizedMode", status.authorizedMode },
				{ "evidence", status.nativeRouteReturned ? "nativeScopeReturned" : status.scopeBound ? "bindingOpened" :
																									   "none" },
				{ "scopeResult", names[static_cast<std::size_t>(status.lastResult)] },
				{ "previewAuthorized", !status.retired && status.authorizedMode >= 2 }, { "writerVerified", false }, { "veto", static_cast<unsigned>(GetSkinLightingVeto()) }
			}.dump();
			return response.c_str();
		} catch (...) {
			return R"({"error":"Invalid Skin NPR test request"})";
		}
	}
}
