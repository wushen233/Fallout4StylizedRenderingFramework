#pragma once

#include "Render/ExactDrawWriterToken.h"
#include "Render/FaceTransportColorInvalidation.h"

namespace cs::engine::face_transport
{
	// One request in one draw scope. Not tied to the bounded writer witness
	// budget. Intervening flushes, nested draws and unknown callers reject it.
	template <class Request>
	class ImmediateTerrainQueue
	{
	public:
		bool BeginFlush() noexcept
		{
			if (_state != State::kInitial)
				return false;
			_state = State::kAccepting;
			return true;
		}

		bool Queue(Request a_request) noexcept
		{
			if (_state != State::kAccepting || _request) {
				Reject();
				return false;
			}
			_request.emplace(std::move(a_request));
			return true;
		}

		void EndFlush() noexcept
		{
			if (_state == State::kAccepting)
				_state = _request ? State::kReady : State::kClosed;
		}

		const Request* Pending() const noexcept { return _request ? &*_request : nullptr; }

		std::optional<Request> Take(bool a_matches) noexcept
		{
			if (_state != State::kReady || !_request || !a_matches) {
				Reject();
				return std::nullopt;
			}
			_state = State::kTaken;
			return std::exchange(_request, std::nullopt);
		}

		bool Complete(bool a_matches) noexcept
		{
			const bool valid = _state == State::kTaken && a_matches;
			_state = valid ? State::kClosed : State::kRejected;
			return valid;
		}

		// State changes before the first flush are expected. Once the
		// callback window opens, however, reject any stale correlation.
		bool InvalidateCaptured() noexcept
		{
			if (_state == State::kAccepting || _state == State::kReady || _state == State::kTaken)
				return Reject();
			return false;
		}

		bool Reject() noexcept
		{
			const bool abandoned = _request.has_value() || _state == State::kTaken;
			_request.reset();
			_state = State::kRejected;
			return abandoned;
		}

	private:
		enum class State
		{
			kInitial,
			kAccepting,
			kReady,
			kTaken,
			kClosed,
			kRejected
		};
		State _state = State::kInitial;
		std::optional<Request> _request;
	};

	struct ImmediateTerrainDraw
	{
		ColorInvalidationRequest request;
		exact_draw::WritingLease lease;
		winrt::com_ptr<ID3D11PixelShader> expectedPS;
		const void* owner{};
	};

	// These adapters run on the exact native COM entry, before/after forwarding
	// the original draw. No new native callsite patch or deferred request.
	bool HasPendingImmediateTerrainDraw() noexcept;
	std::optional<ImmediateTerrainDraw> TakeImmediateTerrainDraw(ID3D11DeviceContext* a_context,
		std::optional<exact_draw::Site> a_site, exact_draw::Method a_method) noexcept;
	bool CompleteImmediateTerrainDraw(const ImmediateTerrainDraw& a_draw) noexcept;
	void InvalidateImmediateTerrainDraw() noexcept;
	void ReportImmediateTerrainDraw(bool a_executed) noexcept;
}
