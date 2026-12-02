#include "Render/DrawBindingStage.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif

#include <cassert>
#include <d3d11.h>
#include <wrl/client.h>

namespace
{
	using Microsoft::WRL::ComPtr;
	enum class Stage
	{
		kVertex,
		kPixel
	};

	// Exercise the same stage-selection helper with real D3D11 bindings. The
	// engine's capture/restore implementation remains covered by runtime review.
	class Scope
	{
	public:
		Scope(Scope*& a_active, ID3D11DeviceContext* a_context, Stage a_stage) :
			_active(a_active), _previous(std::exchange(a_active, this)), _context(a_context), _stage(a_stage)
		{}
		~Scope()
		{
			if (_captured) {
				auto* previous = _saved.Get();
				if (_stage == Stage::kVertex)
					_context->VSSetConstantBuffers(8, 1, &previous);
				else
					_context->PSSetConstantBuffers(8, 1, &previous);
			}
			_active = _previous;
		}
		Stage GetStage() const noexcept { return _stage; }
		Scope* GetPrevious() const noexcept { return _previous; }
		void Bind(ID3D11Buffer* a_buffer)
		{
			if (!_captured) {
				if (_stage == Stage::kVertex)
					_context->VSGetConstantBuffers(8, 1, _saved.GetAddressOf());
				else
					_context->PSGetConstantBuffers(8, 1, _saved.GetAddressOf());
				_captured = true;
			}
			if (_stage == Stage::kVertex)
				_context->VSSetConstantBuffers(8, 1, &a_buffer);
			else
				_context->PSSetConstantBuffers(8, 1, &a_buffer);
		}

	private:
		Scope*& _active;
		Scope* _previous;
		ID3D11DeviceContext* _context;
		Stage _stage;
		bool _captured = false;
		ComPtr<ID3D11Buffer> _saved;
	};
}

int main()
{
	using namespace cs::engine;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	assert(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
		D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = 16;
	desc.Usage = D3D11_USAGE_IMMUTABLE;
	desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	const float profileData[4]{ 1.0f, 0.0f, 0.0f, 0.0f };
	const float neutralData[4]{};
	D3D11_SUBRESOURCE_DATA profileInit{ .pSysMem = profileData };
	D3D11_SUBRESOURCE_DATA neutralInit{ .pSysMem = neutralData };
	ComPtr<ID3D11Buffer> profile;
	ComPtr<ID3D11Buffer> neutral;
	assert(SUCCEEDED(device->CreateBuffer(&desc, &profileInit, profile.GetAddressOf())));
	assert(SUCCEEDED(device->CreateBuffer(&desc, &neutralInit, neutral.GetAddressOf())));
	auto* original = neutral.Get();
	context->VSSetConstantBuffers(8, 1, &original);
	context->PSSetConstantBuffers(8, 1, &original);
	Scope* active = nullptr;
	{
		Scope vertex(active, context.Get(), Stage::kVertex);
		Scope pixel(active, context.Get(), Stage::kPixel);
		{
			auto* found = FindDrawBindingStage(active, Stage::kVertex);
			assert(found == &vertex);
			ScopedBindingStageSelection selection(active, found);
			assert(active == &vertex);
			active->Bind(profile.Get());
		}
		assert(active == &pixel);
		active->Bind(profile.Get());
		// The dispatch has returned: the VS binding must still be present here.
		ComPtr<ID3D11Buffer> vs;
		ComPtr<ID3D11Buffer> ps;
		context->VSGetConstantBuffers(8, 1, vs.GetAddressOf());
		context->PSGetConstantBuffers(8, 1, ps.GetAddressOf());
		assert(vs.Get() == profile.Get() && ps.Get() == profile.Get());
	}
	assert(active == nullptr);
	ComPtr<ID3D11Buffer> vs;
	ComPtr<ID3D11Buffer> ps;
	context->VSGetConstantBuffers(8, 1, vs.GetAddressOf());
	context->PSGetConstantBuffers(8, 1, ps.GetAddressOf());
	assert(vs.Get() == neutral.Get() && ps.Get() == neutral.Get());
}
