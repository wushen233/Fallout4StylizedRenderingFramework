#include "VanillaPBR.h"

#include "DynamicCubemaps.h"
#include "Menu/Section.h"
#include "Menu/SettingsEdit.h"
#include "Render/Engine.h"
#include "Render/FeatureShaderBindings.h"
#include "Render/FrameBindings.h"
#include "Render/ShaderFamilyDescriptor.h"
#include "Render/SharedData.h"
#include "Render/SharedDataLayout.h"
#include "Render/SubstrateSlots.h"
#include "Telemetry/Telemetry.h"

#include <DearModdingUI/Client.h>

namespace cs::features
{
	namespace
	{
		constexpr std::array kDebugViews{
			FeatureDebugView{ "live", "Live sample (conditioned)", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "authored", "Authored sample", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "environment", "Final environment (iblColor)", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "live-lod", "Live LOD (red: raised to the authored blur)", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "live-light", "Live reflection light (ambient only)", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "live-occlusion", "Live specular occlusion (SSGI, without native AO)", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "material-class", "Composite class (254 green, 255 gray, 253 yellow, other blue)", FeatureDebugViewKind::kFullscreen },
			FeatureDebugView{ "environment-source", "Environment source (authored green, live blue, no sample black)", FeatureDebugViewKind::kFullscreen }
		};

	}

	VanillaPBR* VanillaPBR::GetSingleton()
	{
		static VanillaPBR instance;
		return &instance;
	}

	void VanillaPBR::Load()
	{
		if (!engine::RegisterFeatureShaderBindings(*this, [this](engine::ShaderReplacementRegistration& registration) {
				if (registration.targetId == engine::ShaderInjectionTarget::kBsdfComposite)
					registration.bind = [this](ID3D11DeviceContext* a_context) {
						if (_blurMatchActive && engine::ActiveCompositeHasLiveEnvironment())
							_blurMatch.CaptureAuthored(a_context);
					};
			})) {
			FailLoad("Vanilla PBR shader contribution registration failed.");
			return;
		}
	}

	void VanillaPBR::OnD3D11Ready(IDXGIAdapter*, ID3D11Device* a_device)
	{
		_blurMatchCreated.store(_blurMatch.Create(a_device, *Log()), std::memory_order_release);
	}

	void VanillaPBR::OnEnabledChanged(bool a_enabled) noexcept
	{
		if (!a_enabled)
			_releaseBlurMatch.store(true, std::memory_order_release);
	}

	void VanillaPBR::Prepass()
	{
		auto* context = engine::GetImmediateContext();
		if (!context)
			return;
		if (_releaseBlurMatch.exchange(false, std::memory_order_acq_rel))
			_blurMatch.Release();
		// Unbound first: the table is rewritten as a compute output.
		ID3D11ShaderResourceView* table = nullptr;
		engine::BindFrameShaderResources(context, engine::ShaderStage::kPixel, cs::render::kVanillaPbrLiveLODSlot, 1, &table);
		_blurMatchActive = IsEnabled() && _liveEnvironmentEnabled.load() && _liveEnvironmentReady.load() &&
		                   _blurMatchCreated.load(std::memory_order_acquire);
		if (!_blurMatchActive)
			return;
		table = _blurMatch.Update(context, DynamicCubemaps::GetSingleton()->GetSharpReflectionsSRV(),
			DynamicCubemaps::GetSingleton()->GetReflectionsGeneration());
		engine::BindFrameShaderResources(context, engine::ShaderStage::kPixel, cs::render::kVanillaPbrLiveLODSlot, 1, &table);
	}

	bool VanillaPBR::ValidateInjectionPrerequisites(std::string& a_error)
	{
		if (!render::IsSharedDataReady()) {
			a_error = "Vanilla PBR requires the shared b7 substrate";
			return false;
		}
		return true;
	}

	void VanillaPBR::WriteSharedData(render::SharedFeatureDataCB&, render::FO4SharedDataCB& a_fo4)
	{
		a_fo4.VanillaPBREnable = 1u;
		a_fo4.VanillaPBREnableGGX = _settings.EnableGGX;
		a_fo4.VanillaPBREnableEyeSpecialHandling = _settings.EnableEyeSpecialHandling;
		a_fo4.VanillaPBRRoughnessMultiplier = _settings.RoughnessMultiplier;
		a_fo4.VanillaPBRSpecularRoughnessBlend = _settings.SpecularRoughnessBlend;
		a_fo4.VanillaPBRBaseF0Multiplier = _settings.BaseF0Multiplier;
		a_fo4.VanillaPBRMinF0 = _settings.MinF0;
		a_fo4.VanillaPBRSplitScreen = _settings.SplitScreen;
		a_fo4.VanillaPBRSplitPosition = _settings.SplitPosition;
		a_fo4.VanillaPBRSplitMode = static_cast<std::uint32_t>(_settings.splitMode);
		const bool environmentReady = DynamicCubemaps::GetSingleton()->GetSharpReflectionsSRV() != nullptr;
		a_fo4.VanillaPBRLiveEnvironment = _settings.LiveEnvironment && environmentReady;
		_directEnabled = _settings.EnableGGX;
		_liveEnvironmentEnabled = _settings.LiveEnvironment;
		_liveEnvironmentReady = environmentReady;
	}

	void VanillaPBR::DrawSettings()
	{
		using namespace vanilla_pbr;
		settings::SettingsEdit edit{ *this };
		const auto field = edit.Bind(_live);
		if (const ui::Section section{ "vanilla-pbr-general", "General" }; section) {
			field(&Settings::EnableGGX, { .help = "Replace direct Phong specular with GGX." });
			field(&Settings::EnableEyeSpecialHandling);
			field(&Settings::RoughnessMultiplier);
			field(&Settings::SpecularRoughnessBlend);
			field(&Settings::BaseF0Multiplier);
			field(&Settings::MinF0, { .help = "Minimum dielectric F0." });
			field(&Settings::LiveEnvironment, { .help = "Envmapped materials reflect the live Dynamic Cubemaps world through vanilla's envmap formula instead of their authored cubemap." });
			constexpr std::array splitModes{
				dmui::ChoiceOption<SplitMode>{ SplitMode::kDirect, "Direct", "direct" },
				dmui::ChoiceOption<SplitMode>{ SplitMode::kReflections, "Reflections", "reflections" },
				dmui::ChoiceOption<SplitMode>{ SplitMode::kCombined, "Combined", "combined" }
			};
			field(&Settings::SplitScreen, { .help = "Native on the left; selected Vanilla PBR paths on the right." });
			field.Choice(&Settings::splitMode, splitModes, { .help = "Choose which feature paths use the split-screen side; Reflections is the live environment." });
			field(&Settings::SplitPosition);
		}
		if (render::IsCharacterMaterialColorSupported()) {
			const ui::Section section{ "eye-npr", "Experimental Eye Material (whole opaque Eye surface)" };
			if (section) {
				const auto before = render::GetEyeMaterialColorSettings();
				auto eye = before;
				dmui::ui::Text("OG runtime supported | Eye Color requested: %s | GPU applied: unverified", before.enabled ? "on" : "off");
				dmui::ui::Text("%s", "Normal launch supported; no environment opt-in. Requires admitted Eye Prepass draws.");
				ui::EditSetting({ "eye-color-enable", { .label = "Eye Material Color" } }, eye.enabled, false);
				ui::EditSetting({ "eye-color-brightness", { .label = "Brightness" } }, eye.brightness, 1.0f, settings::Range{ 0.0f, 2.0f });
				ui::EditSetting({ "eye-color-saturation", { .label = "Saturation" } }, eye.saturation, 1.0f, settings::Range{ 0.0f, 1.0f });
				ui::EditSetting({ "eye-color-tint", { .label = "Tint (linear RGB)" } }, eye.tint, settings::Float3{ 1, 1, 1 });
				if (dmui::ui::Button("Eye Neutral"))
					eye = { .enabled = true };
				const auto lightingBefore = render::GetEyeLightingSettings();
				auto lighting = lightingBefore;
				dmui::ui::Text("Eye Lighting requested: %s | MSS material response requested: %s", lightingBefore.enabled ? "on" : "off",
					lightingBefore.HasMaterialResponse() ? "on" : "off");
				dmui::ui::Text("%s", "Experimental: direct GGX controls require native Class 254. Reflection attenuation uses admitted opaque Eye Prepass.");
				ui::EditSetting({ "eye-lighting-enable", { .label = "Eye Lighting" } }, lighting.enabled, false);
				ui::EditSetting({ "eye-lighting-specular", { .label = "Eye Specular Strength" } }, lighting.specularStrength, 1.0f, settings::Range{ 0.0f, 2.0f });
				ui::EditSetting({ "eye-lighting-roughness", { .label = "Eye Roughness Multiplier" } }, lighting.roughnessMultiplier, 1.0f, settings::Range{ 0.25f, 4.0f });
				ui::EditSetting({ "eye-lighting-reflection", { .label = "Eye Environment Reflection Strength (experimental)" } }, lighting.reflectionStrength, 1.0f, settings::Range{ 0.0f, 1.0f });
				dmui::ui::Text("%s", "Experimental MSS Eye material inputs (not final GGX controls). Enable Eye Lighting to apply.");
				ui::EditSetting({ "eye-material-gloss", { .label = "Eye Material Gloss Scale" } }, lighting.materialGlossScale, 1.0f, settings::Range{ 0.0f, 1.0f });
				ui::EditSetting({ "eye-material-reflectance", { .label = "Eye Material Reflectance Scale" } }, lighting.materialReflectanceScale, 1.0f, settings::Range{ 0.0f, 1.0f });
				ui::EditSetting({ "eye-material-emissive-floor", { .label = "Eye Emissive Floor" } }, lighting.emissiveFloor, 0.0f, settings::Range{ 0.0f, 1.0f });
				if (dmui::ui::Button("Eye Lighting Neutral"))
					lighting = { .enabled = true };
				if (dmui::ui::Button("Reset Eye NPR")) {
					eye = {};
					lighting = {};
				}
				if (eye != before)
					render::SetEyeMaterialColorSettings(eye);
				if (lighting != lightingBefore)
					std::ignore = render::SetEyeLighting(lighting.enabled, lighting.specularStrength, lighting.roughnessMultiplier, lighting.reflectionStrength,
						lighting.materialGlossScale, lighting.materialReflectanceScale, lighting.emissiveFloor);
			}
		}
	}

	std::span<const FeatureDebugView> VanillaPBR::GetDebugViews() const noexcept { return kDebugViews; }
	FullscreenDebugData VanillaPBR::GetFullscreenDebugData() const noexcept
	{
		return { .owner = FullscreenDebugOwner::VanillaPBR, .mode = GetDebugView() };
	}
	void VanillaPBR::CollectTelemetry(telemetry::Sink& a_sink) const
	{
		a_sink.Field("direct_enabled", _directEnabled.load())
			.Field("live_environment_enabled", _liveEnvironmentEnabled.load())
			.Field("live_environment_ready", _liveEnvironmentReady.load())
			.Field("blur_match_authored_slots", _blurMatch.AuthoredSlots())
			.Field("blur_match_profiled_slots", _blurMatch.ProfiledSlots())
			.Field("blur_match_live_ready", _blurMatch.LiveReady())
			.Field("injection_operational", IsInjectionOperational());
	}
	namespace
	{
		cs::AutoRegister<VanillaPBR> _autoRegister;
	}
}
