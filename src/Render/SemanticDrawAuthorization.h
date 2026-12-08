#pragma once

#include "Render/EnmsMaterialDeclaration.h"

#include <cstdint>
#include <optional>

namespace cs::engine
{
	// Valid only during one renderer route. The submission must be witnessed
	// at the actual Draw call, after the pending graphics state has been bound.
	struct SemanticDrawWitness
	{
		std::uintptr_t geometry{};
		std::uintptr_t property{};
		std::uintptr_t material{};
		std::uintptr_t context{};
		std::uintptr_t pixelShader{};
		std::uint64_t submission{};
		std::uint32_t frame{};
		std::uint32_t shaderId{};
		std::uint32_t route{};

		bool operator==(const SemanticDrawWitness&) const = default;
	};

	struct SemanticDrawAuthorization
	{
		SemanticDrawWitness witness;
		enms::MaterialRole role;
		bool permitsColor;
	};

	class SemanticDrawScope
	{
	public:
		constexpr SemanticDrawScope(SemanticDrawAuthorization a_request, bool a_isExactImmediate, bool a_isNested) noexcept
		{
			const auto& w = a_request.witness;
			if (a_isExactImmediate && !a_isNested && w.geometry && w.property && w.material &&
				w.context && w.pixelShader && w.submission && w.route)
				_pending = a_request;
		}

		SemanticDrawScope(const SemanticDrawScope&) = delete;
		SemanticDrawScope& operator=(const SemanticDrawScope&) = delete;

		[[nodiscard]] constexpr std::optional<SemanticDrawAuthorization> Consume(const SemanticDrawWitness& a_actual) noexcept
		{
			const auto pending = _pending;
			_pending.reset();
			if (pending && pending->witness == a_actual)
				return pending;
			return std::nullopt;
		}

	private:
		std::optional<SemanticDrawAuthorization> _pending;
	};
}
