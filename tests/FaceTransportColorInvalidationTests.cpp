#include "Render/FaceTransportColorInvalidation.h"
#include "Render/FaceTransportOutputStateWitness.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif

#include <cassert>
#include <cstring>
#include <d3dcompiler.h>

namespace
{
	using namespace cs::engine::face_transport;
	constexpr UINT kWidth = 8;
	constexpr UINT kHeight = 4;

	winrt::com_ptr<ID3DBlob> Compile(const char* a_source, const char* a_profile)
	{
		winrt::com_ptr<ID3DBlob> code;
		winrt::com_ptr<ID3DBlob> errors;
		assert(SUCCEEDED(D3DCompile(a_source, std::strlen(a_source), nullptr, nullptr, nullptr, "main", a_profile, 0, 0, code.put(), errors.put())));
		return code;
	}

	struct Target
	{
		winrt::com_ptr<ID3D11Texture2D> texture;
		winrt::com_ptr<ID3D11RenderTargetView> rtv;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
	};

	Target MakeTarget(ID3D11Device* a_device)
	{
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = kWidth;
		desc.Height = kHeight;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		Target target;
		assert(SUCCEEDED(a_device->CreateTexture2D(&desc, nullptr, target.texture.put())));
		assert(SUCCEEDED(a_device->CreateRenderTargetView(target.texture.get(), nullptr, target.rtv.put())));
		assert(SUCCEEDED(a_device->CreateShaderResourceView(target.texture.get(), nullptr, target.srv.put())));
		return target;
	}
}

int main()
{
	using namespace cs::engine::face_transport;
	winrt::com_ptr<ID3D11Device> device;
	winrt::com_ptr<ID3D11DeviceContext> context;
	assert(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put())));

	const auto vsCode = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0.5, 1); }", "vs_5_0");
	const auto oldCode = Compile("float4 main() : SV_Target0 { return float4(1,0,0,0); }", "ps_5_0");
	// A deliberately controlled coverage shader for the OM state contract.
	// Runtime terrain depth projection is covered by the shared HLSL function,
	// not claimed to be exercised by this synthetic geometry fixture.
	const auto invalidateCode = Compile("float4 main(float4 p : SV_Position) : SV_Target6 { if(p.x >= 4) discard; return 0; }", "ps_5_0");
	winrt::com_ptr<ID3D11VertexShader> vs;
	winrt::com_ptr<ID3D11PixelShader> oldPS;
	winrt::com_ptr<ID3D11PixelShader> invalidatePS;
	assert(SUCCEEDED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, vs.put())));
	assert(SUCCEEDED(device->CreatePixelShader(oldCode->GetBufferPointer(), oldCode->GetBufferSize(), nullptr, oldPS.put())));
	assert(SUCCEEDED(device->CreatePixelShader(invalidateCode->GetBufferPointer(), invalidateCode->GetBufferSize(), nullptr, invalidatePS.put())));

	const auto other = MakeTarget(device.get());
	const auto marker = MakeTarget(device.get());
	const auto objectDepth = MakeTarget(device.get());
	const float white[4]{ 1, 1, 1, 1 };
	const float blue[4]{ 0, 0, 1, 1 };
	context->ClearRenderTargetView(marker.rtv.get(), white);
	context->ClearRenderTargetView(other.rtv.get(), blue);

	D3D11_TEXTURE2D_DESC depthDesc{};
	depthDesc.Width = kWidth;
	depthDesc.Height = kHeight;
	depthDesc.MipLevels = 1;
	depthDesc.ArraySize = 1;
	depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	depthDesc.SampleDesc.Count = 1;
	depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
	winrt::com_ptr<ID3D11Texture2D> depthTexture;
	winrt::com_ptr<ID3D11DepthStencilView> dsv;
	assert(SUCCEEDED(device->CreateTexture2D(&depthDesc, nullptr, depthTexture.put())));
	assert(SUCCEEDED(device->CreateDepthStencilView(depthTexture.get(), nullptr, dsv.put())));
	context->ClearDepthStencilView(dsv.get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.25f, 77);

	const std::array<ID3D11RenderTargetView*, 7> targets{ other.rtv.get(), nullptr, nullptr, nullptr, nullptr, nullptr, marker.rtv.get() };
	context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), dsv.get());
	context->VSSetShader(vs.get(), nullptr, 0);
	context->PSSetShader(oldPS.get(), nullptr, 0);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(kWidth), static_cast<float>(kHeight), 0, 1 };
	context->RSSetViewports(1, &vp);
	D3D11_RASTERIZER_DESC rasterDesc{};
	rasterDesc.FillMode = D3D11_FILL_SOLID;
	rasterDesc.CullMode = D3D11_CULL_NONE;
	rasterDesc.DepthClipEnable = TRUE;
	winrt::com_ptr<ID3D11RasterizerState> raster;
	assert(SUCCEEDED(device->CreateRasterizerState(&rasterDesc, raster.put())));
	context->RSSetState(raster.get());

	const auto blendDesc = ColorInvalidationBlendDesc();
	const auto invalidationDepthDesc = ColorInvalidationDepthDesc();
	winrt::com_ptr<ID3D11BlendState> blend;
	winrt::com_ptr<ID3D11DepthStencilState> invalidationDepth;
	assert(SUCCEEDED(device->CreateBlendState(&blendDesc, blend.put())));
	assert(SUCCEEDED(device->CreateDepthStencilState(&invalidationDepthDesc, invalidationDepth.put())));
	auto originalDepthDesc = invalidationDepthDesc;
	originalDepthDesc.DepthEnable = TRUE;
	originalDepthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	originalDepthDesc.DepthFunc = D3D11_COMPARISON_NEVER;
	winrt::com_ptr<ID3D11DepthStencilState> originalDepth;
	assert(SUCCEEDED(device->CreateDepthStencilState(&originalDepthDesc, originalDepth.put())));
	context->OMSetDepthStencilState(originalDepth.get(), 37);
	const float originalBlendFactor[4]{ 0.25f, 0.5f, 0.75f, 1.0f };
	context->OMSetBlendState(nullptr, originalBlendFactor, 0xFFFFFFFFu);

	// Inspect real WARP bindings; a candidate does not imply the PS writes RT6.
	assert(ReadOutputStateWitness(nullptr, oldPS.get(), marker.rtv.get()) == OutputStateWitness::kInvalidInput);
	assert(ReadOutputStateWitness(context.get(), invalidatePS.get(), marker.rtv.get()) == OutputStateWitness::kPixelShaderMismatch);
	assert(ReadOutputStateWitness(context.get(), oldPS.get(), other.rtv.get()) == OutputStateWitness::kTargetMismatch);
	assert(ReadOutputStateWitness(context.get(), oldPS.get(), marker.rtv.get()) == OutputStateWitness::kCandidate);
	context->OMSetBlendState(nullptr, originalBlendFactor, 0);
	assert(ReadOutputStateWitness(context.get(), oldPS.get(), marker.rtv.get()) == OutputStateWitness::kSampleMask);

	const auto makeBlend = [&](const D3D11_BLEND_DESC& a_desc) {
		winrt::com_ptr<ID3D11BlendState> state;
		assert(SUCCEEDED(device->CreateBlendState(&a_desc, state.put())));
		return state;
	};
	const auto observe = [&](ID3D11BlendState* a_state, OutputStateWitness a_expected) {
		context->OMSetBlendState(a_state, originalBlendFactor, 0xFFFFFFFFu);
		assert(ReadOutputStateWitness(context.get(), oldPS.get(), marker.rtv.get()) == a_expected);
	};
	observe(blend.get(), OutputStateWitness::kCandidate);
	auto maskedDesc = blendDesc;
	maskedDesc.RenderTarget[6].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED;
	const auto maskedBlend = makeBlend(maskedDesc);
	observe(maskedBlend.get(), OutputStateWitness::kWriteMask);
	auto sharedDesc = blendDesc;
	sharedDesc.IndependentBlendEnable = FALSE;
	sharedDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	const auto sharedBlend = makeBlend(sharedDesc);
	observe(sharedBlend.get(), OutputStateWitness::kCandidate);
	sharedDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED;
	const auto sharedMaskedBlend = makeBlend(sharedDesc);
	observe(sharedMaskedBlend.get(), OutputStateWitness::kWriteMask);
	auto preserveDesc = blendDesc;
	preserveDesc.RenderTarget[6].BlendEnable = TRUE;
	preserveDesc.RenderTarget[6].SrcBlend = D3D11_BLEND_ZERO;
	preserveDesc.RenderTarget[6].DestBlend = D3D11_BLEND_ONE;
	const auto preserveBlend = makeBlend(preserveDesc);
	observe(preserveBlend.get(), OutputStateWitness::kBlendEnabled);
	auto alphaDesc = blendDesc;
	alphaDesc.AlphaToCoverageEnable = TRUE;
	const auto alphaBlend = makeBlend(alphaDesc);
	observe(alphaBlend.get(), OutputStateWitness::kAlphaToCoverage);
	context->OMSetBlendState(nullptr, originalBlendFactor, 0xFFFFFFFFu);

	D3D11_BUFFER_DESC cbDesc{};
	cbDesc.ByteWidth = 16;
	cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	winrt::com_ptr<ID3D11Buffer> cb;
	assert(SUCCEEDED(device->CreateBuffer(&cbDesc, nullptr, cb.put())));
	auto* constants = cb.get();
	auto* depthSRV = objectDepth.srv.get();
	context->PSSetConstantBuffers(8, 1, &constants);
	context->PSSetShaderResources(55, 1, &depthSRV);

	ColorInvalidationRequest request{ context.get(), marker.rtv.get(), invalidatePS.get(), blend.get(), invalidationDepth.get(), depthSRV, constants };
	auto wrong = request;
	wrong.target = other.rtv.get();
	unsigned draws = 0;
	const auto draw = [&]() noexcept {
		++draws;
		context->Draw(3, 0);
	};
	assert(!ExecuteColorInvalidation(wrong, draw));
	assert(draws == 0);
	assert(ExecuteColorInvalidation(request, draw));
	assert(draws == 1);

	winrt::com_ptr<ID3D11PixelShader> restoredPS;
	context->PSGetShader(restoredPS.put(), nullptr, nullptr);
	assert(restoredPS.get() == oldPS.get());
	winrt::com_ptr<ID3D11BlendState> restoredBlend;
	float restoredFactor[4]{};
	UINT restoredMask = 0;
	context->OMGetBlendState(restoredBlend.put(), restoredFactor, &restoredMask);
	assert(!restoredBlend && restoredMask == 0xFFFFFFFFu);
	for (std::size_t i = 0; i < 4; ++i)
		assert(restoredFactor[i] == originalBlendFactor[i]);
	winrt::com_ptr<ID3D11DepthStencilState> restoredDepth;
	UINT restoredRef = 0;
	context->OMGetDepthStencilState(restoredDepth.put(), &restoredRef);
	assert(restoredDepth.get() == originalDepth.get() && restoredRef == 37);
	context->OMSetRenderTargets(0, nullptr, nullptr);

	D3D11_TEXTURE2D_DESC stagingDesc{};
	marker.texture->GetDesc(&stagingDesc);
	stagingDesc.Usage = D3D11_USAGE_STAGING;
	stagingDesc.BindFlags = 0;
	stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	winrt::com_ptr<ID3D11Texture2D> staging;
	assert(SUCCEEDED(device->CreateTexture2D(&stagingDesc, nullptr, staging.put())));
	const auto verify = [&](ID3D11Texture2D* a_texture, bool a_marker, unsigned char a_leftR = 255, unsigned char a_leftGB = 0) {
		context->CopyResource(staging.get(), a_texture);
		D3D11_MAPPED_SUBRESOURCE mapped{};
		assert(SUCCEEDED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
		for (UINT y = 0; y < kHeight; ++y) {
			const auto* row = static_cast<const unsigned char*>(mapped.pData) + mapped.RowPitch * y;
			for (UINT x = 0; x < kWidth; ++x) {
				const auto* p = row + x * 4;
				const unsigned char expectedGB = x < 4 ? a_leftGB : 255;
				if (a_marker)
					assert(p[0] == (x < 4 ? a_leftR : 255) && p[1] == expectedGB && p[2] == expectedGB && p[3] == 255);
				else
					assert(p[0] == 0 && p[1] == 0 && p[2] == 255 && p[3] == 255);
			}
		}
		context->Unmap(staging.get(), 0);
	};
	verify(marker.texture.get(), true);
	verify(other.texture.get(), false);

	// Deliberately leave a stale marker behind using the rejected OM states.
	// The very same zero-output shader clears G/B under the accepted state.
	const auto verifyWriter = [&](ID3D11BlendState* a_state, OutputStateWitness a_expected, unsigned char a_leftR, unsigned char a_leftGB) {
		context->ClearRenderTargetView(marker.rtv.get(), white);
		context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), dsv.get());
		context->PSSetShader(invalidatePS.get(), nullptr, 0);
		context->OMSetDepthStencilState(invalidationDepth.get(), 0);
		context->OMSetBlendState(a_state, originalBlendFactor, 0xFFFFFFFFu);
		assert(ReadOutputStateWitness(context.get(), invalidatePS.get(), marker.rtv.get()) == a_expected);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		verify(marker.texture.get(), true, a_leftR, a_leftGB);
	};
	verifyWriter(blend.get(), OutputStateWitness::kCandidate, 255, 0);
	verifyWriter(maskedBlend.get(), OutputStateWitness::kWriteMask, 0, 255);
	verifyWriter(preserveBlend.get(), OutputStateWitness::kBlendEnabled, 255, 255);
}
