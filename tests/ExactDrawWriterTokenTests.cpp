#include "Render/ExactDrawWriterToken.h"

#include <memory>
#include <thread>

#ifdef NDEBUG
#	undef NDEBUG
#endif
#include <cassert>

namespace
{
	using namespace cs::engine::face_transport;
	using namespace cs::engine::face_transport::exact_draw;
	using Shader = std::shared_ptr<int>;
	using Scope = WriterTokenScope<Shader>;
	using Token = WriterToken<Shader>;

	int g_context{};
	int g_view{};
	int g_other{};
	const WritingLease kLease{ &g_context, &g_view, 7, 11, 0 };

	Token MakeToken(WritingLease a_lease = kLease, Shader a_shader = std::make_shared<int>(42),
		WriterObservationKind a_kind = WriterObservationKind::kPrepassCandidate, bool a_matched = true)
	{
		return { a_lease, a_kind, std::move(a_shader), 3, 0x10000405, a_matched };
	}

	bool Arm()
	{
		const auto ticket = Scope::BeginFlush(kLease);
		return ticket && Scope::FinishFlush(*ticket, MakeToken());
	}

	void TestRoutes()
	{
		constexpr std::array routes{
			ImmediateRoute::kTriShape, ImmediateRoute::kTriShape, ImmediateRoute::kIndexed,
			ImmediateRoute::kLargeIndices, ImmediateRoute::kInstanced, ImmediateRoute::kDynamic, ImmediateRoute::kParticle
		};
		for (const auto version : { kOG, kAE }) {
			for (const auto& anchor : SelectAnchors(version)) {
				const auto route = routes[static_cast<std::size_t>(anchor.site)];
				Scope scope(route);
				assert(Arm());
				assert(scope.State() == TokenState::kReady);
				const auto token = Scope::Take(anchor.site, anchor.method, kLease);
				assert(token && token->lease == kLease && token->matchedFace && *token->expectedPS == 42);
				assert(scope.State() == TokenState::kConsumed);
				assert(!Scope::Take(anchor.site, anchor.method, kLease));
				assert(scope.State() == TokenState::kRejected);
				assert(!Scope::BeginFlush(kLease));
			}
		}
		for (std::size_t i = 0; i < routes.size(); ++i) {
			for (const auto& anchor : kOGAnchors) {
				Scope scope(routes[i]);
				assert(Arm());
				const bool expected = routes[i] == routes[static_cast<std::size_t>(anchor.site)];
				assert(static_cast<bool>(Scope::Take(anchor.site, anchor.method, kLease)) == expected);
			}
		}
	}

	void TestIdentity()
	{
		std::array<WritingLease, 6> changed{ kLease, kLease, kLease, kLease, kLease, kLease };
		changed[0].context = &g_other;
		changed[1].payloadView = &g_other;
		++changed[2].epoch;
		++changed[3].resourceGeneration;
		++changed[4].frame;
		changed[5].epoch = 0;
		for (const auto& lease : changed) {
			{
				Scope scope(ImmediateRoute::kDynamic);
				const auto ticket = Scope::BeginFlush(kLease);
				assert(ticket);
				assert(!Scope::FinishFlush(*ticket, MakeToken(lease)));
				assert(scope.State() == TokenState::kRejected);
			}
			{
				Scope scope(ImmediateRoute::kDynamic);
				assert(Arm());
				assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, lease));
				assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
			}
		}
		Scope scope(ImmediateRoute::kDynamic);
		assert(Arm());
		assert(!Scope::Take(Site::kDynamic, Method::kDraw, kLease));
		assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
	}

	void TestLifecycle()
	{
		assert(!Scope::BeginFlush(kLease));
		assert(!Scope::FinishFlush({}, MakeToken()));
		assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
		{
			Scope scope(ImmediateRoute::kNone);
			assert(!Scope::BeginFlush(kLease));
		}
		{
			Scope scope(ImmediateRoute::kDynamic);
			assert(!Scope::FinishFlush({}, MakeToken()));
			assert(!Scope::BeginFlush(kLease));
		}
		{
			Scope scope(ImmediateRoute::kDynamic);
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket);
			assert(!Scope::BeginFlush(kLease));
			assert(!Scope::FinishFlush(*ticket, MakeToken()));
		}
		{
			Scope scope(ImmediateRoute::kDynamic);
			assert(Arm());
			assert(!Scope::BeginFlush(kLease));
			assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
		}
		{
			Scope scope(ImmediateRoute::kDynamic);
			assert(Arm());
			Scope::Invalidate();
			assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
		}
		{
			Scope outer(ImmediateRoute::kDynamic);
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket);
			{
				Scope nested(ImmediateRoute::kParticle);
				assert(Arm());
				assert(Scope::Take(Site::kParticle, Method::kDrawIndexed, kLease));
			}
			assert(outer.State() == TokenState::kRejected);
			assert(!Scope::FinishFlush(*ticket, MakeToken()));
		}
		{
			Scope outer(ImmediateRoute::kDynamic);
			assert(Arm());
			{
				Scope record(ImmediateRoute::kNone);
				assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
			}
			assert(outer.State() == TokenState::kRejected);
			assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
		}
		{
			Scope scope(ImmediateRoute::kDynamic);
			assert(Arm());
		}
		{
			Scope next(ImmediateRoute::kDynamic);
			assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
		}
		{
			Scope outer(ImmediateRoute::kDynamic);
			assert(Arm());
			std::thread other([] {
				assert(!Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
				Scope scope(ImmediateRoute::kParticle);
				assert(Arm());
				assert(Scope::Take(Site::kParticle, Method::kDrawIndexed, kLease));
			});
			other.join();
			assert(Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease));
		}
	}

	void TestTickets()
	{
		FlushTicket stale{};
		{
			Scope first(ImmediateRoute::kDynamic);
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket);
			stale = *ticket;
		}
		{
			Scope next(ImmediateRoute::kDynamic);
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket && *ticket != stale);
			assert(!Scope::FinishFlush(stale, MakeToken()));
			assert(!Scope::FinishFlush(*ticket, MakeToken()));
		}
		{
			Scope outer(ImmediateRoute::kDynamic);
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket);
			std::thread other([ticket] {
				Scope scope(ImmediateRoute::kDynamic);
				const auto local = Scope::BeginFlush(kLease);
				assert(local && *local != *ticket);
				assert(!Scope::FinishFlush(*ticket, MakeToken()));
			});
			other.join();
			assert(Scope::FinishFlush(*ticket, MakeToken()));
		}
		for (const auto route : { ImmediateRoute::kNone, static_cast<ImmediateRoute>(255) }) {
			Scope scope(route);
			assert(!Scope::BeginFlush(kLease));
			assert(scope.State() == TokenState::kRejected);
		}
		for (std::size_t i = 0; i < 4; ++i) {
			auto invalid = kLease;
			switch (i) {
			case 0:
				invalid.context = nullptr;
				break;
			case 1:
				invalid.payloadView = nullptr;
				break;
			case 2:
				invalid.epoch = 0;
				break;
			default:
				invalid.resourceGeneration = 0;
				break;
			}
			Scope scope(ImmediateRoute::kDynamic);
			assert(!Scope::BeginFlush(invalid));
			assert(scope.State() == TokenState::kRejected);
		}
	}

	void TestOwnershipAndClassification()
	{
		std::weak_ptr<int> weak;
		{
			Scope scope(ImmediateRoute::kDynamic);
			auto shader = std::make_shared<int>(123);
			weak = shader;
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket);
			assert(Scope::FinishFlush(*ticket, MakeToken(kLease, std::move(shader))));
			assert(!weak.expired());
			{
				const auto token = Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease);
				assert(token && *token->expectedPS == 123 && !weak.expired());
			}
			assert(weak.expired());
		}
		{
			Scope scope(ImmediateRoute::kDynamic);
			auto shader = std::make_shared<int>(456);
			weak = shader;
			const auto ticket = Scope::BeginFlush(kLease);
			assert(ticket);
			assert(Scope::FinishFlush(*ticket, MakeToken(kLease, std::move(shader))));
			Scope::Invalidate();
			assert(weak.expired());
		}
		constexpr std::array kinds{
			WriterObservationKind::kNone,
			WriterObservationKind::kMissingReplacement,
			WriterObservationKind::kNonPrepass,
			WriterObservationKind::kMissingPayloadOutput,
			WriterObservationKind::kPrepassCandidate,
			static_cast<WriterObservationKind>(255)
		};
		for (const auto kind : kinds) {
			for (const bool hasPS : { false, true }) {
				for (const bool matched : { false, true }) {
					Scope scope(ImmediateRoute::kDynamic);
					const auto ticket = Scope::BeginFlush(kLease);
					assert(ticket);
					bool expected = false;
					switch (kind) {
					case WriterObservationKind::kPrepassCandidate:
						expected = hasPS;
						break;
					case WriterObservationKind::kNonPrepass:
						expected = hasPS && !matched;
						break;
					case WriterObservationKind::kMissingReplacement:
					case WriterObservationKind::kMissingPayloadOutput:
						expected = !hasPS && !matched;
						break;
					default:
						break;
					}
					assert(Scope::FinishFlush(*ticket, MakeToken(kLease, hasPS ? std::make_shared<int>(42) : Shader{}, kind, matched)) == expected);
					assert(static_cast<bool>(Scope::Take(Site::kDynamic, Method::kDrawIndexed, kLease)) == expected);
				}
			}
		}
	}
}

int main()
{
	TestRoutes();
	TestIdentity();
	TestLifecycle();
	TestTickets();
	TestOwnershipAndClassification();
}
