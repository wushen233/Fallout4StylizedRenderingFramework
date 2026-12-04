#include <algorithm>
#include <cstdint>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

void Check(HRESULT a_result)
{
	if (FAILED(a_result))
		throw std::runtime_error("D3D11 operation failed");
}

int main(int argc, char** argv)
try {
	if (argc != 3)
		throw std::runtime_error("Usage: ownership.exe input.bin output.pgm");
	constexpr UINT width = 1920, height = 1080;
	std::vector<std::uint8_t> evidence(static_cast<std::size_t>(width) * height);
	std::ifstream input(argv[1], std::ios::binary);
	if (!input.read(reinterpret_cast<char*>(evidence.data()), evidence.size()) || input.peek() != EOF)
		throw std::runtime_error("Invalid evidence extent");

	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
		D3D11_SDK_VERSION, &device, nullptr, &context));
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
	desc.Format = DXGI_FORMAT_R8_UINT;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const D3D11_SUBRESOURCE_DATA initial{ evidence.data(), width, 0 };
	ComPtr<ID3D11Texture2D> source, owner, debug, readback;
	Check(device->CreateTexture2D(&desc, &initial, &source));
	desc.Format = DXGI_FORMAT_R32_UINT;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
	Check(device->CreateTexture2D(&desc, nullptr, &owner));
	Check(device->CreateTexture2D(&desc, nullptr, &debug));
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	Check(device->CreateTexture2D(&desc, nullptr, &readback));

	ComPtr<ID3D11ShaderResourceView> sourceView, ownerView;
	ComPtr<ID3D11UnorderedAccessView> ownerUav, debugUav;
	Check(device->CreateShaderResourceView(source.Get(), nullptr, &sourceView));
	Check(device->CreateShaderResourceView(owner.Get(), nullptr, &ownerView));
	Check(device->CreateUnorderedAccessView(owner.Get(), nullptr, &ownerUav));
	Check(device->CreateUnorderedAccessView(debug.Get(), nullptr, &debugUav));
	const UINT zero[4]{};
	context->ClearUnorderedAccessViewUint(ownerUav.Get(), zero);

	const auto dispatch = [&](const char* entry, ID3D11ShaderResourceView* next, ID3D11UnorderedAccessView* output) {
		ComPtr<ID3DBlob> bytecode, errors;
		const auto result = D3DCompileFromFile(L"tests/replay/v4-20-ownership.hlsl", nullptr,
			D3D_COMPILE_STANDARD_FILE_INCLUDE, entry, "cs_5_0", D3DCOMPILE_WARNINGS_ARE_ERRORS | D3DCOMPILE_IEEE_STRICTNESS, 0, &bytecode, &errors);
		if (errors)
			std::cerr << static_cast<const char*>(errors->GetBufferPointer());
		Check(result);
		ComPtr<ID3D11ComputeShader> shader;
		Check(device->CreateComputeShader(bytecode->GetBufferPointer(), bytecode->GetBufferSize(), nullptr, &shader));
		ID3D11ShaderResourceView* views[]{ sourceView.Get(), next };
		context->CSSetShader(shader.Get(), nullptr, 0);
		context->CSSetShaderResources(0, 2, views);
		context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
		context->Dispatch((width + 15) / 16, (height + 15) / 16, 1);
		std::fill_n(views, 2, nullptr);
		output = nullptr;
		context->CSSetShaderResources(0, 2, views);
		context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
	};

	dispatch("Produce", nullptr, ownerUav.Get());
	dispatch("Consume", ownerView.Get(), debugUav.Get());
	context->CopyResource(readback.Get(), debug.Get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	Check(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped));
	std::vector<std::uint8_t> pixels(1280 * 720);
	std::size_t accepted = 0, mismatches = 0;
	for (UINT y = 0; y < height; ++y) {
		const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::byte*>(mapped.pData) + y * mapped.RowPitch);
		for (UINT x = 0; x < width; ++x) {
			const bool active = x < 1280 && y < 720;
			const bool expected = active && evidence[y * width + x] == 3;
			mismatches += row[x] != static_cast<std::uint32_t>(expected);
			accepted += row[x] != 0;
			if (active)
				pixels[y * 1280 + x] = row[x] ? 255 : 0;
		}
	}
	context->Unmap(readback.Get(), 0);
	if (mismatches || !accepted)
		throw std::runtime_error("Ownership readback mismatch or empty result");
	std::ofstream output(argv[2], std::ios::binary);
	output << "P5\n1280 720\n255\n";
	output.write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
	if (!output)
		throw std::runtime_error("Error writing ownership diagnostic");
	std::cout << "WARP diagnostic accepted " << accepted << " pixels; 0 mismatches across " << evidence.size() << " texels\n";
} catch (const std::exception& error) {
	std::cerr << error.what() << '\n';
	return 1;
}
