#include "../features/FaceSDF/src/FaceSdfContract.h"
#include "Render/EffectDecalPreservationContract.h"
#include "Render/EffectDecalShaderMetadata.h"
#include "Render/ExactDrawCOMBoundary.h"
#include "Render/ExactDrawWriterToken.h"
#include "Render/FaceTransportColorInvalidation.h"
#include "Render/FaceTransportOutputStateWitness.h"
#include "Render/ImmediateTerrainDraw.h"
#include "Render/TerrainColorMarkerBlend.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif

#include <cassert>
#include <cmath>
#include <cstring>
#include <d3dcompiler.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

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
	// E3: actual WARP draws with the observed shared RGB blend states.
	// Synthetic shaders and textures, not a replay of the engine Effect shader.
	void VerifyEffectDecalPreservation(ID3D11Device* a_device, ID3D11DeviceContext* a_context, ID3D11VertexShader* a_vs)
	{
		const auto colorCode = Compile("float4 main() : SV_Target0 { return float4(0.5,0.5,0.5,0.5); }", "ps_5_0");
		const auto payloadCode = Compile("struct O { float4 color : SV_Target0; float4 marker : SV_Target6; }; O main() { O o; o.color=float4(0.5,0.5,0.5,0.5); o.marker=float4(0,0,0,1); return o; }", "ps_5_0");
		const auto depthCode = Compile("struct O { float4 color : SV_Target0; float depth : SV_Depth; }; O main() { O o; o.color=1; o.depth=0.1; return o; }", "ps_5_0");
		const auto uavCode = Compile("RWTexture2D<float4> dst : register(u1); float4 main() : SV_Target0 { dst[uint2(0,0)]=1; return 1; }", "ps_5_0");
		const auto colorOnly = [](ID3DBlob* a_code) {
			return HasColorOnlyPixelSignature(a_code->GetBufferPointer(), a_code->GetBufferSize());
		};
		assert(colorOnly(colorCode.get()));
		assert(!colorOnly(payloadCode.get()) && !colorOnly(depthCode.get()) && !colorOnly(uavCode.get()));
		assert(!HasColorOnlyPixelSignature(nullptr, 0));
		winrt::com_ptr<ID3D11PixelShader> colorPS;
		winrt::com_ptr<ID3D11PixelShader> payloadPS;
		assert(SUCCEEDED(a_device->CreatePixelShader(colorCode->GetBufferPointer(), colorCode->GetBufferSize(), nullptr, colorPS.put())));
		assert(SUCCEEDED(a_device->CreatePixelShader(payloadCode->GetBufferPointer(), payloadCode->GetBufferSize(), nullptr, payloadPS.put())));
		assert(ReadEffectPixelSignature(nullptr) == EffectPixelSignature::kUnknown);
		assert(ReadEffectPixelSignature(colorPS.get()) == EffectPixelSignature::kUnknown);
		assert(ReadEffectPixelSignature(payloadPS.get()) == EffectPixelSignature::kUnknown);
		assert(AttachEffectPixelSignature(colorPS.get(), colorCode->GetBufferPointer(), colorCode->GetBufferSize()));
		assert(AttachEffectPixelSignature(payloadPS.get(), payloadCode->GetBufferPointer(), payloadCode->GetBufferSize()));
		assert(ReadEffectPixelSignature(colorPS.get()) == EffectPixelSignature::kColorOnly);
		assert(ReadEffectPixelSignature(payloadPS.get()) == EffectPixelSignature::kRejected);
		const std::uint32_t invalidSignature = 99;
		assert(SUCCEEDED(payloadPS->SetPrivateData(kEffectPixelSignatureKey, sizeof(invalidSignature), &invalidSignature)));
		assert(ReadEffectPixelSignature(payloadPS.get()) == EffectPixelSignature::kUnknown);
		const unsigned char shortSignature = 2;
		assert(SUCCEEDED(payloadPS->SetPrivateData(kEffectPixelSignatureKey, sizeof(shortSignature), &shortSignature)));
		assert(ReadEffectPixelSignature(payloadPS.get()) == EffectPixelSignature::kUnknown);
		assert(AttachEffectPixelSignature(payloadPS.get(), payloadCode->GetBufferPointer(), payloadCode->GetBufferSize()));

		std::array<Target, 8> colors;
		std::array<ID3D11RenderTargetView*, 8> targets{};
		for (std::size_t i = 0; i < colors.size(); ++i) {
			colors[i] = MakeTarget(a_device);
			targets[i] = colors[i].rtv.get();
		}
		D3D11_TEXTURE2D_DESC depthDesc{};
		depthDesc.Width = kWidth;
		depthDesc.Height = kHeight;
		depthDesc.MipLevels = 1;
		depthDesc.ArraySize = 1;
		depthDesc.Format = DXGI_FORMAT_R24G8_TYPELESS;
		depthDesc.SampleDesc.Count = 1;
		depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		winrt::com_ptr<ID3D11Texture2D> depth;
		assert(SUCCEEDED(a_device->CreateTexture2D(&depthDesc, nullptr, depth.put())));
		D3D11_DEPTH_STENCIL_VIEW_DESC viewDesc{};
		viewDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		viewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		winrt::com_ptr<ID3D11DepthStencilView> dsv;
		assert(SUCCEEDED(a_device->CreateDepthStencilView(depth.get(), &viewDesc, dsv.put())));

		// Snapshot every texel, including the packed depth/stencil resource.
		const auto read = [&](ID3D11Texture2D* a_texture) {
			D3D11_TEXTURE2D_DESC desc{};
			a_texture->GetDesc(&desc);
			desc.Usage = D3D11_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			winrt::com_ptr<ID3D11Texture2D> staging;
			assert(SUCCEEDED(a_device->CreateTexture2D(&desc, nullptr, staging.put())));
			a_context->CopyResource(staging.get(), a_texture);
			D3D11_MAPPED_SUBRESOURCE mapped{};
			assert(SUCCEEDED(a_context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
			std::array<std::uint32_t, kWidth * kHeight> pixels{};
			for (UINT y = 0; y < kHeight; ++y)
				std::memcpy(pixels.data() + y * kWidth, static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch, kWidth * sizeof(std::uint32_t));
			a_context->Unmap(staging.get(), 0);
			return pixels;
		};
		D3D11_BUFFER_DESC cbDesc{};
		cbDesc.ByteWidth = 256;
		cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		winrt::com_ptr<ID3D11Buffer> cb;
		assert(SUCCEEDED(a_device->CreateBuffer(&cbDesc, nullptr, cb.put())));
		auto* buffer = cb.get();
		a_context->PSSetConstantBuffers(12, 1, &buffer);
		a_context->VSSetShader(a_vs, nullptr, 0);
		a_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		const D3D11_VIEWPORT vp{ 0, 0, static_cast<float>(kWidth), static_cast<float>(kHeight), 0, 1 };
		a_context->RSSetViewports(1, &vp);

		const auto exercise = [&](D3D11_BLEND a_dest, bool a_writeDepth, bool a_writePayload) {
			a_context->OMSetRenderTargets(0, nullptr, nullptr);
			const float albedo[4]{ 0.25f, 0.25f, 0.25f, 1 };
			const float marker[4]{ 1, 0.5f, 1, 1 };
			for (std::size_t i = 0; i < colors.size(); ++i) {
				const float other[4]{ 0.125f * static_cast<float>(i), 0.25f, 0.75f, 1 };
				const auto* clearColor = i == 6 ? marker : other;
				a_context->ClearRenderTargetView(targets[i], i == 0 ? albedo : clearColor);
			}
			a_context->ClearDepthStencilView(dsv.get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.75f, 77);
			std::array<std::array<std::uint32_t, kWidth * kHeight>, 8> before{};
			for (std::size_t i = 0; i < colors.size(); ++i)
				before[i] = read(colors[i].texture.get());
			const auto beforeDepth = read(depth.get());

			D3D11_BLEND_DESC blendDesc{};
			auto& target = blendDesc.RenderTarget[0];
			target.BlendEnable = TRUE;
			target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
			target.DestBlend = a_dest;
			target.BlendOp = D3D11_BLEND_OP_ADD;
			target.SrcBlendAlpha = D3D11_BLEND_ONE;
			target.DestBlendAlpha = D3D11_BLEND_ZERO;
			target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
			target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
			winrt::com_ptr<ID3D11BlendState> blend;
			assert(SUCCEEDED(a_device->CreateBlendState(&blendDesc, blend.put())));
			D3D11_DEPTH_STENCIL_DESC dsDesc{};
			dsDesc.DepthEnable = TRUE;
			dsDesc.DepthWriteMask = a_writeDepth ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
			dsDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
			winrt::com_ptr<ID3D11DepthStencilState> ds;
			assert(SUCCEEDED(a_device->CreateDepthStencilState(&dsDesc, ds.put())));
			a_context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), dsv.get());
			a_context->OMSetBlendState(blend.get(), nullptr, 0xFFFFFFFFu);
			a_context->OMSetDepthStencilState(ds.get(), 0);
			auto* ps = a_writePayload ? payloadPS.get() : colorPS.get();
			a_context->PSSetShader(ps, nullptr, 0);

			const auto producer = ReadProducerWitness(a_context, kWidth, kHeight, 1);
			assert(producer.Valid());
			const auto scope = ReadWriterScope(a_context, producer, colors[6].rtv.get(), kWidth, kHeight);
			const auto om = ReadWriterOMState(a_context, ps);
			const bool signature = ReadEffectPixelSignature(ps) == EffectPixelSignature::kColorOnly;
			const bool expected = !a_writeDepth && !a_writePayload;
			assert(IsEffectDecalOMCandidate(signature, scope, om) == expected);
			assert(IsEffectDecalPreservationCandidate(true, signature, true, scope, om) == expected);
			assert(!IsEffectDecalPreservationCandidate(false, signature, true, scope, om));
			assert(!IsEffectDecalPreservationCandidate(true, false, true, scope, om));
			auto rejectedScope = scope;
			rejectedScope.target0IsAlbedo = false;
			assert(!IsEffectDecalPreservationCandidate(true, signature, true, rejectedScope, om));
			rejectedScope = scope;
			rejectedScope.exactDepth = false;
			assert(!IsEffectDecalPreservationCandidate(true, signature, true, rejectedScope, om));
			rejectedScope = scope;
			rejectedScope.exactPayloadSlot6 = false;
			assert(!IsEffectDecalPreservationCandidate(true, signature, true, rejectedScope, om));
			assert(!IsEffectDecalPreservationCandidate(true, signature, false, scope, om));
			auto rejectedOM = om;
			rejectedOM.pixelMatches = false;
			assert(!IsEffectDecalPreservationCandidate(true, signature, true, scope, rejectedOM));
			rejectedOM = om;
			rejectedOM.stencilEnabled = true;
			assert(!IsEffectDecalPreservationCandidate(true, signature, true, scope, rejectedOM));
			rejectedOM = om;
			rejectedOM.logicSlots = 1;
			assert(!IsEffectDecalPreservationCandidate(true, signature, true, scope, rejectedOM));
			a_context->Draw(3, 0);
			a_context->OMSetRenderTargets(0, nullptr, nullptr);
			const auto afterAlbedo = read(colors[0].texture.get());
			for (const auto pixel : afterAlbedo) {
				const auto expectedRGB = a_dest == D3D11_BLEND_ONE ? 128 : 96;
				for (unsigned shift : { 0u, 8u, 16u }) {
					const auto channel = static_cast<int>((pixel >> shift) & 0xFFu);
					assert(channel >= expectedRGB - 1 && channel <= expectedRGB + 1);
				}
				assert((pixel >> 24) == 255u);
			}
			assert(afterAlbedo != before[0]);
			for (std::size_t i = 1; i < colors.size(); ++i) {
				const auto after = read(colors[i].texture.get());
				assert((after == before[i]) == !(i == 6 && a_writePayload));
			}
			assert((read(depth.get()) == beforeDepth) == !a_writeDepth);
		};
		exercise(D3D11_BLEND_INV_SRC_ALPHA, false, false);
		exercise(D3D11_BLEND_ONE, false, false);
		exercise(D3D11_BLEND_INV_SRC_ALPHA, true, false);
		exercise(D3D11_BLEND_INV_SRC_ALPHA, false, true);
	}

}

int main(int argc, char** argv)
{
	assert(argc == 2);
	{
		using cs::engine::face_transport::ImmediateTerrainQueue;
		ImmediateTerrainQueue<int> ready;
		assert(!ready.InvalidateCaptured());
		assert(ready.BeginFlush());
		assert(ready.Queue(42));
		ready.EndFlush();
		const auto request = ready.Take(true);
		assert(request && *request == 42);
		assert(ready.Complete(true));
		assert(!ready.BeginFlush());
		assert(!ready.Take(true));

		ImmediateTerrainQueue<int> wrongSite;
		assert(wrongSite.BeginFlush());
		assert(wrongSite.Queue(7));
		wrongSite.EndFlush();
		assert(!wrongSite.Take(false));
		assert(!wrongSite.Take(true));

		ImmediateTerrainQueue<int> repeated;
		assert(repeated.BeginFlush());
		assert(repeated.Queue(7));
		assert(!repeated.Queue(8));
		repeated.EndFlush();
		assert(!repeated.Take(true));

		ImmediateTerrainQueue<int> nested;
		assert(nested.BeginFlush());
		assert(nested.Queue(9));
		nested.EndFlush();
		assert(nested.Take(true));
		assert(nested.Reject());
		assert(!nested.Complete(true));

		ImmediateTerrainQueue<int> changed;
		assert(changed.BeginFlush());
		assert(changed.Queue(9));
		assert(changed.InvalidateCaptured());
		changed.EndFlush();
		assert(!changed.Take(true));
	}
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
	{
		// Real D3D11 COM reference, using a separate synthetic PS.
		using namespace exact_draw;
		using ShaderRef = winrt::com_ptr<ID3D11PixelShader>;
		using Scope = WriterTokenScope<ShaderRef>;
		const auto code = Compile("float4 main() : SV_Target0 { return float4(0.125,0.25,0.5,1); }", "ps_5_0");
		ShaderRef shader;
		assert(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.put())));
		const auto* expected = shader.get();
		const WritingLease lease{ context.get(), marker.rtv.get(), 1, 1, 0 };
		Scope scope(ImmediateRoute::kDynamic);
		const auto ticket = Scope::BeginFlush(lease);
		assert(ticket);
		ShaderRef owned;
		owned.copy_from(shader.get());
		assert(Scope::FinishFlush(*ticket, { lease, WriterObservationKind::kPrepassCandidate, std::move(owned), 0, 1, true }));
		shader = nullptr;
		const auto token = Scope::Take(Site::kDynamic, Method::kDrawIndexed, lease);
		assert(token && token->expectedPS.get() == expected);
		winrt::com_ptr<ID3D11Device> owner;
		token->expectedPS->GetDevice(owner.put());
		assert(owner.get() == device.get());
		assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, lease));
	}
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
	// Exercise the captured ABI predecessors against real WARP rendering.
	// No WARP object or global vtable is modified by this fixture.
	{
		using namespace exact_draw;
		const auto originals = ReadCOMDrawTargets(context.get());
		assert(originals.Valid());
		assert(!ReadCOMDrawTargets(nullptr).Valid());
		const std::array<UINT, 4> indices{ 99, 1, 2, 3 };
		D3D11_BUFFER_DESC indexDesc{};
		indexDesc.ByteWidth = sizeof(indices);
		indexDesc.Usage = D3D11_USAGE_IMMUTABLE;
		indexDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
		D3D11_SUBRESOURCE_DATA indexData{};
		indexData.pSysMem = indices.data();
		winrt::com_ptr<ID3D11Buffer> indexBuffer;
		assert(SUCCEEDED(device->CreateBuffer(&indexDesc, &indexData, indexBuffer.put())));
		context->IASetIndexBuffer(indexBuffer.get(), DXGI_FORMAT_R32_UINT, 0);
		for (const auto method : { Method::kDraw, Method::kDrawIndexed, Method::kDrawIndexedInstanced }) {
			context->ClearRenderTargetView(marker.rtv.get(), white);
			context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), dsv.get());
			context->PSSetShader(invalidatePS.get(), nullptr, 0);
			context->OMSetDepthStencilState(invalidationDepth.get(), 0);
			context->OMSetBlendState(blend.get(), originalBlendFactor, 0xFFFFFFFFu);
			unsigned observed = 0;
			const auto observeCOMDraw = [&](ID3D11DeviceContext* a_context, std::uintptr_t a_target, std::uintptr_t a_caller, Method a_method) noexcept {
				assert(a_context == context.get() && a_target && a_caller == 0x1234 && a_method == method);
				assert(ReadOutputStateWitness(a_context, invalidatePS.get(), marker.rtv.get()) == OutputStateWitness::kCandidate);
				++observed;
			};
			switch (method) {
			case Method::kDraw:
				ForwardCOMDraw(originals.draw, context.get(), 0x1234, 3, 0, observeCOMDraw);
				break;
			case Method::kDrawIndexed:
				ForwardCOMDrawIndexed(originals.indexed, context.get(), 0x1234, 3, 1, -1, observeCOMDraw);
				break;
			case Method::kDrawIndexedInstanced:
				ForwardCOMDrawIndexedInstanced(originals.instanced, context.get(), 0x1234, 3, 1, 1, -1, 7, observeCOMDraw);
				break;
			}
			assert(observed == 1);
			context->OMSetRenderTargets(0, nullptr, nullptr);
			verify(marker.texture.get(), true, 255, 0);
		}
		context->IASetIndexBuffer(nullptr, DXGI_FORMAT_R32_UINT, 0);
		assert(ReadCOMDrawTargets(context.get()).table == originals.table);
	}
	// WARP test of native color attenuation at the accepted ramp boundary.
	// The synthetic PS writes the same RT6 values as a terrain color draw.
	{
		auto legacy = ColorInvalidationBlendDesc();
		auto& rt6 = legacy.RenderTarget[6];
		rt6.BlendEnable = TRUE;
		rt6.SrcBlend = D3D11_BLEND_SRC_ALPHA;
		rt6.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
		rt6.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED;
		const auto legacyState = makeBlend(legacy);
		const auto nativeState = makeBlend(TerrainColorMarkerBlendDesc(legacy));
		const auto rampCode = Compile(
			"float4 main(float4 p : SV_Position) : SV_Target6 {"
			" float alpha = (p.x < 1) ? 0.0 : (p.x < 2) ? 0.0039 : (p.x < 3) ? 1.0/255.0 :"
			" (p.x < 4) ? 0.004 : (p.x < 5) ? 0.1 : (p.x < 6) ? 0.5 : (p.x < 7) ? 0.999 : 1.0;"
			" if (alpha < 1.0/255.0 || alpha >= 1.0) discard; return float4(0.25,0,0,alpha); }",
			"ps_5_0");
		winrt::com_ptr<ID3D11PixelShader> rampPS;
		assert(SUCCEEDED(device->CreatePixelShader(rampCode->GetBufferPointer(), rampCode->GetBufferSize(), nullptr, rampPS.put())));
		const auto renderRamp = [&](ID3D11BlendState* a_state, const float* a_clear) {
			context->ClearRenderTargetView(marker.rtv.get(), a_clear);
			context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), dsv.get());
			context->OMSetDepthStencilState(invalidationDepth.get(), 0);
			context->OMSetBlendState(a_state, originalBlendFactor, 0xFFFFFFFFu);
			context->PSSetShader(rampPS.get(), nullptr, 0);
			context->Draw(3, 0);
			context->OMSetRenderTargets(0, nullptr, nullptr);
			context->CopyResource(staging.get(), marker.texture.get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			assert(SUCCEEDED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
			std::array<std::array<unsigned char, 4>, kWidth * kHeight> pixels{};
			for (UINT y = 0; y < kHeight; ++y)
				std::memcpy(pixels.data() + y * kWidth, static_cast<const unsigned char*>(mapped.pData) + mapped.RowPitch * y, kWidth * 4);
			context->Unmap(staging.get(), 0);
			return pixels;
		};
		const float initial[4]{ 0.8f, 0.6f, 1.0f, 0.4f };
		const auto legacyPixels = renderRamp(legacyState.get(), initial);
		const auto nativePixels = renderRamp(nativeState.get(), initial);
		for (UINT y = 0; y < kHeight; ++y) {
			for (UINT x = 0; x < kWidth; ++x) {
				const auto& before = legacyPixels[y * kWidth + x];
				const auto& after = nativePixels[y * kWidth + x];
				assert(before[0] == after[0] && before[3] == after[3] && after[3] == 102);
				assert(before[2] == 255);
				if (x >= 2 && x <= 6)
					assert(after[2] < 255 && after[1] <= before[1]);
				else
					assert(after == before);
			}
		}
		const float alreadyInvalid[4]{ 0.8f, 0.6f, 254.0f / 255.0f, 0.4f };
		const auto invalidPixels = renderRamp(nativeState.get(), alreadyInvalid);
		for (const auto& pixel : invalidPixels)
			assert(pixel[2] <= 254);
	}
	VerifyEffectDecalPreservation(device.get(), context.get(), vs.get());

	// Compile the real shared lighting-model HLSL, not a duplicate formula.
	// A synthetic receiver tests the primary lobe and downstream visibility,
	// not the complete native DFLight pass or the owner hardware.
	{
		std::ifstream modelFile(argv[1], std::ios::binary);
		assert(modelFile);
		std::string source((std::istreambuf_iterator<char>(modelFile)), std::istreambuf_iterator<char>());
		source += R"(
float4 main(float4 p : SV_Position) : SV_Target0 {
	uint x = (uint)p.x;
	uint y = (uint)p.y;
	float3 sunColor = float3(1.0, 0.5, 0.25);
	float3 nativeDiffuse = (x == 4 ? 0.0 : 0.2) * sunColor;
	uint mode = x == 1 ? 0 : (x == 2 || x == 6) ? 1 : 2;
	float weight = x == 6 ? 0.0 : 0.5;
	float contact = x == 5 ? 0.0 : 1.0;
	bool valid = x != 0;
	float factor = 0.8;
	if (y == 3) {
		if (x == 0) { valid = true; mode = 99; }
		if (x == 3) factor = 1.0;
		if (x == 5) factor = asfloat(0x7fc00000);
	}
	float3 tint = y == 3 && x == 4 ? float3(0.5, 0.75, 1.0) : 1.0;
	float3 tintedSun = FaceSdfTintReplacementSun(sunColor, tint, 1.0, 0.5);
	float3 diffuse = FaceSdfComposeDirectDiffuse(nativeDiffuse, tintedSun, valid, factor, mode, weight, contact, x == 7);
	float visibility = y == 1 ? 0.0 : y == 2 ? 0.5 : 1.0;
	return float4(diffuse * visibility, 1.0);
}
)";
		const auto code = Compile(source.c_str(), "ps_5_0");
		winrt::com_ptr<ID3D11PixelShader> ps;
		assert(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, ps.put())));
		const auto output = MakeTarget(device.get());
		context->ClearState();
		D3D11_RASTERIZER_DESC rsDesc{};
		rsDesc.FillMode = D3D11_FILL_SOLID;
		rsDesc.CullMode = D3D11_CULL_NONE;
		rsDesc.DepthClipEnable = TRUE;
		winrt::com_ptr<ID3D11RasterizerState> rs;
		assert(SUCCEEDED(device->CreateRasterizerState(&rsDesc, rs.put())));
		context->RSSetState(rs.get());
		context->RSSetViewports(1, &vp);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->VSSetShader(vs.get(), nullptr, 0);
		context->PSSetShader(ps.get(), nullptr, 0);
		const float sentinel[4]{ 0.9f, 0.9f, 0.9f, 0.0f };
		context->ClearRenderTargetView(output.rtv.get(), sentinel);
		auto* rtv = output.rtv.get();
		context->OMSetRenderTargets(1, &rtv, nullptr);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(staging.get(), output.texture.get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		assert(SUCCEEDED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
		constexpr std::array expected{ 0.2f, 0.16f, 0.5f, 0.8f, 0.8f, 0.0f, 0.2f, 0.2f };
		constexpr std::array channelScale{ 1.0f, 0.5f, 0.25f };
		for (UINT y = 0; y < kHeight; ++y) {
			const auto* row = static_cast<const unsigned char*>(mapped.pData) + mapped.RowPitch * y;
			const float visibility = y == 1 ? 0.0f : y == 2 ? 0.5f :
			                                                  1.0f;
			for (UINT x = 0; x < kWidth; ++x) {
				const float value = y == 3 && x == 3 ? 1.0f : y == 3 && x == 5 ? 0.2f :
				                                                                 expected[x];
				for (unsigned channel = 0; channel < 3; ++channel) {
					const float actual = row[x * 4 + channel] / 255.0f;
					constexpr std::array tintScale{ 0.75f, 0.875f, 1.0f };
					const float tint = y == 3 && x == 4 ? tintScale[channel] : 1.0f;
					assert(std::abs(actual - value * visibility * channelScale[channel] * tint) <= 1.0f / 255.0f);
				}
				assert(row[x * 4 + 3] == 255);
			}
		}
		context->Unmap(staging.get(), 0);
		context->ClearState();
		// Exercise the real direct consumer and production b8 packing. The
		// test supplies an admitted state to isolate the direct tint lobe.
		const auto shaderRoot = std::filesystem::path(argv[1]).parent_path().parent_path().parent_path();
		const auto harnessPath = (shaderRoot / "FaceSdfTintTest.hlsl").string();
		constexpr char tintSource[] = R"(
namespace ExtendedMaterials { Texture2D<float4> ParallaxShadowTexture : register(t66); }
#include "FO4/FaceSDF/LightConsumer.hlsli"
float4 main(float4 p : SV_Position) : SV_Target0 {
	uint x = (uint)p.x;
	FaceSdfPixelState state = (FaceSdfPixelState)0;
	state.applied = x != 3;
	state.refine = state.applied;
	state.factor = x == 1 ? 0.5 : x == 2 ? 0.0 : 1.0;
	state.tintFactor = x == 0 ? 1.0 : 0.0;
	return float4(FaceSdfApplyDirectDiffuse(1.0, 0.25, p.xyz, 0.0, state, false, false), 1.0);
}
)";
		winrt::com_ptr<ID3DBlob> tintCode, tintErrors;
		assert(SUCCEEDED(D3DCompile(tintSource, sizeof(tintSource) - 1, harnessPath.c_str(), nullptr,
			D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "ps_5_0", 0, 0, tintCode.put(), tintErrors.put())));
		ps = nullptr;
		assert(SUCCEEDED(device->CreatePixelShader(tintCode->GetBufferPointer(), tintCode->GetBufferSize(), nullptr, ps.put())));
		using namespace cs::features::face_sdf;
		for (const auto mode : { LightingMode::kReplace, LightingMode::kHybrid }) {
			VisualCalibration visual{};
			visual.lightingMode = mode;
			visual.hybridWeight = 0.5f;
			visual.litTint = { 0.5f, 1.0f, 0.0f };
			visual.shadowTint = { 0.0f, 0.5f, 1.0f };
			const auto tintConstants = MakeLightingConstants(true, true, visual);
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = sizeof(tintConstants);
			desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			D3D11_SUBRESOURCE_DATA init{ &tintConstants };
			winrt::com_ptr<ID3D11Buffer> buffer;
			assert(SUCCEEDED(device->CreateBuffer(&desc, &init, buffer.put())));
			auto* b8 = buffer.get();
			context->PSSetConstantBuffers(8, 1, &b8);
			context->RSSetState(rs.get());
			context->RSSetViewports(1, &vp);
			context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			context->VSSetShader(vs.get(), nullptr, 0);
			context->PSSetShader(ps.get(), nullptr, 0);
			context->OMSetRenderTargets(1, &rtv, nullptr);
			context->Draw(3, 0);
			context->OMSetRenderTargets(0, nullptr, nullptr);
			context->CopyResource(staging.get(), output.texture.get());
			assert(SUCCEEDED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
			const auto* row = static_cast<const unsigned char*>(mapped.pData);
			constexpr float linearMid = 0.21404114f;
			constexpr std::array<std::array<float, 3>, 4> replace{ { { linearMid, 1.0f, 0.0f }, { 0.0f, linearMid * 0.5f, 0.5f },
				{ 0.0f, 0.0f, 0.0f }, { 0.25f, 0.25f, 0.25f } } };
			for (unsigned x = 0; x < replace.size(); ++x) {
				for (unsigned channel = 0; channel < 3; ++channel) {
					const float target = mode == LightingMode::kHybrid ? std::lerp(0.25f, replace[x][channel], 0.5f) : replace[x][channel];
					assert(std::abs(row[x * 4 + channel] / 255.0f - target) <= 1.0f / 255.0f);
				}
			}
			context->Unmap(staging.get(), 0);
			context->ClearState();
		}
	}
	{
		const auto modelPath = std::filesystem::path(argv[1]).parent_path() / "StylizedAmbient.hlsli";
		std::ifstream modelFile(modelPath, std::ios::binary);
		assert(modelFile);
		std::string source((std::istreambuf_iterator<char>(modelFile)), std::istreambuf_iterator<char>());
		source += R"(
float4 main(float4 p : SV_Position) : SV_Target0 {
	uint x = (uint)p.x;
	FaceSdfAmbientResponse r = { x != 7, 1.0, 1.0, 1.0, 1.0 };
	if (x == 1) r.intensity = 0;
	if (x == 2) r.intensity = 0.5;
	if (x == 3) r.iblInfluence = 0;
	if (x == 4) r.normalInfluence = 0;
	if (x == 5 || x == 6) r.colorInfluence = 0;
	if (x == 7) r.intensity = 0;
	float3 fittedNative = float3(0.2, 0.4, 0.6);
	float3 fittedDalc = float3(0.4, 0.2, 0.1);
	float3 lowDirectional = float3(0.3, 0.3, 0.3);
	float3 accumulated = fittedNative + 0.2;
	float3 albedo = x == 6 ? float3(1, 0.5, 0) : 1.0;
	float3 addback = FaceSdfAmbientAddback(fittedNative, fittedDalc, lowDirectional, r, albedo, 1, 1, fittedNative, fittedDalc, lowDirectional);
	return float4((accumulated - fittedNative) * 0.5 + addback * 0.25 + 0.05, 1.0);
}
)";
		const auto code = Compile(source.c_str(), "ps_5_0");
		winrt::com_ptr<ID3D11PixelShader> ps;
		assert(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, ps.put())));
		const auto output = MakeTarget(device.get());
		D3D11_RASTERIZER_DESC ambientRaster{};
		ambientRaster.FillMode = D3D11_FILL_SOLID;
		ambientRaster.CullMode = D3D11_CULL_NONE;
		ambientRaster.DepthClipEnable = TRUE;
		winrt::com_ptr<ID3D11RasterizerState> rs;
		assert(SUCCEEDED(device->CreateRasterizerState(&ambientRaster, rs.put())));
		context->RSSetState(rs.get());
		context->RSSetViewports(1, &vp);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->VSSetShader(vs.get(), nullptr, 0);
		context->PSSetShader(ps.get(), nullptr, 0);
		const float sentinel[4]{ 0, 0, 0, 0 };
		context->ClearRenderTargetView(output.rtv.get(), sentinel);
		auto* rtv = output.rtv.get();
		context->OMSetRenderTargets(1, &rtv, nullptr);
		context->Draw(3, 0);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(staging.get(), output.texture.get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		assert(SUCCEEDED(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped)));
		constexpr float gray = 0.2f * 0.2126f + 0.4f * 0.7152f + 0.6f * 0.0722f;
		constexpr std::array<std::array<float, 3>, 8> expectedAddback{ { { 0.2f, 0.4f, 0.6f }, { 0, 0, 0 }, { 0.1f, 0.2f, 0.3f }, { 0.4f, 0.2f, 0.1f },
			{ 0.3f, 0.3f, 0.3f }, { gray, gray, gray }, { gray, gray * 0.5f, 0 }, { 0.2f, 0.4f, 0.6f } } };
		const auto* row = static_cast<const unsigned char*>(mapped.pData);
		for (UINT x = 0; x < kWidth; ++x) {
			for (unsigned channel = 0; channel < 3; ++channel)
				assert(std::abs(row[x * 4 + channel] / 255.0f - (0.15f + 0.25f * expectedAddback[x][channel])) <= 1.0f / 255.0f);
			assert(row[x * 4 + 3] == 255);
		}
		context->Unmap(staging.get(), 0);
		context->ClearState();
	}
}
