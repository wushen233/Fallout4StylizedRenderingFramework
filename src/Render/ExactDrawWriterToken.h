#pragma once

#include "Render/ExactDrawAnchorContract.h"
#include "Render/FaceTransportPublicationContract.h"

#include <type_traits>
#include <utility>

namespace cs::engine::face_transport::exact_draw
{
	// Identity of a live writing pass, not a COM identity/OM verification.
	// The future provider must obtain this from the actual current RT6 entry
	// and return no lease for a retired, published, or fallback resource.
	struct WritingLease
	{
		const void* context{};
		const void* payloadView{};
		std::uint64_t epoch{};
		std::uint64_t resourceGeneration{};
		std::uint32_t frame{};

		constexpr bool operator==(const WritingLease&) const = default;
		constexpr bool Valid() const noexcept { return context && payloadView && epoch && resourceGeneration; }
	};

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
	// No state escapes to another thread or another invocation.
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

		// Call once before feature callbacks in an eligible graphics flush.
		// A second flush or an invalid lease poisons the entire invocation.
		static bool BeginFlush(WritingLease a_lease) noexcept
		{
			auto* scope = s_current;
			if (!scope)
				return false;
			if (scope->_state != TokenState::kEmpty || scope->_route == ImmediateRoute::kNone || !a_lease.Valid()) {
				scope->Reject();
				return false;
			}
			scope->_lease = a_lease;
			scope->_state = TokenState::kCapturing;
			return true;
		}

		// Call after the one existing callback dispatch. The caller supplies
		// a fresh writing lease, not a copy of a stale pre-callback identity.
		static bool FinishFlush(Token a_token) noexcept
		{
			auto* scope = s_current;
			if (!scope)
				return false;
			if (scope->_state != TokenState::kCapturing || a_token.lease != scope->_lease || !ValidToken(a_token)) {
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

		inline static thread_local WriterTokenScope* s_current = nullptr;
		WriterTokenScope* _previous{};
		ImmediateRoute _route{};
		TokenState _state{};
		WritingLease _lease{};
		std::optional<Token> _pending;
	};
}
