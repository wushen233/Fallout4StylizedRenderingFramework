#include "Render/ExactDrawAnchorContract.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif
#include <cassert>

int main()
{
	using namespace cs::engine::face_transport::exact_draw;
	constexpr std::uint64_t target = 0x00007FF612345678ULL;
	constexpr std::array<std::uint8_t, 14> tail{ 0xFF, 0x25, 0, 0, 0, 0, 0x78, 0x56, 0x34, 0x12, 0xF6, 0x7F, 0, 0 };

	for (const auto version : { kOG, kAE }) {
		const auto anchors = SelectAnchors(version);
		assert(anchors.size() == 7);
		for (const auto& anchor : anchors) {
			assert(SelectAnchor(version, anchor.site) == &anchor);
			assert(MatchesAnchor(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window()));
			assert(!MatchesAnchor(version, anchor.site, anchor.functionRva + 1, anchor.functionSize, anchor.Window()));
			assert(!MatchesAnchor(version, anchor.site, anchor.functionRva, anchor.functionSize - 1, anchor.Window()));
			assert(!MatchesAnchor(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window().first(anchor.windowSize - 1)));
			assert(!MatchesAnchor(version, anchor.site, anchor.functionRva, anchor.functionSize, {}));
			std::array<std::uint8_t, 10> extended{};
			std::ranges::copy(anchor.Window(), extended.begin());
			assert(!MatchesAnchor(version, anchor.site, anchor.functionRva, anchor.functionSize,
				std::span<const std::uint8_t>(extended).first(anchor.windowSize + 1)));
			for (std::size_t i = 0; i < anchor.windowSize; ++i) {
				auto damaged = anchor.bytes;
				damaged[i] ^= 1;
				const auto observed = std::span<const std::uint8_t>(damaged).first(anchor.windowSize);
				assert(!MatchesAnchor(version, anchor.site, anchor.functionRva, anchor.functionSize, observed));
				assert(!BuildRelayPlan(version, anchor.site, anchor.functionRva, anchor.functionSize, observed, target));
			}
			assert(!BuildRelayPlan(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window(), 0));
			const auto plan = BuildRelayPlan(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window(), target);
			assert(plan && plan->size == anchor.replaySize + tail.size());
			const auto generated = std::span<const std::uint8_t>(plan->bytes).first(plan->size);
			assert(std::ranges::equal(generated.first(anchor.replaySize), anchor.Window().first(anchor.replaySize)));
			assert(std::ranges::equal(generated.subspan(anchor.replaySize), tail));
			const auto pass = BuildPassThroughRelayPlan(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window());
			assert(pass && pass->size == anchor.windowSize);
			const auto modrm = anchor.callOffset + (anchor.bytes[anchor.callOffset] == 0x41 ? 2u : 1u);
			for (std::size_t i = 0; i < anchor.windowSize; ++i) {
				const auto expected = i == modrm ? ((anchor.bytes[i] & 0xC7u) | 0x20u) : anchor.bytes[i];
				assert(pass->bytes[i] == expected);
			}
			constexpr std::uint64_t address = 0x100000000ULL;
			const auto next = address + anchor.windowSize;
			const auto patch = [&](std::uint64_t a_relay) {
				return BuildEndAlignedCallPatch(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window(), address, a_relay);
			};
			for (const auto displacement : { 0x7FFFFFFFu, 0x80000000u, 0u, 0xFFFFFFFFu }) {
				const auto relayAddress = next + static_cast<std::int32_t>(displacement);
				const auto call = patch(relayAddress);
				assert(call && call->size == anchor.windowSize);
				for (std::size_t i = 0; i < call->size - 5u; ++i)
					assert(call->bytes[i] == 0x90);
				assert(call->bytes[call->size - 5u] == 0xE8);
				for (std::size_t i = 0; i < 4; ++i)
					assert(call->bytes[call->size - 4u + i] == static_cast<std::uint8_t>(displacement >> (8 * i)));
			}
			assert(!patch(next + 0x80000000ULL));
			assert(!patch(next - 0x80000001ULL));
			assert(!patch(0));
			assert(!BuildEndAlignedCallPatch(version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window(), UINT64_MAX, target));
		}
		assert(!SelectAnchor(version, Site::kCount));
		assert(!SelectAnchor(version, static_cast<Site>(255)));
	}

	// Check independently known sensitive instruction prefixes and continuation RVAs.
	const auto* dynamic = SelectAnchor(kAE, Site::kDynamic);
	assert(dynamic && dynamic->CallRva() == 0x1819991 && dynamic->ResumeRva() == 0x1819995);
	const auto dynamicRelay = BuildRelayPlan(kAE, dynamic->site, dynamic->functionRva, dynamic->functionSize, dynamic->Window(), target);
	constexpr std::array<std::uint8_t, 3> dynamicPrefix{ 0x8D, 0x14, 0x40 };
	assert(dynamicRelay && std::ranges::equal(std::span<const std::uint8_t>(dynamicRelay->bytes).first(3), dynamicPrefix));
	const auto* particle = SelectAnchor(kAE, Site::kParticle);
	assert(particle && particle->CallRva() == 0x1819BD1 && particle->ResumeRva() == 0x1819BD4 && particle->replaySize == 6);
	const auto* instanced = SelectAnchor(kOG, Site::kInstanced);
	assert(instanced && instanced->CallRva() == 0x1D0C58E && instanced->replaySize == 0 && instanced->method == Method::kDrawIndexedInstanced);

	// No implicit fallback to NG or an unverified patch/build of the same family.
	for (const auto version : { RuntimeVersion{ 1, 10, 984, 0 }, RuntimeVersion{ 1, 10, 163, 1 }, RuntimeVersion{ 1, 11, 241, 0 }, RuntimeVersion{} }) {
		assert(SelectAnchors(version).empty());
		assert(!BuildRelayPlan(version, instanced->site, instanced->functionRva, instanced->functionSize, instanced->Window(), target));
	}
	assert(!MatchesAnchor(kAE, instanced->site, instanced->functionRva, instanced->functionSize, instanced->Window()));
}
