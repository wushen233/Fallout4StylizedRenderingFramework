#pragma once

#include "Render/ExactDrawAnchorContract.h"
#include "Render/ExactDrawWritingLease.h"

#include <atomic>
#include <type_traits>
#include <utility>

namespace cs::engine::face_transport::exact_draw
{
	enum class ImmediateRoute : std::uint8_t
	{
		kNone,
		kTriShape,
		kIndexed,
		kLargeIndices,
		kInstanced,
		kDynamic,
		kParticle
	};

	constexpr bool RouteMatches(ImmediateRoute a_route, Site a_site, Method a_method) noexcept
	{
		switch (a_site) {
		case Site::kTriShapeIndexed:
			return a_route == ImmediateRoute::kTriShape && a_method == Method::kDrawIndexed;
		case Site::kTriShapeNonIndexed:
			return a_route == ImmediateRoute::kTriShape && a_method == Method::kDraw;
		case Site::kIndexedRoute:
			return a_route == ImmediateRoute::kIndexed && a_method == Method::kDrawIndexed;
		case Site::kLargeIndices:
			return a_route == ImmediateRoute::kLargeIndices && a_method == Method::kDrawIndexed;
		case Site::kInstanced:
			return a_route == ImmediateRoute::kInstanced && a_method == Method::kDrawIndexedInstanced;
		case Site::kDynamic:
			return a_route == ImmediateRoute::kDynamic && a_method == Method::kDrawIndexed;
		case Site::kParticle:
			return a_route == ImmediateRoute::kParticle && a_method == Method::kDrawIndexed;
		default:
			return false;
		}
	}

	constexpr bool IsImmediateRoute(ImmediateRoute a_route) noexcept
	{
		switch (a_route) {
		case ImmediateRoute::kTriShape:
		case ImmediateRoute::kIndexed:
		case ImmediateRoute::kLargeIndices:
		case ImmediateRoute::kInstanced:
		case ImmediateRoute::kDynamic:
		case ImmediateRoute::kParticle:
			return true;
		default:
			return false;
		}
	}

	// A non-reused correlation ID, not a security capability.
	struct FlushTicket
	{
		std::uint64_t serial{};
		constexpr bool operator==(const FlushTicket&) const = default;
	};

	enum class TokenState : std::uint8_t
	{
		kEmpty,
		kCapturing,
		kReady,
		kConsumed,
		kRejected
	};

	// ShaderRef must be an owning, noexcept-movable reference, e.g. a COM
	// smart pointer. A raw borrowed PS pointer is explicitly forbidden.
	template <class ShaderRef>
	struct WriterToken
	{
		static_assert(!std::is_pointer_v<ShaderRef>);
		static_assert(std::is_nothrow_move_constructible_v<ShaderRef>);
		WritingLease lease;
		WriterObservationKind kind{};
		ShaderRef expectedPS;
		std::uint8_t target{};
		std::uint32_t pixelId{};
		bool matchedFace{};
	};

	// Testable correlation contract only. One stack-bound scope per route
	// invocation, on the same thread. Nested routes (including non-immediate
	// record routes) invalidate the parent, not merely hide its pending token.
	// Scope state is thread-local. Returned tokens must be consumed synchronously
	// on the originating thread; the caller must not retain them after the draw.
	// A successful take correlates CPU observations only: it is not a
	// preservation decision, writer coverage proof, or install permission.
	template <class ShaderRef>
	class WriterTokenScope
	{
	public:
		using Token = WriterToken<ShaderRef>;

		explicit WriterTokenScope(ImmediateRoute a_route) noexcept :
			_previous(s_current), _route(a_route)
		{
			if (_previous)
				_previous->Reject();
			s_current = this;
		}

		~WriterTokenScope() noexcept { s_current = _previous; }
		WriterTokenScope(const WriterTokenScope&) = delete;
		WriterTokenScope& operator=(const WriterTokenScope&) = delete;
		WriterTokenScope(WriterTokenScope&&) = delete;
		WriterTokenScope& operator=(WriterTokenScope&&) = delete;

		[[nodiscard]] TokenState State() const noexcept { return _state; }
		[[nodiscard]] bool Attempted() const noexcept { return _ticket.serial != 0; }

		static ImmediateRoute CurrentRoute() noexcept
		{
			return s_current ? s_current->_route : ImmediateRoute::kNone;
		}

		// Count every native flush, including ones that dispatch no callbacks.
		static bool RegisterFlush(bool a_eligible) noexcept
		{
			auto* scope = s_current;
			if (!scope)
				return false;
			if (scope->_flushEntered || scope->_state != TokenState::kEmpty || !a_eligible || !IsImmediateRoute(scope->_route)) {
				scope->Reject();
				return false;
			}
			scope->_flushEntered = true;
			return true;
		}

		static void InvalidateCaptured() noexcept
		{
			if (s_current && (s_current->_state == TokenState::kCapturing || s_current->_state == TokenState::kReady))
				s_current->Reject();
		}

		// Call once before feature callbacks in an eligible graphics flush.
		// A second flush or an invalid lease poisons the entire invocation.
		static std::optional<FlushTicket> BeginFlush(WritingLease a_lease) noexcept
		{
			auto* scope = s_current;
			if (!scope)
				return std::nullopt;
			if (scope->_state != TokenState::kEmpty || !IsImmediateRoute(scope->_route) || !a_lease.Valid()) {
				scope->Reject();
				return std::nullopt;
			}
			const auto ticket = NextTicket();
			if (!ticket.serial) {
				scope->Reject();
				return std::nullopt;
			}
			scope->_lease = a_lease;
			scope->_ticket = ticket;
			scope->_state = TokenState::kCapturing;
			return ticket;
		}

		// Call after the one existing callback dispatch. The caller supplies
		// a fresh writing lease, not a copy of a stale pre-callback identity.
		static bool FinishFlush(FlushTicket a_ticket, Token a_token) noexcept
		{
			auto* scope = s_current;
			if (!scope)
				return false;
			if (scope->_state != TokenState::kCapturing || !a_ticket.serial || a_ticket != scope->_ticket ||
				a_token.lease != scope->_lease || !ValidToken(a_token)) {
				scope->Reject();
				return false;
			}
			scope->_pending.emplace(std::move(a_token));
			scope->_state = TokenState::kReady;
			return true;
		}

		// Consume exactly once at a verified immediate Draw site, using a
		// newly observed lease. Even a mismatched attempt invalidates the
		// token. Never retry using a different site or stale pass.
		static std::optional<Token> Take(Site a_site, Method a_method, WritingLease a_currentLease) noexcept
		{
			auto* scope = s_current;
			if (!scope)
				return std::nullopt;
			if (scope->_state != TokenState::kReady || !scope->_pending ||
				!RouteMatches(scope->_route, a_site, a_method) || !a_currentLease.Valid() ||
				a_currentLease != scope->_lease) {
				scope->Reject();
				return std::nullopt;
			}
			auto token = std::move(scope->_pending);
			scope->_pending.reset();
			scope->_state = TokenState::kConsumed;
			return token;
		}

		// For any intervening compute/output-only flush, context change or
		// other unmodeled operation. Do not re-arm this invocation afterwards.
		static void Invalidate() noexcept
		{
			if (s_current)
				s_current->Reject();
		}

	private:
		// Shared by threads of this reference type. Saturate instead of
		// wrapping; a stale ticket can never match a later successful Begin.
		static FlushTicket NextTicket() noexcept
		{
			auto current = s_lastTicket.load(std::memory_order_relaxed);
			while (current != (std::numeric_limits<std::uint64_t>::max)()) {
				if (s_lastTicket.compare_exchange_weak(current, current + 1, std::memory_order_relaxed))
					return { current + 1 };
			}
			return {};
		}

		static bool ValidToken(const Token& a_token) noexcept
		{
			const bool hasPS = static_cast<bool>(a_token.expectedPS);
			switch (a_token.kind) {
			case WriterObservationKind::kMissingReplacement:
			case WriterObservationKind::kMissingPayloadOutput:
				return !hasPS && !a_token.matchedFace;
			case WriterObservationKind::kNonPrepass:
				return hasPS && !a_token.matchedFace;
			case WriterObservationKind::kPrepassCandidate:
				return hasPS;
			default:
				return false;
			}
		}

		void Reject() noexcept
		{
			_pending.reset();
			_state = TokenState::kRejected;
		}

		inline static std::atomic<std::uint64_t> s_lastTicket{};
		inline static thread_local WriterTokenScope* s_current = nullptr;
		WriterTokenScope* _previous{};
		ImmediateRoute _route{};
		TokenState _state{};
		WritingLease _lease{};
		FlushTicket _ticket{};
		bool _flushEntered{};
		std::optional<Token> _pending;
	};
}
