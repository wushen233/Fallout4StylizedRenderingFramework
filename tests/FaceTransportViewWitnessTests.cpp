#include "Render/CharacterPrototypeContract.h"
#include "Render/FaceTransportViewWitness.h"
#include "Render/NativeEyeIdentity.h"
#include "Render/SemanticDrawAuthorization.h"
#include "Render/SemanticEyePixelMetadata.h"
#include "Render/SemanticEyePublication.h"
#include "Render/SkinLightingReceiver.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif

#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <filesystem>
#include <limits>

// Keep failure diagnostics visible on unattended Windows runners, including
// when the CRT would otherwise route an assert through its report UI.
#undef assert
#define assert(a_expression)                                                                         \
	do {                                                                                             \
		if (!(a_expression)) {                                                                       \
			std::fprintf(stderr, "WARP assertion failed at line %d: %s\n", __LINE__, #a_expression); \
			std::fflush(stderr);                                                                     \
			std::exit(EXIT_FAILURE);                                                                 \
		}                                                                                            \
	} while (false)

namespace
{
	using namespace cs::engine::face_transport;
	constexpr UINT kExtent = 32;

	struct Color
	{
		winrt::com_ptr<ID3D11Texture2D> texture;
		winrt::com_ptr<ID3D11RenderTargetView> rtv;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
	};

	Color CreateColor(ID3D11Device* a_device)
	{
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = kExtent;
		desc.Height = kExtent;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		Color color;
		assert(SUCCEEDED(a_device->CreateTexture2D(&desc, nullptr, color.texture.put())));
		assert(SUCCEEDED(a_device->CreateRenderTargetView(color.texture.get(), nullptr, color.rtv.put())));
		assert(SUCCEEDED(a_device->CreateShaderResourceView(color.texture.get(), nullptr, color.srv.put())));
		return color;
	}
}

int main(int a_argc, char** a_argv)
{
	assert(cs::engine::native_eye::IsEyeMaterial(cs::engine::native_eye::kMaterialFeatureEye, false));
	assert(cs::engine::native_eye::IsEyeMaterial(0, true));
	assert(!cs::engine::native_eye::IsEyeMaterial(1, false));
	assert(!cs::engine::native_eye::IsEyeMaterial(0xFFFFFFFFU, false));
	assert(!cs::engine::native_eye::IsEyeMaterial(0xFFFFFFFFU, true));
	static_assert(cs::engine::native_eye::FitsBakedMarker(10, 3));
	static_assert(!cs::engine::native_eye::FitsBakedMarker(10, 2));
	static_assert(!cs::engine::native_eye::FitsBakedMarker(11, 3));
	static_assert(!cs::engine::native_eye::FitsBakedMarker(-1, 6));
	namespace eye = cs::engine::native_eye;
	namespace enms = cs::engine::enms;
	static_assert(eye::ResolveIdentity(0x10, false, 0, {}).colorAuthorized);
	static_assert(!eye::AuthorizesImmediateColor(0x01000006, eye::ResolveIdentity(0x10, false, 0, {})));
	static_assert(eye::AuthorizesImmediateColor(0x01000006, eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball"))));
	static_assert(!eye::AuthorizesImmediateColor(0x01000007, eye::ResolveIdentity(0x10, false, 0, {})));
	static_assert(eye::AuthorizesImmediateColor(0x01000007, eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball"))));
	static_assert(!eye::AuthorizesImmediateColor(0x7, eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball"))));
	static_assert(!eye::AuthorizesImmediateColor(0x6, eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball"))));
	static_assert(eye::AuthorizesCommandBufferColor(0x6, eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball"))));
	static_assert(!eye::AuthorizesCommandBufferColor(0x6, eye::ResolveIdentity(1, false, 0, {})));
	static_assert(!eye::AuthorizesCommandBufferColor(0x106, eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball"))));
	static_assert(!eye::ResolveIdentity(1, false, 0, {}).colorAuthorized);
	static_assert(eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.eyeball")).source == eye::IdentitySource::kExplicit);
	static_assert(eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.iris")).colorAuthorized);
	static_assert(!eye::ResolveIdentity(1, false, 1, enms::Resolve("eye.cornea")).colorAuthorized);
	static_assert(eye::ResolveIdentity(0x10, false, 1, enms::Resolve("eye.sclera")).source == eye::IdentitySource::kConflict);
	static_assert(!eye::ResolveIdentity(0x10, false, 1, enms::Resolve("eye.lash")).colorAuthorized);
	static_assert(!eye::ResolveIdentity(1, true, 1, enms::Resolve("eye.brow")).colorAuthorized);
	static_assert(!eye::ResolveIdentity(0x10, false, 1, enms::Resolve("eye.unknown")).colorAuthorized);
	static_assert(!eye::ResolveIdentity(0x10, false, 1, enms::Resolve("eye ")).colorAuthorized);
	static_assert(!eye::ResolveIdentity(0x10, false, 2, enms::Resolve("eye.eyeball")).colorAuthorized);
	static_assert(!eye::ResolveIdentity(0xFFFFFFFFU, true, 1, enms::Resolve("eye.eyeball")).colorAuthorized);

	static_assert([] {
		using namespace cs::engine;
		const SemanticDrawWitness target{ 1, 2, 3, 4, 5, 6, 7, 0x106, 1 };
		const SemanticDrawAuthorization request{ target, enms::MaterialRole::kEyeEyeball, true };
		SemanticDrawScope scope{ request, true, false };
		if (!scope.Consume(target) || scope.Consume(target))
			return false;
		SemanticDrawScope nested{ request, true, true };
		SemanticDrawScope replay{ request, false, false };
		if (nested.Consume(target) || replay.Consume(target))
			return false;
		auto other = target;
		++other.frame;
		SemanticDrawScope expired{ request, true, false };
		return !expired.Consume(other) && !expired.Consume(target);
	}());

	cs::engine::native_eye::ObservationBudget<int, 2> observations;
	assert(observations.Admit(5));
	assert(!observations.Admit(5));
	assert(observations.Admit(6));
	assert(!observations.Admit(7));
	assert(cs::engine::native_eye::kMarkerZ == 1.0F);
	assert(cs::engine::native_eye::kMarkerW == -1.0F);

	using cs::engine::face_transport::AccumulationWitness;
	using cs::engine::face_transport::IsIndependentCascadeBlend;
	D3D11_BLEND_DESC1 cascade{};
	auto& blend = cascade.RenderTarget[0];
	blend.BlendEnable = TRUE;
	blend.SrcBlend = D3D11_BLEND_DEST_COLOR;
	blend.DestBlend = D3D11_BLEND_ZERO;
	blend.BlendOp = D3D11_BLEND_OP_ADD;
	blend.SrcBlendAlpha = D3D11_BLEND_ONE;
	blend.DestBlendAlpha = D3D11_BLEND_ZERO;
	blend.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blend.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	assert(IsIndependentCascadeBlend(cascade));
	cascade.IndependentBlendEnable = TRUE;
	assert(!IsIndependentCascadeBlend(cascade));
	cascade.IndependentBlendEnable = FALSE;
	blend.LogicOpEnable = TRUE;
	assert(!IsIndependentCascadeBlend(cascade));
	blend.LogicOpEnable = FALSE;
	blend.RenderTargetWriteMask = 0;
	assert(!IsIndependentCascadeBlend(cascade));
	AccumulationWitness empty;
	assert(!empty.Matches({ 1, 2, 3, 4 }, {}));
	empty.Observe({ 1, 2, 3, 4 }, {});
	assert(!empty.Matches({ 1, 2, 3, 4 }, {}));
	empty.Reset();
	assert(!empty.Matches({ 1, 2, 3, 4 }, {}));

	assert(a_argc == 2);
	using namespace cs::engine::face_transport;
	winrt::com_ptr<ID3D11Device> device;
	winrt::com_ptr<ID3D11DeviceContext> context;
	assert(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
		D3D11_SDK_VERSION, device.put(), nullptr, context.put())));

	const auto albedo = CreateColor(device.get());
	const auto normal = CreateColor(device.get());
	const auto material = CreateColor(device.get());
	const auto auxiliary = CreateColor(device.get());
	const auto payload = CreateColor(device.get());
	const auto unrelated = CreateColor(device.get());

	D3D11_TEXTURE2D_DESC depthDesc{};
	depthDesc.Width = kExtent;
	depthDesc.Height = kExtent;
	depthDesc.MipLevels = 1;
	depthDesc.ArraySize = 1;
	depthDesc.Format = DXGI_FORMAT_R24G8_TYPELESS;
	depthDesc.SampleDesc.Count = 1;
	depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
	winrt::com_ptr<ID3D11Texture2D> depth;
	assert(SUCCEEDED(device->CreateTexture2D(&depthDesc, nullptr, depth.put())));
	D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
	winrt::com_ptr<ID3D11DepthStencilView> dsv;
	assert(SUCCEEDED(device->CreateDepthStencilView(depth.get(), &dsvDesc, dsv.put())));
	D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = 1;
	winrt::com_ptr<ID3D11ShaderResourceView> depthSrv;
	assert(SUCCEEDED(device->CreateShaderResourceView(depth.get(), &srvDesc, depthSrv.put())));

	D3D11_BUFFER_DESC cbDesc{};
	cbDesc.ByteWidth = 256;
	cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	winrt::com_ptr<ID3D11Buffer> cb;
	assert(SUCCEEDED(device->CreateBuffer(&cbDesc, nullptr, cb.put())));
	auto* bound = cb.get();
	context->PSSetConstantBuffers(12, 1, &bound);

	D3D11_BUFFER_DESC shadowDesc{};
	shadowDesc.ByteWidth = sizeof(IndependentShadowConstants);
	shadowDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	winrt::com_ptr<ID3D11Buffer> shadowConstants;
	assert(SUCCEEDED(device->CreateBuffer(&shadowDesc, nullptr, shadowConstants.put())));
	context->PSSetConstantBuffers(8, 1, &bound);
	auto* previousResource = unrelated.srv.get();
	context->PSSetShaderResources(66, 1, &previousResource);
	context->PSSetShaderResources(68, 1, &previousResource);
	for (const bool admitted : { false, true }) {
		{
			ScopedIndependentShadowBindings scope(context.get(), shadowConstants.get(), payload.srv.get(), normal.srv.get(), admitted);
			assert(scope.GetStatus() == (admitted ? ScopedIndependentShadowBindings::Status::kBound : ScopedIndependentShadowBindings::Status::kDisabled));
			winrt::com_ptr<ID3D11Buffer> current;
			winrt::com_ptr<ID3D11ShaderResourceView> currentPayload;
			winrt::com_ptr<ID3D11ShaderResourceView> currentMatrix;
			context->PSGetConstantBuffers(8, 1, current.put());
			context->PSGetShaderResources(66, 1, currentPayload.put());
			context->PSGetShaderResources(68, 1, currentMatrix.put());
			assert(current.get() == shadowConstants.get());
			assert(currentPayload.get() == (admitted ? payload.srv.get() : nullptr));
			assert(currentMatrix.get() == (admitted ? normal.srv.get() : nullptr));
		}
		winrt::com_ptr<ID3D11Buffer> restored;
		winrt::com_ptr<ID3D11ShaderResourceView> restoredPayload;
		winrt::com_ptr<ID3D11ShaderResourceView> restoredMatrix;
		context->PSGetConstantBuffers(8, 1, restored.put());
		context->PSGetShaderResources(66, 1, restoredPayload.put());
		context->PSGetShaderResources(68, 1, restoredMatrix.put());
		assert(restored.get() == cb.get() && restoredPayload.get() == previousResource && restoredMatrix.get() == previousResource);
	}
	{
		winrt::com_ptr<ID3D11DeviceContext1> context1;
		assert(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(context1.put()))));
		D3D11_BUFFER_DESC rangedDesc = cbDesc;
		rangedDesc.ByteWidth = 512;
		winrt::com_ptr<ID3D11Buffer> ranged;
		assert(SUCCEEDED(device->CreateBuffer(&rangedDesc, nullptr, ranged.put())));
		auto* rangedPtr = ranged.get();
		const UINT first = 16, count = 16;
		context1->PSSetConstantBuffers1(8, 1, &rangedPtr, &first, &count);
		{
			ScopedIndependentShadowBindings refused(context.get(), shadowConstants.get(), nullptr, normal.srv.get(), true);
			assert(refused.GetStatus() == ScopedIndependentShadowBindings::Status::kFailed);
		}
		UINT restoredFirst = 0, restoredCount = 0;
		winrt::com_ptr<ID3D11Buffer> restored;
		context1->PSGetConstantBuffers1(8, 1, restored.put(), &restoredFirst, &restoredCount);
		assert(restored.get() == ranged.get() && restoredFirst == first && restoredCount == count);
		context->PSSetConstantBuffers(8, 1, &bound);
	}
	ID3D11ShaderResourceView* clearShadowSrv = nullptr;
	context->PSSetShaderResources(66, 1, &clearShadowSrv);
	context->PSSetShaderResources(68, 1, &clearShadowSrv);

	const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(kExtent), static_cast<float>(kExtent), 0, 1 };
	context->RSSetViewports(1, &vp);
	const std::array<ID3D11RenderTargetView*, 2> accumulation{ albedo.rtv.get(), normal.rtv.get() };
	context->OMSetRenderTargets(static_cast<UINT>(accumulation.size()), accumulation.data(), nullptr);
	const auto firstTargets = ReadAccumulationTargets(context.get(), kExtent, kExtent);
	const AccumulationPublication key{ 1, 2, 3, 4 };
	AccumulationWitness witness;
	witness.Observe(key, firstTargets);
	assert(witness.Matches(key, firstTargets));
	witness.Observe(key, firstTargets);
	assert(witness.Matches(key, firstTargets));
	assert(!witness.Matches({ 2, 2, 3, 4 }, firstTargets));
	assert(!witness.Matches({ 1, 3, 3, 4 }, firstTargets));
	assert(!witness.Matches({ 1, 2, 4, 4 }, firstTargets));
	assert(!witness.Matches({ 1, 2, 3, 5 }, firstTargets));
	const std::array<ID3D11RenderTargetView*, 2> otherAccumulation{ albedo.rtv.get(), unrelated.rtv.get() };
	context->OMSetRenderTargets(static_cast<UINT>(otherAccumulation.size()), otherAccumulation.data(), nullptr);
	const auto otherTargets = ReadAccumulationTargets(context.get(), kExtent, kExtent);
	assert(!witness.Matches(key, otherTargets));
	witness.Observe(key, otherTargets);
	assert(!witness.Matches(key, firstTargets));
	witness.Reset();
	witness.Observe(key, firstTargets);
	auto offset = vp;
	offset.TopLeftX = 1.0f;
	context->RSSetViewports(1, &offset);
	context->OMSetRenderTargets(static_cast<UINT>(accumulation.size()), accumulation.data(), nullptr);
	assert(!witness.Matches(key, ReadAccumulationTargets(context.get(), kExtent, kExtent)));
	context->RSSetViewports(1, &vp);
	const std::array<ID3D11RenderTargetView*, 7> outputs{ albedo.rtv.get(), normal.rtv.get(), material.rtv.get(), auxiliary.rtv.get(), nullptr, nullptr, payload.rtv.get() };
	context->OMSetRenderTargets(static_cast<UINT>(outputs.size()), outputs.data(), dsv.get());
	const auto producer = ReadProducerWitness(context.get(), kExtent, kExtent, 3);
	assert(producer.Valid());
	const auto writerScope = ReadWriterScope(context.get(), producer, payload.rtv.get(), kExtent, kExtent);
	assert(writerScope.producerKnown && writerScope.identitiesComplete);
	assert(writerScope.boundRTVs == 0x4f && writerScope.overlappingRTVs == 0x4f);
	assert(writerScope.depthBound && writerScope.depthOverlap && writerScope.payloadBound);
	assert(writerScope.target0IsAlbedo && writerScope.exactDepth && writerScope.exactPayloadSlot6);
	auto swappedOutputs = outputs;
	std::swap(swappedOutputs[0], swappedOutputs[1]);
	context->OMSetRenderTargets(static_cast<UINT>(swappedOutputs.size()), swappedOutputs.data(), dsv.get());
	const auto swappedScope = ReadWriterScope(context.get(), producer, payload.rtv.get(), kExtent, kExtent);
	assert(swappedScope.overlappingRTVs == writerScope.overlappingRTVs && !swappedScope.target0IsAlbedo);
	assert(swappedScope.exactDepth && swappedScope.exactPayloadSlot6);
	auto movedPayloadOutputs = outputs;
	std::swap(movedPayloadOutputs[5], movedPayloadOutputs[6]);
	context->OMSetRenderTargets(static_cast<UINT>(movedPayloadOutputs.size()), movedPayloadOutputs.data(), dsv.get());
	const auto movedPayloadScope = ReadWriterScope(context.get(), producer, payload.rtv.get(), kExtent, kExtent);
	assert(movedPayloadScope.payloadBound && !movedPayloadScope.exactPayloadSlot6);
	context->OMSetRenderTargets(static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
	const auto noDepthScope = ReadWriterScope(context.get(), producer, payload.rtv.get(), kExtent, kExtent);
	assert(!noDepthScope.exactDepth && noDepthScope.target0IsAlbedo);
	context->OMSetRenderTargets(static_cast<UINT>(outputs.size()), outputs.data(), dsv.get());
	const auto wrongExtentScope = ReadWriterScope(context.get(), producer, payload.rtv.get(), kExtent + 1, kExtent);
	assert(wrongExtentScope.overlappingRTVs == writerScope.overlappingRTVs);
	assert(!wrongExtentScope.target0IsAlbedo && !wrongExtentScope.exactDepth && !wrongExtentScope.exactPayloadSlot6);
	auto aliasedProducer = producer;
	aliasedProducer.resources[1] = producer.resources[0];
	const auto aliasScope = ReadWriterScope(context.get(), aliasedProducer, payload.rtv.get(), kExtent, kExtent);
	assert(aliasScope.producerKnown && !aliasScope.target0IsAlbedo && !aliasScope.exactDepth && !aliasScope.exactPayloadSlot6);
	const auto defaultOM = ReadWriterOMState(context.get(), nullptr);
	assert(!defaultOM.pixelMatches && !defaultOM.independentBlend && defaultOM.writeMasks == 0xFFFFFFFFu);
	assert(defaultOM.blendSlots == 0 && defaultOM.logicSlots == 0 && defaultOM.depthWriteEnabled);
	D3D11_BLEND_DESC blendDesc{};
	blendDesc.IndependentBlendEnable = TRUE;
	for (auto& target : blendDesc.RenderTarget) {
		target.SrcBlend = D3D11_BLEND_ONE;
		target.DestBlend = D3D11_BLEND_ONE;
		target.BlendOp = D3D11_BLEND_OP_ADD;
		target.SrcBlendAlpha = D3D11_BLEND_ONE;
		target.DestBlendAlpha = D3D11_BLEND_ZERO;
		target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	}
	blendDesc.RenderTarget[0].BlendEnable = TRUE;
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	blendDesc.RenderTarget[6].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	winrt::com_ptr<ID3D11BlendState> writerBlend;
	assert(SUCCEEDED(device->CreateBlendState(&blendDesc, writerBlend.put())));
	context->OMSetBlendState(writerBlend.get(), nullptr, 1u);
	D3D11_DEPTH_STENCIL_DESC writerDepthDesc{};
	writerDepthDesc.DepthEnable = TRUE;
	writerDepthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	writerDepthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	winrt::com_ptr<ID3D11DepthStencilState> writerDepth;
	assert(SUCCEEDED(device->CreateDepthStencilState(&writerDepthDesc, writerDepth.put())));
	context->OMSetDepthStencilState(writerDepth.get(), 0);
	const auto maskedOM = ReadWriterOMState(context.get(), nullptr);
	assert(maskedOM.independentBlend && maskedOM.writeMasks == 0x0600000Fu);
	assert(maskedOM.blendSlots == 1 && maskedOM.sampleMask == 1);
	assert(maskedOM.depthBound && maskedOM.depthEnabled && !maskedOM.depthWriteEnabled);
	assert(maskedOM.rt0DstBlend == D3D11_BLEND_ONE && maskedOM.depthFunc == D3D11_COMPARISON_LESS_EQUAL);
	context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
	context->OMSetDepthStencilState(nullptr, 0);
	const auto unknownScope = ReadWriterScope(context.get(), {}, payload.rtv.get(), kExtent, kExtent);
	assert(!unknownScope.producerKnown && unknownScope.payloadBound);
	assert(unknownScope.overlappingRTVs == 0 && !unknownScope.depthOverlap);
	assert(!unknownScope.target0IsAlbedo && !unknownScope.exactDepth && !unknownScope.exactPayloadSlot6);

	context->OMSetRenderTargets(0, nullptr, nullptr);
	const std::array<ID3D11ShaderResourceView*, 4> inputs{ albedo.srv.get(), normal.srv.get(), material.srv.get(), depthSrv.get() };
	context->PSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
	auto* rt6 = payload.srv.get();
	context->PSSetShaderResources(66, 1, &rt6);
	const auto consumer = ReadConsumerWitness(context.get(), kExtent, kExtent, 3);
	assert(producer.Matches(consumer));
	assert(!producer.MatchesDirectionalMRT3Candidate(consumer));
	auto* auxInput = auxiliary.srv.get();
	context->PSSetShaderResources(2, 1, &auxInput);
	const auto mappedConsumer = ReadConsumerWitness(context.get(), kExtent, kExtent, 3);
	assert(!producer.Matches(mappedConsumer));
	assert(producer.MatchesDirectionalMRT3Candidate(mappedConsumer));
	assert(producer.MatchesDirectional(mappedConsumer, SelectDirectionalResourceMapping(true, true, false)));
	assert(!producer.MatchesDirectional(consumer, SelectDirectionalResourceMapping(true, true, false)));
	for (const bool og : { false, true }) {
		for (const bool directional : { false, true }) {
			for (const bool shadowOnly : { false, true }) {
				const auto contract = SelectDirectionalResourceMapping(og, directional, shadowOnly);
				assert(producer.MatchesDirectional(mappedConsumer, contract) == (og && directional && !shadowOnly));
			}
		}
	}
	const auto noOutputs = ReadWriterScope(context.get(), producer, payload.rtv.get(), kExtent, kExtent);
	assert(noOutputs.producerKnown && noOutputs.identitiesComplete && noOutputs.boundRTVs == 0);
	assert(!noOutputs.depthBound && !noOutputs.payloadBound);
	assert(!producer.MatchesDirectionalMRT3Candidate(ReadConsumerWitness(context.get(), kExtent, kExtent, 4)));
	auto* unrelatedInput = unrelated.srv.get();
	context->PSSetShaderResources(2, 1, &unrelatedInput);
	assert(!producer.MatchesDirectionalMRT3Candidate(ReadConsumerWitness(context.get(), kExtent, kExtent, 3)));
	ID3D11ShaderResourceView* absentInput = nullptr;
	context->PSSetShaderResources(2, 1, &absentInput);
	assert(!producer.MatchesDirectionalMRT3Candidate(ReadConsumerWitness(context.get(), kExtent, kExtent, 3)));
	auto* materialInput = material.srv.get();
	context->PSSetShaderResources(2, 1, &materialInput);
	assert(!producer.Matches(ReadConsumerWitness(context.get(), kExtent, kExtent, 4)));
	assert(!ReadConsumerWitness(context.get(), kExtent + 1, kExtent, 3).Valid());

	auto* wrong = unrelated.srv.get();
	context->PSSetShaderResources(66, 1, &wrong);
	assert(!producer.Matches(ReadConsumerWitness(context.get(), kExtent, kExtent, 3)));
	context->PSSetShaderResources(66, 1, &rt6);

	auto smaller = vp;
	smaller.Width -= 1;
	context->RSSetViewports(1, &smaller);
	assert(!producer.Matches(ReadConsumerWitness(context.get(), kExtent, kExtent, 3)));
	const std::array<D3D11_VIEWPORT, 2> multiple{ vp, smaller };
	context->RSSetViewports(static_cast<UINT>(multiple.size()), multiple.data());
	const auto multipleMapping = ReadRasterMapping(context.get());
	assert(!multipleMapping.valid && multipleMapping.viewportCount == 2);
	const RasterMapping capturedMain{ .viewport = { 0, 0, 1920, 1080, 0.01f, 1 }, .valid = true };
	auto capturedComposite = capturedMain;
	capturedComposite.viewport.MinDepth = 0;
	assert(!capturedMain.Matches(capturedComposite));
	assert(CompositeRasterMismatch(capturedMain, capturedComposite, 1920, 1080).empty());
	assert(CompositeRasterMismatch(capturedMain, multipleMapping, 1920, 1080) == "invalid_viewport_or_scissor");
	assert(CompositeRasterMismatch(capturedMain, capturedComposite, 1919, 1080) == "texture_extent");
	for (const auto extent : { std::array{ 1280.0f, 720.0f }, std::array{ 960.0f, 540.0f } }) {
		auto scaledMain = capturedMain;
		auto scaledComposite = capturedComposite;
		scaledMain.viewport.Width = scaledComposite.viewport.Width = extent[0];
		scaledMain.viewport.Height = scaledComposite.viewport.Height = extent[1];
		assert(CompositeRasterMismatch(scaledMain, scaledComposite, 1920, 1080).empty());
		assert(CompositeRasterMismatch(scaledMain, scaledComposite, 1600, 900).empty());
		assert(CompositeRasterMismatch(scaledMain, capturedComposite, 1920, 1080) == "viewport_extent");
		assert(CompositeRasterMismatch(scaledMain, scaledComposite, 800, 450) == "texture_extent");
	}
	auto unsafeComposite = capturedComposite;
	unsafeComposite.viewport.TopLeftX = 1;
	assert(CompositeRasterMismatch(capturedMain, unsafeComposite, 1920, 1080) == "viewport_origin");
	unsafeComposite = capturedComposite;
	unsafeComposite.viewport.Height = 1079;
	assert(CompositeRasterMismatch(capturedMain, unsafeComposite, 1920, 1080) == "viewport_extent");
	unsafeComposite = capturedComposite;
	unsafeComposite.scissorEnabled = true;
	unsafeComposite.scissor = { 0, 0, 1920, 1080 };
	assert(CompositeRasterMismatch(capturedMain, unsafeComposite, 1920, 1080) == "scissor_enable");
	auto clippedMain = capturedMain;
	clippedMain.scissorEnabled = true;
	clippedMain.scissor = { 1, 0, 1920, 1080 };
	assert(CompositeRasterMismatch(clippedMain, unsafeComposite, 1920, 1080) == "scissor_rect");
	context->RSSetViewports(1, &vp);

	D3D11_RASTERIZER_DESC rasterDesc{};
	rasterDesc.FillMode = D3D11_FILL_SOLID;
	rasterDesc.CullMode = D3D11_CULL_NONE;
	rasterDesc.DepthClipEnable = TRUE;
	rasterDesc.ScissorEnable = TRUE;
	winrt::com_ptr<ID3D11RasterizerState> raster;
	assert(SUCCEEDED(device->CreateRasterizerState(&rasterDesc, raster.put())));
	context->RSSetState(raster.get());
	const D3D11_RECT scissor{ 0, 0, static_cast<LONG>(kExtent), static_cast<LONG>(kExtent) };
	context->RSSetScissorRects(1, &scissor);
	assert(!producer.Matches(ReadConsumerWitness(context.get(), kExtent, kExtent, 3)));
	context->RSSetState(nullptr);

	// Verify an actual ordered GPU snapshot across mutation of the same
	// native constant buffer. CPU staging readback is test-only.
	std::array<float, 64> original{};
	for (std::size_t i = 0; i < original.size(); ++i)
		original[i] = static_cast<float>(i + 1);
	context->UpdateSubresource(cb.get(), 0, nullptr, original.data(), 0, 0);
	context->VSSetConstantBuffers(12, 1, &bound);
	MatrixSnapshot vertexSnapshot;
	MatrixSnapshot pixelSnapshot;
	assert(vertexSnapshot.Freeze(context.get(), true, 3));
	assert(pixelSnapshot.Freeze(context.get(), false, 3));
	assert(!pixelSnapshot.Freeze(context.get(), false, 3));
	assert(!pixelSnapshot.Get(4));
	assert(!pixelSnapshot.View(4));
	assert(vertexSnapshot.View(3) && pixelSnapshot.View(3));
	D3D11_SHADER_RESOURCE_VIEW_DESC rawView{};
	vertexSnapshot.View(3)->GetDesc(&rawView);
	assert(rawView.Format == DXGI_FORMAT_R32_TYPELESS);
	assert(rawView.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX);
	assert(rawView.BufferEx.Flags == D3D11_BUFFEREX_SRV_FLAG_RAW);
	assert(rawView.BufferEx.NumElements == 64);
	auto* witnessView = vertexSnapshot.View(3);
	context->VSSetShaderResources(68, 1, &witnessView);
	context->PSSetShaderResources(68, 1, &witnessView);
	winrt::com_ptr<ID3D11ShaderResourceView> vsWitness;
	winrt::com_ptr<ID3D11ShaderResourceView> psWitness;
	context->VSGetShaderResources(68, 1, vsWitness.put());
	context->PSGetShaderResources(68, 1, psWitness.put());
	assert(vsWitness.get() == witnessView && psWitness.get() == witnessView);
	auto changed = original;
	changed[0] = -2;
	changed[63] = -64;
	context->UpdateSubresource(cb.get(), 0, nullptr, changed.data(), 0, 0);
	assert(producer.Matches(ReadConsumerWitness(context.get(), kExtent, kExtent, 3)));

	D3D11_BUFFER_DESC stagingDesc{};
	stagingDesc.ByteWidth = cbDesc.ByteWidth;
	stagingDesc.Usage = D3D11_USAGE_STAGING;
	stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	winrt::com_ptr<ID3D11Buffer> staging;
	assert(SUCCEEDED(device->CreateBuffer(&stagingDesc, nullptr, staging.put())));
	const auto checkSnapshot = [&](ID3D11Buffer* a_buffer, const std::array<float, 64>& a_expected) {
		assert(a_buffer);
		context->CopyResource(staging.get(), a_buffer);
		D3D11_MAPPED_SUBRESOURCE mapped{};
		assert(SUCCEEDED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
		const auto* values = static_cast<const float*>(mapped.pData);
		for (std::size_t i = 0; i < a_expected.size(); ++i)
			assert(values[i] == a_expected[i]);
		context->Unmap(staging.get(), 0);
	};
	checkSnapshot(vertexSnapshot.Get(3), original);
	checkSnapshot(pixelSnapshot.Get(3), original);
	checkSnapshot(cb.get(), changed);
	pixelSnapshot.Reset();
	assert(!pixelSnapshot.Get(3));
	assert(!pixelSnapshot.View(3));
	assert(pixelSnapshot.Freeze(context.get(), false, 4));
	checkSnapshot(pixelSnapshot.Get(4), changed);

	// A null b12 never creates a usable snapshot.
	pixelSnapshot.Reset();
	ID3D11Buffer* none = nullptr;
	context->PSSetConstantBuffers(12, 1, &none);
	assert(!pixelSnapshot.Freeze(context.get(), false, 5));
	assert(!pixelSnapshot.Get(5));

	// Execute the production HLSL witness on WARP. The harness uses the
	// same row-major native b12 prefix and the actual snapshot raw SRV.
	const std::filesystem::path shaderPath(a_argv[1]);
	winrt::com_ptr<ID3DBlob> code;
	winrt::com_ptr<ID3DBlob> errors;
	const auto lightPath = shaderPath.parent_path().parent_path() / L"package/Shaders/DFLight.hlsl";
	const D3D_SHADER_MACRO shadowDefines[]{
		{ "OG", "1" }, { "DIRECTIONAL", "1" }, { "SHADOW", "1" }, { "SHADOW_ONLY", "1" },
		{ "DIRSPLITS", "1" }, { "FILTER_PCF9", "1" }, { "BSDFLIGHT_PS_SHADOW_ONLY", "1" },
		{ "FACE_SDF_INDEPENDENT_CASCADE_EXPERIMENT", "1" }, { nullptr, nullptr }
	};
	winrt::com_ptr<ID3DBlob> shadowCode;
	winrt::com_ptr<ID3DBlob> shadowErrors;
	const auto shadowCompile = D3DCompileFromFile(lightPath.c_str(), shadowDefines, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", "ps_5_0", 0, 0, shadowCode.put(), shadowErrors.put());
	if (FAILED(shadowCompile) && shadowErrors)
		std::fprintf(stderr, "%s\n", static_cast<const char*>(shadowErrors->GetBufferPointer()));
	assert(SUCCEEDED(shadowCompile));
	winrt::com_ptr<ID3D11ShaderReflection> reflection;
	assert(SUCCEEDED(D3DReflect(shadowCode->GetBufferPointer(), shadowCode->GetBufferSize(), __uuidof(ID3D11ShaderReflection), reflection.put_void())));
	for (const auto& [name, slot] : std::array<std::pair<const char*, UINT>, 3>{ { { "FaceSdfConsumer", 8 }, { "ParallaxShadowTexture", 66 }, { "FaceSdfViewSnapshot", 68 } } }) {
		D3D11_SHADER_INPUT_BIND_DESC binding{};
		assert(SUCCEEDED(reflection->GetResourceBindingDescByName(name, &binding)) && binding.BindPoint == slot);
	}
	D3D11_SHADER_BUFFER_DESC shadowBuffer{};
	assert(SUCCEEDED(reflection->GetConstantBufferByName("FaceSdfConsumer")->GetDesc(&shadowBuffer)));
	assert(shadowBuffer.Size == sizeof(IndependentShadowConstants));
	const auto compile = D3DCompileFromFile(shaderPath.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", 0, 0, code.put(), errors.put());
	if (FAILED(compile) && errors)
		std::fprintf(stderr, "%s\n", static_cast<const char*>(errors->GetBufferPointer()));
	assert(SUCCEEDED(compile));
	winrt::com_ptr<ID3D11ComputeShader> compareShader;
	assert(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, compareShader.put())));

	D3D11_BUFFER_DESC resultDesc{};
	resultDesc.ByteWidth = sizeof(UINT);
	resultDesc.Usage = D3D11_USAGE_DEFAULT;
	resultDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	winrt::com_ptr<ID3D11Buffer> resultBuffer;
	assert(SUCCEEDED(device->CreateBuffer(&resultDesc, nullptr, resultBuffer.put())));
	D3D11_UNORDERED_ACCESS_VIEW_DESC resultViewDesc{};
	resultViewDesc.Format = DXGI_FORMAT_R32_UINT;
	resultViewDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	resultViewDesc.Buffer.NumElements = 1;
	winrt::com_ptr<ID3D11UnorderedAccessView> resultView;
	assert(SUCCEEDED(device->CreateUnorderedAccessView(resultBuffer.get(), &resultViewDesc, resultView.put())));
	resultDesc.Usage = D3D11_USAGE_STAGING;
	resultDesc.BindFlags = 0;
	resultDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	winrt::com_ptr<ID3D11Buffer> readback;
	assert(SUCCEEDED(device->CreateBuffer(&resultDesc, nullptr, readback.put())));

	context->CSSetShader(compareShader.get(), nullptr, 0);
	context->CSSetConstantBuffers(12, 1, &bound);
	const auto compare = [&](const std::array<float, 64>& a_values, ID3D11ShaderResourceView* a_snapshot, UINT a_expected) {
		context->UpdateSubresource(cb.get(), 0, nullptr, a_values.data(), 0, 0);
		context->CSSetShaderResources(68, 1, &a_snapshot);
		auto* output = resultView.get();
		context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
		context->Dispatch(1, 1, 1);
		output = nullptr;
		context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
		context->CopyResource(readback.get(), resultBuffer.get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		assert(SUCCEEDED(context->Map(readback.get(), 0, D3D11_MAP_READ, 0, &mapped)));
		const auto actual = *static_cast<const UINT*>(mapped.pData);
		context->Unmap(readback.get(), 0);
		assert(actual == a_expected);
	};
	compare(original, vertexSnapshot.View(3), 1);
	for (const auto index : { 0, 16, 32 }) {
		auto different = original;
		different[index] = -1;
		compare(different, vertexSnapshot.View(3), 0);
	}
	auto outsidePrefix = original;
	outsidePrefix[63] = -64;
	compare(outsidePrefix, vertexSnapshot.View(3), 1);
	auto nonFinite = original;
	nonFinite[0] = std::numeric_limits<float>::quiet_NaN();
	compare(nonFinite, vertexSnapshot.View(3), 0);
	compare(original, nullptr, 0);
	compare(original, vertexSnapshot.View(4), 0);
	const auto compileDrawStage = [&](const char* a_entry, const char* a_profile) {
		winrt::com_ptr<ID3DBlob> bytecode;
		winrt::com_ptr<ID3DBlob> messages;
		const auto hr = D3DCompileFromFile(shaderPath.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
			a_entry, a_profile, 0, 0, bytecode.put(), messages.put());
		if (FAILED(hr) && messages)
			std::fprintf(stderr, "%s\n", static_cast<const char*>(messages->GetBufferPointer()));
		assert(SUCCEEDED(hr));
		return bytecode;
	};
	const auto vsCode = compileDrawStage("ShadowTestVS", "vs_5_0");
	const auto psCode = compileDrawStage("ShadowTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11VertexShader> vs;
	winrt::com_ptr<ID3D11PixelShader> ps;
	assert(SUCCEEDED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, vs.put())));
	assert(SUCCEEDED(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, ps.put())));
	context->ClearState();
	D3D11_TEXTURE2D_DESC td{};
	td.Width = td.Height = td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
	td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	td.BindFlags = D3D11_BIND_RENDER_TARGET;
	winrt::com_ptr<ID3D11Texture2D> target;
	assert(SUCCEEDED(device->CreateTexture2D(&td, nullptr, target.put())));
	winrt::com_ptr<ID3D11RenderTargetView> targetView;
	assert(SUCCEEDED(device->CreateRenderTargetView(target.get(), nullptr, targetView.put())));
	td.BindFlags = 0;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	winrt::com_ptr<ID3D11Texture2D> pixels;
	assert(SUCCEEDED(device->CreateTexture2D(&td, nullptr, pixels.put())));
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.CPUAccessFlags = 0;
	const auto createMarker = [&](float a_marker) {
		const std::array<float, 4> rgba{ 0, 0, a_marker, 0 };
		const D3D11_SUBRESOURCE_DATA data{ rgba.data(), sizeof(rgba), 0 };
		winrt::com_ptr<ID3D11Texture2D> tex;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
		assert(SUCCEEDED(device->CreateTexture2D(&td, &data, tex.put())));
		assert(SUCCEEDED(device->CreateShaderResourceView(tex.get(), nullptr, srv.put())));
		return srv;
	};
	const auto face = createMarker(1);
	const auto nonFace = createMarker(0);
	const D3D11_VIEWPORT onePixel{ 0, 0, 1, 1, 0, 1 };
	context->RSSetViewports(1, &onePixel);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(vs.get(), nullptr, 0);
	context->PSSetShader(ps.get(), nullptr, 0);
	context->PSSetConstantBuffers(12, 1, &bound);
	const std::array<float, 4> native{ 0.25f, 0.5f, 0.75f, 0.375f };
	const std::array<float, 4> bypassed{ 1, 1, 1, 0.375f };
	const auto draw = [&](const auto& a_expected, bool a_approximate = false) {
		auto* rtv = targetView.get();
		const float sentinel[4]{ -1, -1, -1, -1 };
		context->ClearRenderTargetView(rtv, sentinel);
		context->OMSetRenderTargets(1, &rtv, nullptr);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(pixels.get(), target.get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		assert(SUCCEEDED(context->Map(pixels.get(), 0, D3D11_MAP_READ, 0, &mapped)));
		assert(std::equal(a_expected.begin(), a_expected.end(), static_cast<const float*>(mapped.pData), [a_approximate](float a, float b) {
			return a_approximate ? std::abs(a - b) < 1e-6f : a == b;
		}));
		context->Unmap(pixels.get(), 0);
	};
	context->UpdateSubresource(cb.get(), 0, nullptr, original.data(), 0, 0);
	const auto run = [&](ID3D11ShaderResourceView* a_marker, ID3D11ShaderResourceView* a_matrix, bool a_requested, const auto& a_expected) {
		ScopedIndependentShadowBindings scope(context.get(), shadowConstants.get(), a_marker, a_matrix, a_requested);
		draw(a_expected);
	};
	run(face.get(), vertexSnapshot.View(3), true, bypassed);
	run(nonFace.get(), vertexSnapshot.View(3), true, native);
	run(face.get(), vertexSnapshot.View(3), false, native);
	run(face.get(), nullptr, true, native);
	run(face.get(), vertexSnapshot.View(4), true, native);
	{
		ScopedIndependentShadowBindings outer(context.get(), shadowConstants.get(), face.get(), vertexSnapshot.View(3), true);
		ScopedIndependentShadowBindings inner(context.get(), shadowConstants.get(), face.get(), vertexSnapshot.View(3), true);
		assert(inner.GetStatus() == ScopedIndependentShadowBindings::Status::kFailed);
		draw(bypassed);
	}
	auto* reused = shadowConstants.get();
	auto* marker = face.get();
	auto* matrix = vertexSnapshot.View(3);
	context->PSSetConstantBuffers(8, 1, &reused);
	context->PSSetShaderResources(66, 1, &marker);
	context->PSSetShaderResources(68, 1, &matrix);
	draw(native);
	const IndependentShadowConstants wrongAbi{ 1, 1, 1, 0 };
	context->UpdateSubresource(reused, 0, nullptr, &wrongAbi, 0, 0);
	draw(native);
	auto producerViewport = onePixel;
	producerViewport.MinDepth = 0.01f;
	context->RSSetViewports(1, &producerViewport);
	const auto ambientProducerRaster = ReadRasterMapping(context.get());
	context->RSSetViewports(1, &onePixel);
	const auto ambientCompositeRaster = ReadRasterMapping(context.get());
	assert(!ambientProducerRaster.Matches(ambientCompositeRaster));
	assert(CompositeRasterMismatch(ambientProducerRaster, ambientCompositeRaster, 1, 1).empty());
	assert(ShaderResourceIdentity(face.get(), 1, 1).get() != ShaderResourceIdentity(nonFace.get(), 1, 1).get());
	assert(!ShaderResourceIdentity(face.get(), 2, 1));

	const auto ambientCode = compileDrawStage("AmbientTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> ambientPs;
	assert(SUCCEEDED(device->CreatePixelShader(ambientCode->GetBufferPointer(), ambientCode->GetBufferSize(), nullptr, ambientPs.put())));
	context->PSSetShader(ambientPs.get(), nullptr, 0);
	struct AmbientConstants
	{
		std::array<float, 4> values;
		UINT valid, abi, width, height;
		std::array<UINT, 4> activeExtent;
	};
	static_assert(sizeof(AmbientConstants) == 48);
	shadowDesc.ByteWidth = sizeof(AmbientConstants);
	winrt::com_ptr<ID3D11Buffer> ambientConstants;
	assert(SUCCEEDED(device->CreateBuffer(&shadowDesc, nullptr, ambientConstants.put())));
	shadowDesc.ByteWidth = 32;
	winrt::com_ptr<ID3D11Buffer> ssgiEnabled;
	assert(SUCCEEDED(device->CreateBuffer(&shadowDesc, nullptr, ssgiEnabled.put())));
	auto* ambientBuffer = ambientConstants.get();
	auto* ssgiBuffer = ssgiEnabled.get();
	context->PSSetConstantBuffers(8, 1, &ambientBuffer);
	context->PSSetConstantBuffers(10, 1, &ssgiBuffer);
	const auto ambientDraw = [&](AmbientConstants a_constants, ID3D11ShaderResourceView* a_face,
								 ID3D11ShaderResourceView* a_matrix, UINT a_ssgi, const auto& a_expected, float a_inverseWidth = 1.0f, float a_inverseHeight = 1.0f, float a_pixelOffset = 0.0f, float a_material = 0.0f, bool a_approximate = false) {
		const std::array<UINT, 8> enabled{ a_ssgi, std::bit_cast<UINT>(a_inverseWidth), std::bit_cast<UINT>(a_inverseHeight), std::bit_cast<UINT>(a_pixelOffset), std::bit_cast<UINT>(a_material) };
		context->UpdateSubresource(ssgiBuffer, 0, nullptr, enabled.data(), 0, 0);
		context->UpdateSubresource(ambientBuffer, 0, nullptr, &a_constants, 0, 0);
		context->PSSetShaderResources(66, 1, &a_face);
		context->PSSetShaderResources(68, 1, &a_matrix);
		draw(a_expected, a_approximate);
	};
	const AmbientConstants adjusted{ { 0.5f, 1, 1, 1 }, 1, 0x46414332u, 1, 1, { 1, 1, 0, 0 } };
	const std::array<float, 4> halfAmbient{ 0.125f, 0.25f, 0.375f, 0.375f };
	ambientDraw(adjusted, face.get(), vertexSnapshot.View(3), 1, halfAmbient);
	constexpr float skin = 5.0f / 255.0f;
	ambientDraw(adjusted, face.get(), vertexSnapshot.View(3), 1, halfAmbient, 1, 1, 0, skin);
	ambientDraw(adjusted, nonFace.get(), vertexSnapshot.View(3), 1, native, 1, 1, 0, skin);
	ambientDraw(adjusted, face.get(), vertexSnapshot.View(3), 1, native, 1, 1, 0, 1.0f / 255.0f);
	ambientDraw(adjusted, nonFace.get(), vertexSnapshot.View(3), 1, native);
	ambientDraw(adjusted, face.get(), vertexSnapshot.View(4), 1, native);
	ambientDraw(adjusted, nullptr, vertexSnapshot.View(3), 1, native);
	ambientDraw(adjusted, face.get(), vertexSnapshot.View(3), 0, native);
	ambientDraw(adjusted, face.get(), vertexSnapshot.View(3), 1, native, 0.5f);
	auto blocked = adjusted;
	blocked.valid = 0;
	ambientDraw(blocked, face.get(), vertexSnapshot.View(3), 1, native);
	blocked = adjusted;
	blocked.values[0] = 1.0f;
	ambientDraw(blocked, face.get(), vertexSnapshot.View(3), 1, native, 1, 1, 0, skin);
	ambientDraw(blocked, face.get(), vertexSnapshot.View(3), 1, native);
	const auto skinAmbientCode = compileDrawStage("SkinAmbientPrototypePS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> skinAmbientPs;
	assert(SUCCEEDED(device->CreatePixelShader(skinAmbientCode->GetBufferPointer(), skinAmbientCode->GetBufferSize(), nullptr, skinAmbientPs.put())));
	context->PSSetShader(skinAmbientPs.get(), nullptr, 0);
	const std::array<float, 4> unchangedLighting{ 0.25f, 0.5f, 0.75f, 0.375f };
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.1875f, 0.3125f, 0.5625f, 0.375f }, 0.5f, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.125f, 0.25f, 0.375f, 0.375f }, 0, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 0.5f, 1, 0, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 0.5f, 1, 1, skin);
	context->PSSetShader(ambientPs.get(), nullptr, 0);

	const auto hairCode = compileDrawStage("HairRampPrototypePS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> hairPs;
	assert(SUCCEEDED(device->CreatePixelShader(hairCode->GetBufferPointer(), hairCode->GetBufferSize(), nullptr, hairPs.put())));
	context->PSSetShader(hairPs.get(), nullptr, 0);
	constexpr float hairClass = 1.0f / 255.0f;
	ambientDraw(adjusted, nullptr, nullptr, 0, unchangedLighting, 0.25f, 1, 0, hairClass);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 0.25f, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.125f, 0.375f, 0.75f, 0.375f }, 0.25f, 1, 0, hairClass);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 0.75f, 1, 0, hairClass);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.0f, 0.0f, 0.0f, 0.375f }, 0.25f, 0, 0, hairClass);
	context->PSSetShader(ambientPs.get(), nullptr, 0);

	const auto eyeLightingCode = compileDrawStage("EyeDirectControlsTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> eyeLightingPs;
	assert(SUCCEEDED(device->CreatePixelShader(eyeLightingCode->GetBufferPointer(), eyeLightingCode->GetBufferSize(), nullptr, eyeLightingPs.put())));
	context->PSSetShader(eyeLightingPs.get(), nullptr, 0);
	constexpr UINT eyeLightingAbi = 0x454C5432u;
	constexpr float nativeEyeClass = 254.0f / 255.0f;
	constexpr std::array neutralEyeLighting{ 1.0f, 0.25f, 0.125f, 0.375f };
	ambientDraw(adjusted, nullptr, nullptr, 0, neutralEyeLighting, 0, 4, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 1, 1, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 0.0f, 0.25f, 0.0f, 0.375f }, 0, 1, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 2.0f, 1.0f, 0.25f, 0.375f }, 2, 4, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 1.0f, 0.0625f, 0.125f, 0.375f }, 1, 0.25f, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 4, 0, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 4, 0, 253.0f / 255.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 4, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 3, 1, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 0, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, std::numeric_limits<float>::quiet_NaN(), 1, 0, nativeEyeClass);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 1, std::numeric_limits<float>::infinity(), 0, nativeEyeClass);

	// The test-only boolean represents an independently qualified pixel identity.
	// No production source of this identity is installed.
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 1, 1, 1, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 0.0f, 0.25f, 0.0f, 0.375f }, 0, 1, 1, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 2.0f, 1.0f, 0.25f, 0.375f }, 2, 4, 1, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 1.0f, 0.0625f, 0.125f, 0.375f }, 1, 0.25f, 1, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, 0, neutralEyeLighting, 0, 4, 1, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 4, 1, skin);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 4, 1, 253.0f / 255.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 3, 1, 1, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, neutralEyeLighting, 0, 0, 1, 1.0f);

	const auto eyeReflectionCode = compileDrawStage("EyeReflectionEncodedTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> eyeReflectionPs;
	assert(SUCCEEDED(device->CreatePixelShader(eyeReflectionCode->GetBufferPointer(), eyeReflectionCode->GetBufferSize(), nullptr, eyeReflectionPs.put())));
	context->PSSetShader(eyeReflectionPs.get(), nullptr, 0);
	constexpr std::array nativeReflection{ 0.25f, 3.125f, 0.5f, 0.375f };
	ambientDraw(adjusted, nullptr, nullptr, 0, nativeReflection, 0);
	ambientDraw(adjusted, nullptr, nullptr, 0x454C5431u, nativeReflection, 0);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, nativeReflection, 1);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 0.0f, 0.0f, 0.5f, 0.375f }, 0);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, std::array{ 0.125f, 0.78125f, 0.5f, 0.375f }, 0.25f);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, nativeReflection, 2);
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, nativeReflection, std::numeric_limits<float>::quiet_NaN());
	ambientDraw(adjusted, nullptr, nullptr, eyeLightingAbi, nativeReflection, std::numeric_limits<float>::infinity());

	const auto materialResponseCode = compileDrawStage("EyeMaterialResponseTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> materialResponsePs;
	assert(SUCCEEDED(device->CreatePixelShader(materialResponseCode->GetBufferPointer(), materialResponseCode->GetBufferSize(), nullptr, materialResponsePs.put())));
	context->PSSetShader(materialResponsePs.get(), nullptr, 0);
	constexpr UINT materialResponseAbi = 0x454D5231u;
	constexpr std::array neutralResponse{ 0.5f, 0.25f, 0.125f, 0.5f };
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, neutralResponse, 1, 1, 0);
	ambientDraw(adjusted, nullptr, nullptr, 0, neutralResponse, 0, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, std::array{ 0.25f, 0.25f, 0.125f, 0.5f }, 0.5f, 1, 0);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, std::array{ 0.5f, 0.0625f, 0.125f, 0.5f }, 1, 0.25f, 0);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, std::array{ 0.0f, 0.0f, 0.75f, 0.5f }, 0, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, std::array{ 0.5f, 0.25f, 0.375f, 0.5f }, 1, 1, 0.5f);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, neutralResponse, -1, 0, -1);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, neutralResponse, 1, 2, 2);
	ambientDraw(adjusted, nullptr, nullptr, materialResponseAbi, neutralResponse, std::numeric_limits<float>::quiet_NaN(), 1, std::numeric_limits<float>::infinity());

	const auto environmentDebugCode = compileDrawStage("EnvironmentDebugTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> environmentDebugPs;
	assert(SUCCEEDED(device->CreatePixelShader(environmentDebugCode->GetBufferPointer(), environmentDebugCode->GetBufferSize(), nullptr, environmentDebugPs.put())));
	context->PSSetShader(environmentDebugPs.get(), nullptr, 0);
	constexpr std::array authoredDebug{ 0.0f, 1.0f, 0.0f, 0.375f };
	constexpr std::array liveDebug{ 0.0f, 0.0f, 1.0f, 0.375f };
	constexpr std::array noSampleDebug{ 0.0f, 0.0f, 0.0f, 0.375f };
	ambientDraw(adjusted, nullptr, nullptr, 7, authoredDebug, 1, 1, 0, 254.0f / 255.0f);
	ambientDraw(adjusted, nullptr, nullptr, 7, std::array{ 0.25f, 0.25f, 0.25f, 0.375f }, 1, 1, 0, 1.0f);
	ambientDraw(adjusted, nullptr, nullptr, 7, std::array{ 1.0f, 1.0f, 0.0f, 0.375f }, 1, 1, 0, 253.0f / 255.0f);
	ambientDraw(adjusted, nullptr, nullptr, 7, liveDebug, 1, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 8, noSampleDebug, 0, 0);
	ambientDraw(adjusted, nullptr, nullptr, 8, noSampleDebug, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, 8, authoredDebug, 1, 0);
	ambientDraw(adjusted, nullptr, nullptr, 8, liveDebug, 1, 1);

	const auto colorCode = compileDrawStage("CharacterColorTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> colorPs;
	assert(SUCCEEDED(device->CreatePixelShader(colorCode->GetBufferPointer(), colorCode->GetBufferSize(), nullptr, colorPs.put())));
	context->PSSetShader(colorPs.get(), nullptr, 0);
	constexpr std::array baseColor{ 0.25f, 0.5f, 0.21404114f, 0.375f };
	ambientDraw(adjusted, nullptr, nullptr, 0, baseColor);
	ambientDraw(adjusted, nullptr, nullptr, 1, baseColor, 0);
	ambientDraw(adjusted, nullptr, nullptr, 2, std::array{ 0.5f, 1.0f, 0.42808228f, 0.375f });
	ambientDraw(adjusted, nullptr, nullptr, 3, std::array{ 0.0625f, 0.25f, 0.10702057f, 0.375f });
	const float luma = baseColor[0] * 0.2126f + baseColor[1] * 0.7152f + baseColor[2] * 0.0722f;
	ambientDraw(adjusted, nullptr, nullptr, 4, std::array{ luma, luma, luma, 0.375f }, 1, 1, 0, 0, true);

	ambientDraw(adjusted, nullptr, nullptr, 6, baseColor, 1, 1, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, 6, std::array{ 0.5f, 1.0f, 0.42808228f, 0.375f }, 2, 1, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, 6, std::array{ luma, luma, luma, 0.375f }, 1, 0, 0, 1, true);
	ambientDraw(adjusted, nullptr, nullptr, 6, std::array{ 0.125f, 0.5f, 0.21404114f, 0.375f }, 1, 1, 0, 0.5f);
	ambientDraw(adjusted, nullptr, nullptr, 6, baseColor, 3, 1, 0, 1);

	ambientDraw(adjusted, nullptr, nullptr, 7, baseColor, 1, 1, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, 7, std::array{ 0.125f, 0.5f, 0.21404114f, 0.375f }, 1, 1, 0, 0.5f);
	ambientDraw(adjusted, nullptr, nullptr, 7, baseColor, 3, 1, 0, 0.5f);
	ambientDraw(adjusted, nullptr, nullptr, 8, baseColor, 2, 0, 0, 0.5f);
	D3D11_TEXTURE2D_DESC lutDesc{ 1024, 32, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, { 1, 0 },
		D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
	std::vector<UINT> lutPixels(1024 * 32);
	for (UINT y = 0; y < 32; ++y)
		for (UINT x = 0; x < 1024; ++x)
			lutPixels[y * 1024 + x] = 0xff008000u | (x / 32 >= 16 ? 0xffu : 0u);
	const D3D11_SUBRESOURCE_DATA lutData{ lutPixels.data(), 1024 * sizeof(UINT), 0 };
	winrt::com_ptr<ID3D11Texture2D> lutTexture;
	winrt::com_ptr<ID3D11ShaderResourceView> lutView;
	assert(SUCCEEDED(device->CreateTexture2D(&lutDesc, &lutData, lutTexture.put())));
	assert(SUCCEEDED(device->CreateShaderResourceView(lutTexture.get(), nullptr, lutView.put())));
	D3D11_SAMPLER_DESC lutSamplerDesc{};
	lutSamplerDesc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	lutSamplerDesc.AddressU = lutSamplerDesc.AddressV = lutSamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	lutSamplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
	lutSamplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
	winrt::com_ptr<ID3D11SamplerState> lutSampler;
	assert(SUCCEEDED(device->CreateSamplerState(&lutSamplerDesc, lutSampler.put())));
	auto* boundLut = lutView.get();
	auto* boundLutSampler = lutSampler.get();
	context->PSSetShaderResources(74, 1, &boundLut);
	context->PSSetSamplers(7, 1, &boundLutSampler);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.5f, 0.2158605f, 0.0f, 0.375f }, 1, 1, 0, 0, true);
	const auto matcapDesc = D3D11_TEXTURE2D_DESC{ 2, 2, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 },
		D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
	const std::array<UINT, 4> matcapTexels{ 0xff000000u, 0xff0000ffu, 0xff00ff00u, 0xff00ffffu };
	const D3D11_SUBRESOURCE_DATA matcapData{ matcapTexels.data(), 8, 0 };
	winrt::com_ptr<ID3D11Texture2D> matcapTexture;
	winrt::com_ptr<ID3D11ShaderResourceView> matcapView;
	assert(SUCCEEDED(device->CreateTexture2D(&matcapDesc, &matcapData, matcapTexture.put())));
	assert(SUCCEEDED(device->CreateShaderResourceView(matcapTexture.get(), nullptr, matcapView.put())));
	auto* matcap = matcapView.get();
	context->PSSetShaderResources(74, 1, &matcap);
	ambientDraw(adjusted, nullptr, nullptr, 9, baseColor, 0, 0, 1, 0);
	ambientDraw(adjusted, nullptr, nullptr, 9, baseColor, 0, 0, 0, 1);
	ambientDraw(adjusted, nullptr, nullptr, 10, baseColor, 0, 0, 1, 1);
	ambientDraw(adjusted, nullptr, nullptr, 12, baseColor, 0, 0, 1, 1);
	ambientDraw(adjusted, nullptr, nullptr, 9, baseColor, std::numeric_limits<float>::infinity(), 0, 1, 1);
	ambientDraw(adjusted, nullptr, nullptr, 9, baseColor, std::numeric_limits<float>::quiet_NaN(), 0, 1, 1);
	ambientDraw(adjusted, nullptr, nullptr, 11, std::array{ 0.25f, 0.625f, baseColor[2], 0.375f }, 0, 0, 0.5f, 0.5f, true);
	ambientDraw(adjusted, nullptr, nullptr, 9, std::array{ 0.5f, 0.625f, baseColor[2], 0.375f }, 0, 0, 1, 1, true);
	ambientDraw(adjusted, nullptr, nullptr, 9, std::array{ 0.5f, 0.5f, baseColor[2], 0.375f }, 0, 1, 1, 1, true);
	ambientDraw(adjusted, nullptr, nullptr, 9, std::array{ 0.5f, 0.75f, baseColor[2], 0.375f }, 0, -1, 1, 1, true);
	ambientDraw(adjusted, nullptr, nullptr, 9, std::array{ 0.75f, 0.625f, baseColor[2], 0.375f }, 2, 0, 1, 1, true);
	ambientDraw(adjusted, nullptr, nullptr, 9, std::array{ 0.25f, 0.625f, baseColor[2], 0.375f }, -2, 0, 1, 1, true);
	for (UINT y = 0; y < 32; ++y)
		for (UINT x = 0; x < 1024; ++x)
			lutPixels[y * 1024 + x] = 0xff000000u | (x % 32 >= 16 ? 0xffu : 0u) |
			                          (y >= 16 ? 0xff00u : 0u) | (x / 32 >= 16 ? 0xff0000u : 0u);
	winrt::com_ptr<ID3D11Texture2D> axisTexture;
	winrt::com_ptr<ID3D11ShaderResourceView> axisView;
	assert(SUCCEEDED(device->CreateTexture2D(&lutDesc, &lutData, axisTexture.put())));
	assert(SUCCEEDED(device->CreateShaderResourceView(axisTexture.get(), nullptr, axisView.put())));
	boundLut = axisView.get();
	context->PSSetShaderResources(74, 1, &boundLut);
	ambientDraw(adjusted, nullptr, nullptr, 5, std::array{ 1.0f, 0.0f, 0.0f, 0.375f }, 1, 0, 0, 1, true);
	ambientDraw(adjusted, nullptr, nullptr, 5, std::array{ 0.0f, 1.0f, 1.0f, 0.375f }, 1, 1, 1, 0, true);
	ambientDraw(adjusted, nullptr, nullptr, 5, std::array{ 1.5f, -0.5f, 1.5f, 0.375f }, 0.5f, -1, 2, 2, true);
	ambientDraw(adjusted, nullptr, nullptr, 5, std::array{ 2.0f, -1.0f, 2.0f, 0.375f }, 0, -1, 2, 2, true);
	boundLut = nullptr;
	boundLutSampler = nullptr;
	context->PSSetShaderResources(74, 1, &boundLut);
	context->PSSetSamplers(7, 1, &boundLutSampler);

	const auto ambientBindingCode = compileDrawStage("SkinAmbientBindingTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> ambientBindingPS;
	assert(SUCCEEDED(device->CreatePixelShader(ambientBindingCode->GetBufferPointer(), ambientBindingCode->GetBufferSize(), nullptr, ambientBindingPS.put())));
	D3D11_BUFFER_DESC ambientBindingDesc{};
	ambientBindingDesc.ByteWidth = 64;
	ambientBindingDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	winrt::com_ptr<ID3D11Buffer> ambientBindingBuffer;
	assert(SUCCEEDED(device->CreateBuffer(&ambientBindingDesc, nullptr, ambientBindingBuffer.put())));
	D3D11_SHADER_RESOURCE_VIEW_DESC ambientBindingView{};
	ambientBindingView.Format = DXGI_FORMAT_R32G32B32A32_UINT;
	ambientBindingView.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	ambientBindingView.Buffer.NumElements = 3;
	winrt::com_ptr<ID3D11ShaderResourceView> ambientBindingSrv;
	assert(SUCCEEDED(device->CreateShaderResourceView(ambientBindingBuffer.get(), &ambientBindingView, ambientBindingSrv.put())));
	std::array<UINT, 16> ambientBindingData{ 0x53414D31u, 1, 0, 0, 1, 1, 1, 1,
		std::bit_cast<UINT>(1.0f), std::bit_cast<UINT>(0.5f), std::bit_cast<UINT>(1.0f), std::bit_cast<UINT>(0.5f) };
	context->UpdateSubresource(ambientBindingBuffer.get(), 0, nullptr, ambientBindingData.data(), 0, 0);
	auto* ambientBinding = ambientBindingSrv.get();
	context->PSSetShaderResources(70, 1, &ambientBinding);
	context->PSSetShader(ambientBindingPS.get(), nullptr, 0);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.125f, 0.125f, 0.375f, 0.375f }, 1, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 2, unchangedLighting, 1, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 1, 1, 0, hairClass);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 1, 1, 1, skin);
	ambientBindingData[0] = 0;
	context->UpdateSubresource(ambientBindingBuffer.get(), 0, nullptr, ambientBindingData.data(), 0, 0);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 1, 1, 0, skin);
	ambientBindingView.Buffer.NumElements = 4;
	winrt::com_ptr<ID3D11ShaderResourceView> characterAmbientSrv;
	assert(SUCCEEDED(device->CreateShaderResourceView(ambientBindingBuffer.get(), &ambientBindingView, characterAmbientSrv.put())));
	ambientBindingData[0] = 0x53414D32u;
	ambientBindingData[2] = 1;
	ambientBindingData[12] = std::bit_cast<UINT>(0.5f);
	ambientBindingData[13] = std::bit_cast<UINT>(1.0f);
	ambientBindingData[14] = std::bit_cast<UINT>(1.0f);
	ambientBindingData[15] = std::bit_cast<UINT>(0.5f);
	context->UpdateSubresource(ambientBindingBuffer.get(), 0, nullptr, ambientBindingData.data(), 0, 0);
	ambientBinding = characterAmbientSrv.get();
	context->PSSetShaderResources(70, 1, &ambientBinding);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.0625f, 0.25f, 0.375f, 0.375f }, 1, 1, 0, hairClass);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.125f, 0.125f, 0.375f, 0.375f }, 1, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 2, unchangedLighting, 1, 1, 0, hairClass);
	ambientBindingData[1] = 0;
	context->UpdateSubresource(ambientBindingBuffer.get(), 0, nullptr, ambientBindingData.data(), 0, 0);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 1, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 1, std::array{ 0.0625f, 0.25f, 0.375f, 0.375f }, 1, 1, 0, hairClass);
	ambientBindingData[2] = 0;
	ambientBindingData[3] = std::bit_cast<UINT>(0.75f);
	context->UpdateSubresource(ambientBindingBuffer.get(), 0, nullptr, ambientBindingData.data(), 0, 0);
	ambientDraw(adjusted, nullptr, nullptr, 3, std::array{ 0.75f, 0.75f, 0.75f, 0.375f }, 1, 1, 0, hairClass);
	ambientDraw(adjusted, nullptr, nullptr, 3, std::array{ 0.0f, 0.0f, 0.0f, 0.375f }, 1, 1, 0, skin);
	ambientDraw(adjusted, nullptr, nullptr, 3, std::array{ 0.0f, 0.0f, 0.0f, 0.375f }, 1, 1, 2, hairClass);
	ambientBinding = nullptr;
	context->PSSetShaderResources(70, 1, &ambientBinding);
	ambientDraw(adjusted, nullptr, nullptr, 1, unchangedLighting, 1, 1, 0, skin);
	context->PSSetShader(ambientPs.get(), nullptr, 0);

	// Model an upper-left 1x1 active region in a 4x4 allocation, with
	// stale Face marker at x=1 just outside the active viewport.
	td.Width = td.Height = 4;
	std::array<std::array<float, 4>, 16> markers{};
	markers[0][2] = 1.0f;
	markers[1][2] = 1.0f;
	const auto createScaledPayload = [&] {
		const D3D11_SUBRESOURCE_DATA data{ markers.data(), sizeof(markers[0]) * 4, 0 };
		winrt::com_ptr<ID3D11Texture2D> texture;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
		assert(SUCCEEDED(device->CreateTexture2D(&td, &data, texture.put())));
		assert(SUCCEEDED(device->CreateShaderResourceView(texture.get(), nullptr, srv.put())));
		return srv;
	};
	const auto scaledFace = createScaledPayload();
	markers[0][2] = 0;
	const auto scaledNonFace = createScaledPayload();
	auto scaled = adjusted;
	scaled.width = scaled.height = 4;
	assert(CompositeRasterMismatch(ambientProducerRaster, ambientCompositeRaster, 4, 4).empty());
	ambientDraw(scaled, scaledFace.get(), vertexSnapshot.View(3), 1, halfAmbient, 0.25f, 0.25f);
	ambientDraw(scaled, scaledNonFace.get(), vertexSnapshot.View(3), 1, native, 0.25f, 0.25f);
	ambientDraw(scaled, scaledFace.get(), vertexSnapshot.View(3), 1, native, 0.25f, 0.25f, 1);
	ambientDraw(scaled, scaledFace.get(), vertexSnapshot.View(3), 1, native, 1, 1);
	ambientDraw(scaled, face.get(), vertexSnapshot.View(3), 1, native, 0.25f, 0.25f);
	ambientDraw(scaled, scaledFace.get(), vertexSnapshot.View(4), 1, native, 0.25f, 0.25f);
	ambientDraw(scaled, scaledFace.get(), vertexSnapshot.View(3), 0, native, 0.25f, 0.25f);
	scaled.values[0] = 1;
	ambientDraw(scaled, scaledFace.get(), vertexSnapshot.View(3), 1, native, 0.25f, 0.25f);
	using namespace cs::engine::character_prototype;
	namespace enms = cs::engine::enms;
	constexpr auto cloth = enms::Resolve("cloth.cloth").role;
	static_assert(cloth == enms::MaterialRole::kClothCloth);
	static_assert(enms::Resolve("face.face").role == enms::MaterialRole::kFaceFace);
	static_assert(enms::Resolve("eye.iris").role == enms::MaterialRole::kEyeIris);
	static_assert(enms::Resolve("metal.metal").status == enms::DeclarationStatus::kUnsupported);
	static_assert(enms::Resolve("cloth..cloth").status == enms::DeclarationStatus::kInvalid);
	const ShapeIdentity selected{ 1, 2, 3 };
	const WorldPublication published{ 5, 6, 7, 1280, 720, 1920, 1080 };
	assert(Matches(selected, selected, published, published, true, true, false, cloth));
	assert(!Matches(selected, selected, published, published, true, true, false, enms::MaterialRole::kNone));
	assert(!Matches(selected, { 1, 9, 3 }, published, published, true, true, false, cloth));
	assert(!Matches(selected, { 9, 2, 3 }, published, published, true, true, false, cloth));
	assert(!Matches(selected, { 1, 2, 9 }, published, published, true, true, false, cloth));
	assert(!Matches(selected, selected, published, published, false, true, false, cloth));
	assert(!Matches(selected, selected, published, published, true, false, false, cloth));
	assert(!Matches(selected, selected, published, published, true, true, true, cloth));
	auto stale = published;
	++stale.generation;
	assert(!Matches(selected, selected, published, stale, true, true, false, cloth));
	stale = published;
	++stale.frame;
	assert(!Matches(selected, selected, published, stale, true, true, false, cloth));
	stale = published;
	stale.activeWidth = stale.allocationWidth + 1;
	assert(!Matches(selected, selected, stale, stale, true, true, false, cloth));

	const auto prototypeCode = compileDrawStage("CharacterPrototypeTestPS", "ps_5_0");
	const auto writerCode = compileDrawStage("CharacterPrototypeOwnerPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> prototypePs, writerPs;
	assert(SUCCEEDED(device->CreatePixelShader(prototypeCode->GetBufferPointer(), prototypeCode->GetBufferSize(), nullptr, prototypePs.put())));
	assert(SUCCEEDED(device->CreatePixelShader(writerCode->GetBufferPointer(), writerCode->GetBufferSize(), nullptr, writerPs.put())));

	struct PrototypeConstants
	{
		UINT mode, token;
		float visibility, geometry;
		std::array<float, 4> direction, radiance;
		std::array<UINT, 2> active, allocation;
		UINT produced;
		float depth, offset;
		UINT face;
	};
	static_assert(sizeof(PrototypeConstants) == 80);
	D3D11_BUFFER_DESC prototypeDesc{};
	prototypeDesc.ByteWidth = sizeof(PrototypeConstants);
	prototypeDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	winrt::com_ptr<ID3D11Buffer> prototypeBuffer;
	assert(SUCCEEDED(device->CreateBuffer(&prototypeDesc, nullptr, prototypeBuffer.put())));
	auto* prototypeCb = prototypeBuffer.get();
	context->PSSetConstantBuffers(9, 1, &prototypeCb);

	D3D11_TEXTURE2D_DESC ownershipDesc{};
	ownershipDesc.Width = 2;
	ownershipDesc.Height = ownershipDesc.MipLevels = ownershipDesc.ArraySize = ownershipDesc.SampleDesc.Count = 1;
	ownershipDesc.Format = DXGI_FORMAT_R32_UINT;
	ownershipDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	winrt::com_ptr<ID3D11Texture2D> ownership, fixtureDepth;
	winrt::com_ptr<ID3D11RenderTargetView> ownershipRtv;
	winrt::com_ptr<ID3D11ShaderResourceView> ownershipSrv;
	winrt::com_ptr<ID3D11DepthStencilView> ownershipDsv;
	assert(SUCCEEDED(device->CreateTexture2D(&ownershipDesc, nullptr, ownership.put())));
	assert(SUCCEEDED(device->CreateRenderTargetView(ownership.get(), nullptr, ownershipRtv.put())));
	assert(SUCCEEDED(device->CreateShaderResourceView(ownership.get(), nullptr, ownershipSrv.put())));
	ownershipDesc.Format = DXGI_FORMAT_D32_FLOAT;
	ownershipDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
	assert(SUCCEEDED(device->CreateTexture2D(&ownershipDesc, nullptr, fixtureDepth.put())));
	assert(SUCCEEDED(device->CreateDepthStencilView(fixtureDepth.get(), nullptr, ownershipDsv.put())));
	D3D11_DEPTH_STENCIL_DESC ownershipDepthDesc{};
	ownershipDepthDesc.DepthEnable = TRUE;
	ownershipDepthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	ownershipDepthDesc.DepthFunc = D3D11_COMPARISON_GREATER;
	winrt::com_ptr<ID3D11DepthStencilState> ownershipDepth;
	assert(SUCCEEDED(device->CreateDepthStencilState(&ownershipDepthDesc, ownershipDepth.put())));
	ownershipDepthDesc.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
	winrt::com_ptr<ID3D11DepthStencilState> equalDepth;
	assert(SUCCEEDED(device->CreateDepthStencilState(&ownershipDepthDesc, equalDepth.put())));

	const auto sun = Adapt({ 1, 0, 0 },
		{ { { 0, 0, -1 }, { 0, 1, 0 }, { 1, 0, 0 } } }, { 1, 0.5f, 0.25f }, 0.5f, 0.5f);
	const WorldPublication fixture{ 5, 6, 7, 1, 1, 2, 1 };
	const std::array<float, 4> nativePrototype{ 0.25f, 0.3125f, 0.40625f, 0.5f };
	const std::array<float, 4> rampPrototype{ 0.375f, 0.375f, 0.4375f, 0.5f };
	const std::array<float, 4> unlitPrototype{ 0.125f, 0.25f, 0.375f, 0.5f };
	PrototypeConstants values{ 2, 0, 0, 0, {}, {}, { 1, 1 }, { 2, 1 }, 0, 0, 0, 0 };
	const auto produce = [&](float a_x, float a_depth, ShapeIdentity a_shape, enms::MaterialRole a_role = enms::MaterialRole::kClothCloth, bool a_discard = false, bool a_allowEqual = false) {
		values.mode = a_discard ? 3u : 0u;
		values.produced = Matches(selected, a_shape, fixture, fixture, true, true, false, a_role) ? 17u : 0u;
		values.depth = a_depth;
		context->UpdateSubresource(prototypeCb, 0, nullptr, &values, 0, 0);
		const D3D11_VIEWPORT producerViewport{ a_x, 0, 1, 1, 0, 1 };
		context->RSSetViewports(1, &producerViewport);
		context->OMSetDepthStencilState(a_allowEqual ? equalDepth.get() : ownershipDepth.get(), 0);
		auto* outputView = ownershipRtv.get();
		context->OMSetRenderTargets(1, &outputView, ownershipDsv.get());
		context->PSSetShader(writerPs.get(), nullptr, 0);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->OMSetDepthStencilState(nullptr, 0);
		context->RSSetViewports(1, &onePixel);
	};
	auto* prototypeMatrix = vertexSnapshot.View(3);
	context->PSSetShaderResources(68, 1, &prototypeMatrix);
	const auto experiment = [&](UINT a_mode, const WorldPublication& a_current, const DirectLighting& a_light,
								const auto& a_expected, float a_offset = 0, bool a_face = false, bool a_hasResource = true) {
		values.mode = a_mode;
		values.token = Matches(selected, selected, fixture, a_current, true, true, a_face, cloth) && Valid(a_light) ? 17u : 0u;
		values.direction = { a_light.toSunVS[0], a_light.toSunVS[1], a_light.toSunVS[2], 0 };
		values.radiance = { a_light.radiance[0], a_light.radiance[1], a_light.radiance[2], 0 };
		values.visibility = a_light.visibility;
		values.geometry = a_light.geometryWeight;
		values.offset = a_offset;
		values.face = a_face ? 1u : 0u;
		context->UpdateSubresource(prototypeCb, 0, nullptr, &values, 0, 0);
		auto* ownerView = a_hasResource ? ownershipSrv.get() : nullptr;
		context->PSSetShaderResources(0, 1, &ownerView);
		context->PSSetShader(prototypePs.get(), nullptr, 0);
		draw(a_expected);
		ownerView = nullptr;
		context->PSSetShaderResources(0, 1, &ownerView);
	};
	const float clearOwnership[4]{};
	context->ClearRenderTargetView(ownershipRtv.get(), clearOwnership);
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);
	produce(0, 0.6f, selected);
	produce(0, 0.4f, { 9, 2, 3 });  // Occluded non-target cannot clear the winner.
	produce(1, 0.6f, selected);     // Deliberately stale mark outside active viewport.
	experiment(0, fixture, sun, nativePrototype);
	experiment(1, fixture, sun, nativePrototype);
	experiment(2, fixture, sun, rampPrototype);
	// A distinct integer publication survives a native depth clear. The
	// binding is valid only for the captured frame, view and allocation.
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);
	experiment(2, fixture, sun, rampPrototype);
	auto redrawAfterClear = fixture;
	++redrawAfterClear.generation;
	experiment(2, redrawAfterClear, sun, nativePrototype);
	// Rebuild native depth before the subsequent occlusion tests.
	produce(0, 0.6f, selected);

	experiment(2, fixture, sun, nativePrototype, 1);
	experiment(2, fixture, sun, nativePrototype, 0, true);
	experiment(2, fixture, sun, nativePrototype, 0, false, false);
	auto differentView = original;
	differentView[0] = -1;
	context->UpdateSubresource(cb.get(), 0, nullptr, differentView.data(), 0, 0);
	experiment(2, fixture, sun, nativePrototype);
	context->UpdateSubresource(cb.get(), 0, nullptr, original.data(), 0, 0);
	for (int mismatch = 0; mismatch < 5; ++mismatch) {
		auto stalePublication = fixture;
		switch (mismatch) {
		case 0:
			++stalePublication.frame;
			break;
		case 1:
			++stalePublication.view;
			break;
		case 2:
			++stalePublication.generation;
			break;
		case 3:
			++stalePublication.activeWidth;
			break;
		case 4:
			++stalePublication.allocationWidth;
			break;
		}
		experiment(2, stalePublication, sun, nativePrototype);
	}
	assert(!Matches({}, {}, fixture, fixture, true, true, false, cloth));
	auto blockedSun = sun;
	blockedSun.visibility = 0;
	experiment(2, fixture, blockedSun, unlitPrototype);
	auto invalidSun = sun;
	invalidSun.radiance[0] = std::numeric_limits<float>::quiet_NaN();
	experiment(2, fixture, invalidSun, nativePrototype);
	invalidSun = sun;
	invalidSun.visibility = std::numeric_limits<float>::infinity();
	experiment(2, fixture, invalidSun, nativePrototype);
	values.allocation[0] = 3;
	experiment(2, fixture, sun, nativePrototype);
	values.allocation[0] = 2;
	// A clipped foreground fragment cannot invalidate the shoe; a closer native
	// skin fragment must clear the token despite the shoe winning earlier.
	produce(0, 0.7f, { 1, 8, 9 }, enms::MaterialRole::kNone, true);
	experiment(2, fixture, sun, rampPrototype);
	produce(0, 0.7f, { 1, 8, 9 }, enms::MaterialRole::kNone);
	experiment(2, fixture, sun, nativePrototype);
	// An equal-depth non-target writer can win with the native comparison
	// permitting equality. Its output, not matching depth, clears the token.
	produce(0, 0.9f, selected);
	experiment(2, fixture, sun, rampPrototype);
	produce(0, 0.9f, { 1, 2, 4 }, enms::MaterialRole::kNone, false, true);
	experiment(2, fixture, sun, nativePrototype);
	context->ClearRenderTargetView(ownershipRtv.get(), clearOwnership);
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);
	produce(0, 0.6f, selected);
	experiment(2, fixture, sun, rampPrototype);
	produce(0, 0.8f, { 1, 2, 4 });  // Changed equipped material wins and clears a valid token.
	experiment(2, fixture, sun, nativePrototype);

	const auto skinCode = compileDrawStage("SkinProducerTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> skinPs;
	assert(SUCCEEDED(device->CreatePixelShader(skinCode->GetBufferPointer(), skinCode->GetBufferSize(), nullptr, skinPs.put())));
	D3D11_TEXTURE2D_DESC skinDesc{};
	skinDesc.Width = 2;
	skinDesc.Height = skinDesc.MipLevels = skinDesc.ArraySize = skinDesc.SampleDesc.Count = 1;
	skinDesc.Format = DXGI_FORMAT_R8G8_UNORM;
	skinDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	winrt::com_ptr<ID3D11Texture2D> skinTarget, skinReadback;
	winrt::com_ptr<ID3D11RenderTargetView> skinRtv;
	winrt::com_ptr<ID3D11ShaderResourceView> skinSrv;
	assert(SUCCEEDED(device->CreateTexture2D(&skinDesc, nullptr, skinTarget.put())));
	assert(SUCCEEDED(device->CreateRenderTargetView(skinTarget.get(), nullptr, skinRtv.put())));
	D3D11_SHADER_RESOURCE_VIEW_DESC skinSrvDesc{};
	skinSrvDesc.Format = DXGI_FORMAT_R8G8_UNORM;
	skinSrvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	skinSrvDesc.Texture2D.MipLevels = UINT32_MAX;
	assert(SUCCEEDED(device->CreateShaderResourceView(skinTarget.get(), &skinSrvDesc, skinSrv.put())));
	skinDesc.Usage = D3D11_USAGE_STAGING;
	skinDesc.BindFlags = 0;
	skinDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	assert(SUCCEEDED(device->CreateTexture2D(&skinDesc, nullptr, skinReadback.put())));
	context->ClearRenderTargetView(skinRtv.get(), clearOwnership);
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);
	const auto drawSkin = [&](UINT a_technique, float a_depth, bool a_discard, unsigned a_profile, unsigned a_expected) {
		values.mode = a_discard ? 3 : 0;
		values.produced = a_technique;
		values.depth = a_depth;
		values.visibility = static_cast<float>(a_profile) / 255.0f;
		context->UpdateSubresource(prototypeCb, 0, nullptr, &values, 0, 0);
		auto* view = skinRtv.get();
		context->OMSetDepthStencilState(equalDepth.get(), 0);
		context->OMSetRenderTargets(1, &view, ownershipDsv.get());
		context->PSSetShader(skinPs.get(), nullptr, 0);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(skinReadback.get(), skinTarget.get());
		D3D11_MAPPED_SUBRESOURCE mapping{};
		assert(SUCCEEDED(context->Map(skinReadback.get(), 0, D3D11_MAP_READ, 0, &mapping)));
		const auto* bytes = static_cast<const std::uint8_t*>(mapping.pData);
		assert(bytes[0] == 173 && bytes[1] == a_expected);
		context->Unmap(skinReadback.get(), 0);
	};
	drawSkin(1, 0.005f, false, 173, 0);  // First person.
	drawSkin(1, 0.6f, false, 173, 255);
	drawSkin(0, 0.4f, false, 0, 255);  // Occluded writer.
	drawSkin(0, 0.8f, true, 0, 255);   // Alpha discard.
	drawSkin(7, 0.6f, false, 173, 0);  // Equal-depth blended hair.
	drawSkin(1, 0.7f, false, 173, 255);
	drawSkin(0, 0.7f, false, 173, 0);     // Equal-depth non-skin replacement.
	drawSkin(16, 0.7f, false, 173, 0);    // Eye-only remains excluded.
	drawSkin(24, 0.7f, false, 173, 255);  // Native FACE + EYE flags.
	drawSkin(26, 0.7f, false, 173, 0);    // Blended FACE + EYE remains excluded.
	context->OMSetDepthStencilState(nullptr, 0);

	// Isolated RT7 RGBA8 semantic candidate. Read through the actual eye
	// control helper; a marker alone is insufficient to authorize a pixel.
	// Object-local reflection metadata: missing, valid, wrong target, malformed.
	{
		using namespace cs::engine::semantic_eye;
		constexpr char source[] = "float4 main() : SV_Target7 { return float4(0, 0, 1, 1); }";
		winrt::com_ptr<ID3DBlob> signatureCode;
		assert(SUCCEEDED(D3DCompile(source, sizeof(source) - 1, nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, signatureCode.put(), nullptr)));
		winrt::com_ptr<ID3D11PixelShader> signaturePS;
		assert(SUCCEEDED(device->CreatePixelShader(signatureCode->GetBufferPointer(), signatureCode->GetBufferSize(), nullptr, signaturePS.put())));
		assert(ReadPixelSignature(signaturePS.get()) == PixelSignature::kUnknown);
		assert(AttachPixelSignature(signaturePS.get(), signatureCode->GetBufferPointer(), signatureCode->GetBufferSize()));
		assert(ReadPixelSignature(signaturePS.get()) == PixelSignature::kTarget7RGBA);
		assert(HasTarget7RGBA(signatureCode->GetBufferPointer(), signatureCode->GetBufferSize()));
		assert(!HasTarget7RGBA(psCode->GetBufferPointer(), psCode->GetBufferSize()));
		assert(!HasTarget7RGBA(nullptr, 0));
		assert(AttachPixelSignature(ps.get(), psCode->GetBufferPointer(), psCode->GetBufferSize()));
		assert(ReadPixelSignature(ps.get()) == PixelSignature::kRejected);
		constexpr std::uint32_t malformed = 99;
		assert(SUCCEEDED(signaturePS->SetPrivateData(kPixelSignatureKey, sizeof(malformed), &malformed)));
		assert(ReadPixelSignature(signaturePS.get()) == PixelSignature::kUnknown);
		assert(ReadPixelSignature(nullptr) == PixelSignature::kUnknown);
		assert(OutputRejectMask(true, true, true, true, true, true, true) == 0);
		assert(OutputRejectMask(false, false, false, false, false, false, false) == 0x7Fu);
		assert(OutputRejectMask(true, true, false, true, true, false, true) == 0x24u);
		assert(OutputRejectMask(true, true, true, true, true, true, false) == 0x40u);
		assert(TailOwnerMatches(false, true, false));
		assert(!TailOwnerMatches(false, false, true));
		assert(TailOwnerMatches(true, false, true));
		assert(!TailOwnerMatches(true, true, false));
		assert(!TailOwnerMatches(true, false, false));
		assert(!TailOwnerMatches(true, true, true));
		WriterVetoState veto;
		assert(veto.Has(WriterVeto::kCoverageUnproven));
		assert(!veto.Has(WriterVeto::kSignature));
		veto.Reject(WriterVeto::kSignature);
		veto.Reject(WriterVeto::kDecal);
		assert(veto.Has(WriterVeto::kSignature) && veto.Has(WriterVeto::kDecal) && veto.Has(WriterVeto::kCoverageUnproven));
		veto = {};
		assert(veto.Has(WriterVeto::kCoverageUnproven) && !veto.Has(WriterVeto::kSignature));
	}

	{
		using namespace cs::engine::semantic_eye;
		PublicationLifetime lifetime;
		lifetime.Begin(5, 10, 20);
		auto eyeKey = lifetime.key;
		eyeKey.generation = 3;
		assert(lifetime.Publish(eyeKey, true));
		assert(!lifetime.MatchesLighting(eyeKey));
		lifetime.EnterLighting();
		assert(lifetime.MatchesLighting(eyeKey));
		auto staleEyeKey = eyeKey;
		++staleEyeKey.generation;
		assert(!lifetime.MatchesLighting(staleEyeKey));
		staleEyeKey = eyeKey;
		++staleEyeKey.frame;
		assert(!lifetime.MatchesLighting(staleEyeKey));
		staleEyeKey = eyeKey;
		++staleEyeKey.context;
		assert(!lifetime.MatchesLighting(staleEyeKey));
		lifetime.EnterLighting();
		assert(!lifetime.MatchesLighting(eyeKey));
		lifetime.LeaveLighting();
		lifetime.LeaveLighting();
		lifetime.Begin(5, 10, 20);
		assert(lifetime.key.epoch != eyeKey.epoch);
		assert(!lifetime.Publish(eyeKey, true));
		lifetime.Begin(6, 10, 20);
		auto next = lifetime.key;
		next.generation = 3;
		assert(!lifetime.Publish(next, false));
		lifetime.Begin(6, 10, 20);
		next = lifetime.key;
		next.generation = 4;
		assert(lifetime.Publish(next, true));
		lifetime.EnterLighting();
		lifetime.LeaveLighting();
		assert(!lifetime.MatchesLighting(next));
	}

	const auto semanticProducerCode = compileDrawStage("SemanticEyePayloadTestPS", "ps_5_0");
	const auto semanticReceiverCode = compileDrawStage("SemanticEyeReceiverTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> semanticProducer, semanticReceiver;
	assert(SUCCEEDED(device->CreatePixelShader(semanticProducerCode->GetBufferPointer(), semanticProducerCode->GetBufferSize(), nullptr, semanticProducer.put())));
	assert(SUCCEEDED(device->CreatePixelShader(semanticReceiverCode->GetBufferPointer(), semanticReceiverCode->GetBufferSize(), nullptr, semanticReceiver.put())));
	D3D11_TEXTURE2D_DESC semanticDesc{};
	semanticDesc.Width = 2;
	semanticDesc.Height = semanticDesc.MipLevels = semanticDesc.ArraySize = semanticDesc.SampleDesc.Count = 1;
	semanticDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	semanticDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	winrt::com_ptr<ID3D11Texture2D> semanticTarget, semanticReadback;
	winrt::com_ptr<ID3D11RenderTargetView> semanticRtv;
	winrt::com_ptr<ID3D11ShaderResourceView> semanticSrv;
	assert(SUCCEEDED(device->CreateTexture2D(&semanticDesc, nullptr, semanticTarget.put())));
	assert(SUCCEEDED(device->CreateRenderTargetView(semanticTarget.get(), nullptr, semanticRtv.put())));
	assert(SUCCEEDED(device->CreateShaderResourceView(semanticTarget.get(), nullptr, semanticSrv.put())));
	semanticDesc.Usage = D3D11_USAGE_STAGING;
	semanticDesc.BindFlags = 0;
	semanticDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	assert(SUCCEEDED(device->CreateTexture2D(&semanticDesc, nullptr, semanticReadback.put())));
	D3D11_BLEND_DESC missingBlueDesc{};
	auto& missingBlueTarget = missingBlueDesc.RenderTarget[0];
	missingBlueTarget.SrcBlend = missingBlueTarget.SrcBlendAlpha = D3D11_BLEND_ONE;
	missingBlueTarget.DestBlend = missingBlueTarget.DestBlendAlpha = D3D11_BLEND_ZERO;
	missingBlueTarget.BlendOp = missingBlueTarget.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	missingBlueTarget.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_ALPHA;
	winrt::com_ptr<ID3D11BlendState> missingBlue;
	assert(SUCCEEDED(device->CreateBlendState(&missingBlueDesc, missingBlue.put())));
	const auto produceSemantic = [&](bool a_eye, float a_depth, bool a_discard, bool a_missingBlue, std::uint8_t a_expectedBlue) {
		values.mode = a_discard ? 3u : 0u;
		values.produced = a_eye ? 1u : 0u;
		values.depth = a_depth;
		values.visibility = 173.0f / 255.0f;
		values.geometry = 1.0f;
		context->UpdateSubresource(prototypeCb, 0, nullptr, &values, 0, 0);
		auto* view = semanticRtv.get();
		context->OMSetDepthStencilState(equalDepth.get(), 0);
		context->OMSetBlendState(a_missingBlue ? missingBlue.get() : nullptr, nullptr, 0xFFFFFFFFu);
		context->OMSetRenderTargets(1, &view, ownershipDsv.get());
		context->PSSetShader(semanticProducer.get(), nullptr, 0);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
		context->OMSetDepthStencilState(nullptr, 0);
		context->CopyResource(semanticReadback.get(), semanticTarget.get());
		D3D11_MAPPED_SUBRESOURCE mapping{};
		assert(SUCCEEDED(context->Map(semanticReadback.get(), 0, D3D11_MAP_READ, 0, &mapping)));
		const auto* bytes = static_cast<const std::uint8_t*>(mapping.pData);
		assert(bytes[0] == 173 && bytes[1] == 255 && bytes[2] == a_expectedBlue && bytes[3] == 255);
		context->Unmap(semanticReadback.get(), 0);
	};
	const std::array<float, 4> semanticNative{ 1.0f, 0.25f, 0.125f, 0.375f };
	const std::array<float, 4> semanticActive{ 0.0f, 1.0f, 0.0f, 0.375f };
	const auto consumeSemantic = [&](bool a_certified, const auto& a_expected, float a_offset = 0, bool a_resource = true) {
		values.mode = a_certified ? 1u : 0u;
		values.offset = a_offset;
		values.active = { 1, 1 };
		values.allocation = { 2, 1 };
		values.face = 0;
		context->UpdateSubresource(prototypeCb, 0, nullptr, &values, 0, 0);
		auto* view = a_resource ? semanticSrv.get() : nullptr;
		context->PSSetShaderResources(75, 1, &view);
		context->PSSetShader(semanticReceiver.get(), nullptr, 0);
		draw(a_expected);
		view = nullptr;
		context->PSSetShaderResources(75, 1, &view);
	};
	context->ClearRenderTargetView(semanticRtv.get(), clearOwnership);
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);
	consumeSemantic(true, semanticNative);
	produceSemantic(true, 0.6f, false, false, 255);
	consumeSemantic(true, semanticActive);
	consumeSemantic(false, semanticNative);
	consumeSemantic(true, semanticNative, 1);
	consumeSemantic(true, semanticNative, 0, false);
	produceSemantic(false, 0.4f, false, false, 255);
	consumeSemantic(true, semanticActive);
	produceSemantic(false, 0.8f, true, false, 255);
	consumeSemantic(true, semanticActive);
	produceSemantic(false, 0.6f, false, false, 0);
	consumeSemantic(true, semanticNative);
	produceSemantic(true, 0.7f, false, false, 255);
	produceSemantic(false, 0.8f, false, true, 255);
	// A winning writer with a masked B lane leaves a stale marker. Only
	// an independently vetoed publication makes the consumer safe.
	consumeSemantic(true, semanticActive);
	consumeSemantic(false, semanticNative);
	produceSemantic(false, 0.9f, false, false, 0);
	consumeSemantic(true, semanticNative);
	const float fractionalSemantic[4]{ 0, 0, 0.5f, 1 };
	context->ClearRenderTargetView(semanticRtv.get(), fractionalSemantic);
	consumeSemantic(true, semanticNative);
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);

	// Exercise the actual shipped GGX evaluator and exact RT7 reader together.
	// This is a synthetic WARP fixture, not a replay of a captured light draw.
	{
		constexpr char ggxSource[] = R"hlsl(
#define OG 1
#define WINPC
#define DX11
#define PSHADER 1
#define FO4CS_SUBSTRATE 1
#define FRAMEBUFFER_REGISTER b4
#include "FO4/VanillaPBR.hlsli"
#include "FO4/CharacterPrototype/SemanticEyePixel.hlsli"
Texture2D<float4> FixturePayload : register(t75);
cbuffer FixtureControls : register(b11)
{
    uint2 Active;
    uint2 Allocation;
    uint Certified;
    uint MaterialId;
    float PixelOffset;
    uint Padding;
};
float4 main(float4 position : SV_Position) : SV_Target0
{
    bool owns = CharacterReadSemanticEye(FixturePayload, position.xy + float2(PixelOffset, 0),
        Active, Allocation, Certified != 0);
    float3 N = float3(0, 0, 1);
    float3 V = normalize(float3(0.2, 0.1, 1));
    float3 L = normalize(float3(-0.15, 0.1, 1));
    float material = float(MaterialId) / 255.0;
    float3 baseline = VanillaPBR::Evaluate(N, V, L, 0.45, 0.2, true, 0.0, material);
    float3 result = VanillaPBR::EvaluateWithSemanticEye(N, V, L, 0.45, 0.2, true, 0.0, material, owns);
    return float4(baseline.x, result.x, owns ? 1.0 : 0.0, 0.375);
}
)hlsl";
		// Use the merged shader tree, including the pinned shared submodule.
		// All root-relative includes resolve against the same stage as runtime tests.
		const auto ggxRoot = std::filesystem::absolute(shaderPath.parent_path().parent_path() / "build/ShaderStage/Shaders");
		assert(std::filesystem::is_regular_file(ggxRoot / "FO4/VanillaPBR.hlsli"));
		assert(std::filesystem::is_regular_file(ggxRoot / "Common/BRDF.hlsli"));
		assert(std::filesystem::is_regular_file(ggxRoot / "Common/SharedData.hlsli"));
		const auto ggxSourceName = (ggxRoot / "SemanticEyeGGXFixture.hlsl").string();
		const auto previousDirectory = std::filesystem::current_path();
		std::filesystem::current_path(ggxRoot);
		winrt::com_ptr<ID3DBlob> ggxCode, ggxErrors;
		const auto ggxCompile = D3DCompile(ggxSource, sizeof(ggxSource) - 1, ggxSourceName.c_str(), nullptr,
			D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "ps_5_0", 0, 0, ggxCode.put(), ggxErrors.put());
		std::filesystem::current_path(previousDirectory);
		if (FAILED(ggxCompile)) {
			std::fprintf(stderr, "Semantic Eye GGX fixture compilation failed: HRESULT=0x%08lX source=%s\n",
				static_cast<unsigned long>(ggxCompile), ggxSourceName.c_str());
			if (ggxErrors)
				std::fprintf(stderr, "%s\n", static_cast<const char*>(ggxErrors->GetBufferPointer()));
		}
		assert(SUCCEEDED(ggxCompile));
		winrt::com_ptr<ID3D11PixelShader> ggxShader;
		assert(SUCCEEDED(device->CreatePixelShader(ggxCode->GetBufferPointer(), ggxCode->GetBufferSize(), nullptr, ggxShader.put())));
		D3D11_BUFFER_DESC ggxDesc{};
		ggxDesc.ByteWidth = 304;
		ggxDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		winrt::com_ptr<ID3D11Buffer> ggxShared, ggxControls;
		assert(SUCCEEDED(device->CreateBuffer(&ggxDesc, nullptr, ggxShared.put())));
		ggxDesc.ByteWidth = 32;
		assert(SUCCEEDED(device->CreateBuffer(&ggxDesc, nullptr, ggxControls.put())));
		winrt::com_ptr<ID3D11Buffer> previousB7, previousB11;
		context->PSGetConstantBuffers(7, 1, previousB7.put());
		context->PSGetConstantBuffers(11, 1, previousB11.put());
		auto* ggxB7 = ggxShared.get();
		auto* ggxB11 = ggxControls.get();
		context->PSSetConstantBuffers(7, 1, &ggxB7);
		context->PSSetConstantBuffers(11, 1, &ggxB11);
		context->PSSetShader(ggxShader.get(), nullptr, 0);
		const auto sampleGGX = [&](std::uint8_t a_blue, bool a_certified, float a_strength, float a_multiplier,
								   UINT a_material = 255, UINT a_abi = 0x454C5432u, bool a_hasResource = true, float a_offset = 0.0f) {
			const float markerValue[4]{ 0, 0, static_cast<float>(a_blue) / 255.0f, 1 };
			context->ClearRenderTargetView(semanticRtv.get(), markerValue);
			std::array<UINT, 76> shared{};
			shared[40] = shared[41] = 1;  // Vanilla PBR and GGX.
			shared[42] = std::bit_cast<UINT>(1.0f);
			shared[43] = std::bit_cast<UINT>(0.5f);
			shared[44] = std::bit_cast<UINT>(1.0f);
			shared[45] = std::bit_cast<UINT>(0.04f);
			shared[48] = 1;  // Native Eye special handling must not reclassify Generic.
			shared[68] = a_abi;
			shared[69] = std::bit_cast<UINT>(a_strength);
			shared[70] = std::bit_cast<UINT>(a_multiplier);
			shared[71] = std::bit_cast<UINT>(1.0f);
			const std::array<UINT, 8> controls{ 1, 1, 2, 1, a_certified ? 1u : 0u, a_material, std::bit_cast<UINT>(a_offset), 0 };
			context->UpdateSubresource(ggxB7, 0, nullptr, shared.data(), 0, 0);
			context->UpdateSubresource(ggxB11, 0, nullptr, controls.data(), 0, 0);
			auto* input = a_hasResource ? semanticSrv.get() : nullptr;
			context->PSSetShaderResources(75, 1, &input);
			auto* output = targetView.get();
			const float sentinel[4]{ -1, -1, -1, -1 };
			context->ClearRenderTargetView(output, sentinel);
			context->OMSetRenderTargets(1, &output, nullptr);
			context->Draw(3, 0);
			context->OMSetRenderTargets(0, nullptr, nullptr);
			input = nullptr;
			context->PSSetShaderResources(75, 1, &input);
			context->CopyResource(pixels.get(), target.get());
			D3D11_MAPPED_SUBRESOURCE ggxMapping{};
			assert(SUCCEEDED(context->Map(pixels.get(), 0, D3D11_MAP_READ, 0, &ggxMapping)));
			std::array<float, 4> result{};
			std::copy_n(static_cast<const float*>(ggxMapping.pData), result.size(), result.begin());
			context->Unmap(pixels.get(), 0);
			if (a_blue == 255 || !std::isfinite(result[0]) || result[0] <= 0 || !std::isfinite(result[1]) ||
				result[3] != 0.375f || (a_blue != 255 && (result[2] != 0 || std::abs(result[0] - result[1]) > 1e-6f * (std::max)(1.0f, std::abs(result[0]))))) {
				std::fprintf(stderr, "GGX marker=%u certified=%d material=%u abi=%08X resource=%d offset=%g strength=%g roughness=%g baseline=%g result=%g owns=%g alpha=%g\n",
					static_cast<unsigned>(a_blue), a_certified, a_material, a_abi, a_hasResource, a_offset,
					a_strength, a_multiplier, result[0], result[1], result[2], result[3]);
			}
			assert(std::isfinite(result[0]) && result[0] > 0 && std::isfinite(result[1]) && result[3] == 0.375f);
			return result;
		};
		const auto nearGGX = [](float a, float b) { return std::abs(a - b) <= 1e-6f * (std::max)(1.0f, std::abs(a)); };
		const auto neutralGGX = sampleGGX(255, true, 1, 1);
		assert(neutralGGX[2] == 1 && nearGGX(neutralGGX[0], neutralGGX[1]));
		const auto zeroGGX = sampleGGX(255, true, 0, 1);
		const auto doubleGGX = sampleGGX(255, true, 2, 1);
		assert(zeroGGX[2] == 1 && zeroGGX[1] == 0 && nearGGX(neutralGGX[0], zeroGGX[0]));
		assert(doubleGGX[2] == 1 && nearGGX(neutralGGX[0], doubleGGX[0]) && nearGGX(doubleGGX[1], 2 * doubleGGX[0]));
		for (const float multiplier : { 0.25f, 4.0f }) {
			const auto roughnessGGX = sampleGGX(255, true, 1, multiplier);
			assert(roughnessGGX[2] == 1 && nearGGX(neutralGGX[0], roughnessGGX[0]) && !nearGGX(roughnessGGX[0], roughnessGGX[1]));
		}
		// All 254 fractional byte codes plus zero must stay on the Generic baseline.
		for (unsigned blue = 0; blue < 255; ++blue) {
			const auto rejected = sampleGGX(static_cast<std::uint8_t>(blue), true, 0, 4);
			assert(rejected[2] == 0 && nearGGX(rejected[0], rejected[1]));
		}
		for (const auto rejected : { sampleGGX(255, false, 0, 4), sampleGGX(255, true, 0, 4, 255, 0x454C5432u, false),
				 sampleGGX(255, true, 0, 4, 255, 0x454C5432u, true, 1), sampleGGX(255, true, 0, 4, 255, 0),
				 sampleGGX(255, true, 0, 4, 5), sampleGGX(255, true, 0, 4, 253) })
			assert(nearGGX(rejected[0], rejected[1]));
		std::printf("Semantic Eye GGX WARP fixture: neutral=%g zero=%g double=%g; 255 rejected marker codes\\n",
			neutralGGX[1], zeroGGX[1], doubleGGX[1]);
		ggxB7 = previousB7.get();
		ggxB11 = previousB11.get();
		context->PSSetConstantBuffers(7, 1, &ggxB7);
		context->PSSetConstantBuffers(11, 1, &ggxB11);
	}

	// Run the shipped Face Coverage control on an oversized captured-style
	// source and an independently sized active-region output.
	const auto coveragePath = shaderPath.parent_path().parent_path() / "package/Shaders/FO4/FaceSDF/CoverageDebugCS.hlsl";
	winrt::com_ptr<ID3DBlob> coverageCode, coverageErrors;
	assert(SUCCEEDED(D3DCompileFromFile(coveragePath.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", "cs_5_0", D3DCOMPILE_WARNINGS_ARE_ERRORS, 0, coverageCode.put(), coverageErrors.put())));
	winrt::com_ptr<ID3D11ComputeShader> coverageShader;
	assert(SUCCEEDED(device->CreateComputeShader(coverageCode->GetBufferPointer(), coverageCode->GetBufferSize(),
		nullptr, coverageShader.put())));
	D3D11_TEXTURE2D_DESC coverageDesc{};
	coverageDesc.Width = 3;
	coverageDesc.Height = coverageDesc.MipLevels = coverageDesc.ArraySize = coverageDesc.SampleDesc.Count = 1;
	coverageDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	coverageDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const std::array<std::uint32_t, 3> coverageMarkers{ 0xFFFF0000, 0xFFFE0000, 0xFFFF0000 };
	const D3D11_SUBRESOURCE_DATA initialCoverage{ coverageMarkers.data(), 12, 0 };
	winrt::com_ptr<ID3D11Texture2D> coverageInput, coverageOutput, coverageReadback;
	winrt::com_ptr<ID3D11ShaderResourceView> coverageSrv;
	winrt::com_ptr<ID3D11UnorderedAccessView> coverageUav;
	assert(SUCCEEDED(device->CreateTexture2D(&coverageDesc, &initialCoverage, coverageInput.put())));
	assert(SUCCEEDED(device->CreateShaderResourceView(coverageInput.get(), nullptr, coverageSrv.put())));
	coverageDesc.Width = 2;
	coverageDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	assert(SUCCEEDED(device->CreateTexture2D(&coverageDesc, nullptr, coverageOutput.put())));
	assert(SUCCEEDED(device->CreateUnorderedAccessView(coverageOutput.get(), nullptr, coverageUav.put())));
	coverageDesc.Usage = D3D11_USAGE_STAGING;
	coverageDesc.BindFlags = 0;
	coverageDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	assert(SUCCEEDED(device->CreateTexture2D(&coverageDesc, nullptr, coverageReadback.put())));
	auto* coverageSource = coverageSrv.get();
	auto* coverageTarget = coverageUav.get();
	context->CSSetShader(coverageShader.get(), nullptr, 0);
	context->CSSetShaderResources(0, 1, &coverageSource);
	context->CSSetUnorderedAccessViews(0, 1, &coverageTarget, nullptr);
	context->Dispatch(1, 1, 1);
	coverageSource = nullptr;
	coverageTarget = nullptr;
	context->CSSetShader(nullptr, nullptr, 0);
	context->CSSetShaderResources(0, 1, &coverageSource);
	context->CSSetUnorderedAccessViews(0, 1, &coverageTarget, nullptr);
	context->CopyResource(coverageReadback.get(), coverageOutput.get());
	D3D11_MAPPED_SUBRESOURCE coverageMapping{};
	assert(SUCCEEDED(context->Map(coverageReadback.get(), 0, D3D11_MAP_READ, 0, &coverageMapping)));
	const auto* coverageBytes = static_cast<const std::uint8_t*>(coverageMapping.pData);
	assert(coverageBytes[1] > 200 && coverageBytes[3] == 255);
	assert(coverageBytes[5] < 20 && coverageBytes[7] == 255);
	context->Unmap(coverageReadback.get(), 0);
	const auto receiverCode = compileDrawStage("SkinDirectTestPS", "ps_5_0");
	winrt::com_ptr<ID3D11PixelShader> receiver;
	assert(SUCCEEDED(device->CreatePixelShader(receiverCode->GetBufferPointer(), receiverCode->GetBufferSize(), nullptr, receiver.put())));
	drawSkin(1, 0.8f, false, 173, 255);
	context->OMSetDepthStencilState(nullptr, 0);
	using namespace cs::engine::skin_lighting;
	constexpr LateWriterEvidence decal{ SurfaceWriter::kAttributeModification, true, true, true };
	static_assert(PreservesSkinIdentity(decal));
	constexpr LateWriterEvidence stencilClear{
		.family = SurfaceWriter::kStencilMetadata,
		.actualShaderMatches = true,
		.sameViewAndSurface = true,
		.outputsAccountedFor = true,
		.stencilCanChange = true
	};
	static_assert(PreservesSkinIdentity(stencilClear));
	static_assert(!PreservesLightingExecution(stencilClear, false));
	static_assert(PreservesLightingExecution(stencilClear, true));
	constexpr D3D11_DEPTH_STENCILOP_DESC equalReplace{
		D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_EQUAL
	};
	static_assert(StencilFacePreservesIdentity(equalReplace, 255, 255));
	static_assert(!StencilFacePreservesIdentity(equalReplace, 15, 255));
	[] {
		D3D11_DEPTH_STENCIL_DESC state{};
		assert(ClassifyWriterDepthStencil(nullptr) == WriterDepthStencil::kUnobserved);
		state.DepthEnable = TRUE;
		state.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
		assert(ClassifyWriterDepthStencil(&state) == WriterDepthStencil::kDepthWritable);
		state.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		state.StencilEnable = TRUE;
		state.StencilReadMask = state.StencilWriteMask = 255;
		state.FrontFace = state.BackFace = equalReplace;
		assert(ClassifyWriterDepthStencil(&state) == WriterDepthStencil::kPreserved);
		state.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_ZERO;
		assert(ClassifyWriterDepthStencil(&state) == WriterDepthStencil::kBackStencilWritable);
		state.StencilReadMask = 15;
		assert(ClassifyWriterDepthStencil(&state) == WriterDepthStencil::kFrontStencilWritable);
	}();

	static_assert(!PreservesSkinIdentity({ SurfaceWriter::kAttributeModification, true, true, true, true }));
	static_assert(!PreservesSkinIdentity({ SurfaceWriter::kAttributeModification, true, true, true, false, false, true }));
	static_assert(!PreservesSkinIdentity({ SurfaceWriter::kUnknown, true, true, true }));
	static_assert(!PreservesSkinIdentity({ SurfaceWriter::kAttributeModification, true, false, true }));
	D3D11_BUFFER_DESC skinConstantsDesc{};
	skinConstantsDesc.ByteWidth = sizeof(ReceiverConstants);
	skinConstantsDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	winrt::com_ptr<ID3D11Buffer> skinConstants;
	assert(SUCCEEDED(device->CreateBuffer(&skinConstantsDesc, nullptr, skinConstants.put())));
	const auto drawReceiver = [&](UINT a_mode, bool a_certified, bool a_face, float a_nDotL, const std::array<float, 4>& a_expected, UINT a_abi = 0x534B4431, bool a_bindProfile = true, bool a_preview = false, bool a_class5 = true, const ReceiverConstants* a_custom = nullptr, float a_shadow = 1.0f, bool a_hairClass = false, bool a_specular = false, bool a_width = false) {
		values.mode = a_mode;
		values.token = a_width ? 5 : a_specular ? 4 :
		                         a_hairClass    ? 3 :
		                         a_class5       ? 1 :
		                                          2;
		values.face = a_face;
		values.radiance = { 1, 1, 1, a_shadow };
		values.visibility = a_nDotL;
		values.geometry = a_nDotL;
		context->UpdateSubresource(prototypeCb, 0, nullptr, &values, 0, 0);
		const bool hard = a_mode == 3;
		ReceiverConstants request{
			0, 0, a_mode, 0,
			{ 2, 1, 2, 1 },
			hard ? std::array{ 0.50f, 0.01f, 1.35f, 0.05f } : std::array{ 0.40f, 0.20f, 1.0f, 0.10f },
			hard ? std::array{ 1.0f, 0.81f, 0.58f, 0.0f } : std::array{ 1.0f, 0.93f, 0.83f, 0.0f },
			hard ? std::array{ 0.54f, 0.30f, 0.63f, 0.0f } : std::array{ 0.86f, 0.59f, 0.75f, 0.0f }
		};
		if (a_custom) {
			request.ramp = a_custom->ramp;
			request.lightTint = a_custom->lightTint;
			request.shadowTint = a_custom->shadowTint;
		}
		const auto association = CertifyFinalAssociation(a_certified, true, true);
		auto constants = a_preview ? AuthorizeMaterialPreview(request, a_certified, request.extents) :
		                             AuthorizeReceiver(request, association, request.extents);
		if (a_custom && a_custom->hairHeader[0]) {
			constants.hairHeader = a_custom->hairHeader;
			constants.hairSettings = a_custom->hairSettings;
			constants.hairColorHeader = a_custom->hairColorHeader;
			constants.hairLightTint = a_custom->hairLightTint;
			constants.hairSpecularTint = a_custom->hairSpecularTint;
			constants.hairColorSettings = a_custom->hairColorSettings;
			constants.extents = request.extents;
		}
		if (a_abi != kReceiverAbi)
			constants.abi = a_abi;
		context->PSSetShader(receiver.get(), nullptr, 0);
		{
			const ScopedReceiverBindings scope(context.get(), receiver.get(), skinConstants.get(),
				a_bindProfile ? skinSrv.get() : nullptr, constants);
			assert(scope.Bound() == a_bindProfile);
			assert(scope.HairPreviewAuthorized() == (a_bindProfile && constants.hairHeader[0] == kHairPreviewAbi));
			if (scope.Bound()) {
				const ScopedReceiverBindings nested(context.get(), receiver.get(), skinConstants.get(), skinSrv.get(), constants);
				assert(!nested.Bound());
				assert(nested.Result() == BindingResult::kNestedBinding);
			}
			draw(a_expected, a_custom || a_nDotL == 0.4f || a_nDotL == 0.23f);
		}
		winrt::com_ptr<ID3D11Buffer> restoredConstants;
		winrt::com_ptr<ID3D11ShaderResourceView> restoredMarkers;
		context->PSGetConstantBuffers(13, 1, restoredConstants.put());
		context->PSGetShaderResources(69, 1, restoredMarkers.put());
		assert(!restoredConstants && !restoredMarkers);
	};
	const std::array<float, 4> nativeSkin{ 0.125f, 0.25f, 0.375f, 0.5f };
	drawReceiver(0, true, false, 1.0f, nativeSkin);
	drawReceiver(1, true, false, 1.0f, nativeSkin);
	drawReceiver(2, false, false, 1.0f, nativeSkin);
	drawReceiver(2, true, false, 1.0f, nativeSkin, 0);
	drawReceiver(2, true, false, 1.0f, nativeSkin, 0x534B4431, false);
	drawReceiver(2, true, true, 1.0f, nativeSkin);
	drawReceiver(2, true, false, -0.1f, nativeSkin);
	drawReceiver(2, true, false, 0.001f, nativeSkin);
	drawReceiver(2, true, false, 1.0f, { 1.0f, 0.93f, 0.83f, 0.5f });
	drawReceiver(3, true, false, 1.0f, { 1.35f, 1.35f * 0.81f, 1.35f * 0.58f, 0.5f });
	drawReceiver(2, true, false, 0.4f, { 0.5115f, 0.418f, 0.4345f, 0.5f });
	drawReceiver(3, true, false, 0.23f, { 0.03645f, 0.02025f, 0.042525f, 0.5f });
	drawSkin(0, 0.9f, false, 173, 0);
	context->OMSetDepthStencilState(nullptr, 0);
	drawReceiver(3, true, false, 1.0f, nativeSkin);
	drawReceiver(3, true, false, 1.0f, { 1.35f, 1.35f * 0.81f, 1.35f * 0.58f, 0.5f }, kReceiverAbi, true, true);
	drawReceiver(3, true, false, 1.0f, nativeSkin, kReceiverAbi, true, true, false);
	drawReceiver(3, false, false, 1.0f, nativeSkin, kReceiverAbi, true, true);
	drawReceiver(3, true, true, 1.0f, nativeSkin, kReceiverAbi, true, true);
	context->ClearDepthStencilView(ownershipDsv.get(), D3D11_CLEAR_DEPTH, 0, 0);

	ReceiverConstants custom{};
	custom.ramp = { 0.5f, 0.1f, 2.0f, 0.25f };
	custom.lightTint = { 1.0f, 0.5f, 0.25f, 0 };
	custom.shadowTint = { 0.5f, 0.25f, 1.0f, 0 };
	const auto sweep = [&](float a_ndl, std::array<float, 4> a_expected, float a_shadow = 1.0f) {
		drawReceiver(3, true, false, a_ndl, a_expected, kReceiverAbi, true, true, true, &custom, a_shadow);
	};
	sweep(1.0f, { 2.0f, 1.0f, 0.5f, 0.5f });
	sweep(0.2f, { 0.25f, 0.125f, 0.5f, 0.5f });
	sweep(0.5f, { 0.9375f, 0.46875f, 0.78125f, 0.5f });
	sweep(1.0f, { 0.0f, 0.0f, 0.0f, 0.5f }, 0.0f);
	custom.ramp[0] = 0.7f;
	sweep(0.5f, { 0.25f, 0.125f, 0.5f, 0.5f });
	custom.ramp[1] = 0.4f;
	sweep(0.9f, { 1.62768555f, 0.81384277f, 0.64831543f, 0.5f });
	custom.ramp[2] = std::numeric_limits<float>::quiet_NaN();
	sweep(1.0f, nativeSkin);

	ReceiverConstants hair{};
	hair.ramp = { 0.5f, 0.1f, 1.0f, 0.0f };
	hair.lightTint = hair.shadowTint = { 1, 1, 1, 0 };
	hair.hairHeader = { kHairPreviewAbi, std::bit_cast<UINT>(0.5f), std::bit_cast<UINT>(0.75f), std::bit_cast<UINT>(1.0f) };
	hair.hairSettings = { 0.5f, 0.1f, 0, 0 };
	drawReceiver(0, false, false, 0.2f, { 0.0625f, 0.1875f, 0.375f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true);
	drawReceiver(3, true, false, 0.2f, { 0.0625f, 0.1875f, 0.375f, 0.5f }, kReceiverAbi, true, true, false, &hair, 1.0f, true);
	drawReceiver(3, true, false, 1.0f, { 1, 1, 1, 0.5f }, kReceiverAbi, true, true, true, &hair);
	drawReceiver(3, true, false, 0.2f, nativeSkin, kReceiverAbi, true, true, false, &hair);

	hair.hairColorHeader = { 0x48434C31, 1, 0, 0 };
	hair.hairLightTint = { 1, 0.5f, 1, 0 };
	hair.hairColorSettings = { 1, 0.5f, 2, 0 };
	drawReceiver(0, false, false, 0.8f, { 0.125f, 0.125f, 0.375f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true);
	hair.hairColorHeader[2] = 1;
	drawReceiver(0, false, false, 0.2f, { 0.03125f, 0.09375f, 0.1875f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true);
	hair.hairSettings[2] = 0.1f;
	hair.hairSettings[3] = 0.05f;
	drawReceiver(0, false, false, 0.2f, { 0.0625f, 0.1875f, 0.375f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true);
	hair.hairSettings[3] = 0.0f;
	hair.hairColorHeader[1] = 0;
	drawReceiver(0, false, false, 0.2f, { 0.0625f, 0.125f, 0.1875f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true);
	drawReceiver(0, false, false, 0.2f, nativeSkin, kReceiverAbi, true, false, false, &hair);
	hair.hairColorHeader[2] = 0;
	hair.hairColorHeader[3] = 1;
	hair.hairSpecularTint = { 0.25f, 0.5f, 1, 0 };
	drawReceiver(0, false, false, 0.2f, nativeSkin, kReceiverAbi, true, false, false, &hair, 1.0f, true);
	drawReceiver(0, false, false, 0.2f, { 0.0625f, 0.25f, 0.75f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true, true);
	drawReceiver(0, false, false, 0.2f, { 0, 0, 0, 0.5f }, kReceiverAbi, true, false, false, &hair, 0.0f, true, true);

	drawReceiver(0, false, false, 0.2f, nativeSkin);

	hair.hairColorHeader[3] = 0;
	hair.hairSpecularTint[3] = 1.0f;
	drawReceiver(0, false, false, 0.2f, { 0.0625f, 0.0625f, 0.0625f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true, false, true);
	hair.hairSpecularTint[3] = 2.0f;
	drawReceiver(0, false, false, 0.2f, { 0.25f, 0.25f, 0.25f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true, false, true);
	drawReceiver(0, false, false, 0.2f, { 0, 0, 0, 0.5f }, kReceiverAbi, true, false, false, &hair, 0.0f, true, false, true);
	hair.hairSpecularTint[3] = 0.0f;
	drawReceiver(0, false, false, 0.2f, { 0.0625f, 0.0625f, 0.0625f, 0.5f }, kReceiverAbi, true, false, false, &hair, 1.0f, true, false, true);
	drawReceiver(0, false, false, 0.2f, nativeSkin);

	// Match the native D3D11.1 allocation, with an aligned nonzero range.
	std::array<std::uint8_t, 65520> nativeBytes{};
	for (std::size_t i = 0; i < nativeBytes.size(); ++i)
		nativeBytes[i] = static_cast<std::uint8_t>(i % 251);
	D3D11_BUFFER_DESC nativeDesc = skinConstantsDesc;
	nativeDesc.ByteWidth = static_cast<UINT>(nativeBytes.size());
	const D3D11_SUBRESOURCE_DATA nativeData{ nativeBytes.data() };
	winrt::com_ptr<ID3D11Buffer> nativeInstances, nativeReadback;
	assert(SUCCEEDED(device->CreateBuffer(&nativeDesc, &nativeData, nativeInstances.put())));
	nativeDesc.Usage = D3D11_USAGE_STAGING;
	nativeDesc.BindFlags = 0;
	nativeDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	assert(SUCCEEDED(device->CreateBuffer(&nativeDesc, nullptr, nativeReadback.put())));
	const auto rangedContext = context.try_as<ID3D11DeviceContext1>();
	assert(rangedContext);
	const UINT firstConstant = 16, numConstants = 32;
	auto* nativeBinding = nativeInstances.get();
	rangedContext->PSSetConstantBuffers1(13, 1, &nativeBinding, &firstConstant, &numConstants);
	const auto verifyOriginal = [&] {
		winrt::com_ptr<ID3D11Buffer> restored;
		winrt::com_ptr<ID3D11ShaderResourceView> markers;
		UINT first{}, count{};
		rangedContext->PSGetConstantBuffers1(13, 1, restored.put(), &first, &count);
		context->PSGetShaderResources(69, 1, markers.put());
		assert(restored.get() == nativeBinding && first == firstConstant && count == numConstants && !markers);
	};
	verifyOriginal();
	{
		// Keep the marker texture bound for output to force a partial PS binding failure.
		auto* conflictingOutput = skinRtv.get();
		context->OMSetRenderTargets(1, &conflictingOutput, nullptr);
		const ScopedReceiverBindings rejected(context.get(), receiver.get(), skinConstants.get(), skinSrv.get(), {});
		assert(rejected.Result() == BindingResult::kMarkerReadbackMismatch && rejected.WillRestore());
		context->OMSetRenderTargets(0, nullptr, nullptr);
	}
	verifyOriginal();
	{
		const ScopedReceiverBindings borrowed(context.get(), receiver.get(), skinConstants.get(), skinSrv.get(), {});
		assert(borrowed.Bound());
		const ScopedReceiverBindings nested(context.get(), receiver.get(), skinConstants.get(), skinSrv.get(), {});
		assert(nested.Result() == BindingResult::kNestedBinding && !nested.WillRestore());
		winrt::com_ptr<ID3D11Buffer> boundReceiver;
		winrt::com_ptr<ID3D11ShaderResourceView> boundMarkers;
		context->PSGetConstantBuffers(13, 1, boundReceiver.put());
		context->PSGetShaderResources(69, 1, boundMarkers.put());
		assert(boundReceiver.get() == skinConstants.get() && boundMarkers.get() == skinSrv.get());
		draw(nativeSkin);
	}
	verifyOriginal();
	context->CopyResource(nativeReadback.get(), nativeInstances.get());
	D3D11_MAPPED_SUBRESOURCE nativeMapping{};
	assert(SUCCEEDED(context->Map(nativeReadback.get(), 0, D3D11_MAP_READ, 0, &nativeMapping)));
	assert(std::equal(nativeBytes.begin(), nativeBytes.end(), static_cast<const std::uint8_t*>(nativeMapping.pData)));
	context->Unmap(nativeReadback.get(), 0);
	nativeBinding = nullptr;
	context->PSSetConstantBuffers(13, 1, &nativeBinding);

	// The shipped green-channel variant reads the real RG8 writer output.
	drawSkin(1, 0.8f, false, 173, 255);
	context->OMSetDepthStencilState(nullptr, 0);
	const D3D_SHADER_MACRO skinCoverageDefines[] = { { "F4SRF_SKIN_COVERAGE", "1" }, {} };
	winrt::com_ptr<ID3DBlob> skinCoverageCode, skinCoverageErrors;
	assert(SUCCEEDED(D3DCompileFromFile(coveragePath.c_str(), skinCoverageDefines, D3D_COMPILE_STANDARD_FILE_INCLUDE,
		"main", "cs_5_0", D3DCOMPILE_WARNINGS_ARE_ERRORS, 0, skinCoverageCode.put(), skinCoverageErrors.put())));
	winrt::com_ptr<ID3D11ComputeShader> skinCoverageShader;
	assert(SUCCEEDED(device->CreateComputeShader(skinCoverageCode->GetBufferPointer(), skinCoverageCode->GetBufferSize(),
		nullptr, skinCoverageShader.put())));
	coverageSource = skinSrv.get();
	coverageTarget = coverageUav.get();
	context->CSSetShader(skinCoverageShader.get(), nullptr, 0);
	context->CSSetShaderResources(0, 1, &coverageSource);
	context->CSSetUnorderedAccessViews(0, 1, &coverageTarget, nullptr);
	context->Dispatch(1, 1, 1);
	coverageSource = nullptr;
	coverageTarget = nullptr;
	context->CSSetShader(nullptr, nullptr, 0);
	context->CSSetShaderResources(0, 1, &coverageSource);
	context->CSSetUnorderedAccessViews(0, 1, &coverageTarget, nullptr);
	context->CopyResource(coverageReadback.get(), coverageOutput.get());
	assert(SUCCEEDED(context->Map(coverageReadback.get(), 0, D3D11_MAP_READ, 0, &coverageMapping)));
	coverageBytes = static_cast<const std::uint8_t*>(coverageMapping.pData);
	assert(coverageBytes[1] > 200 && coverageBytes[5] < 20);
	context->Unmap(coverageReadback.get(), 0);
}
