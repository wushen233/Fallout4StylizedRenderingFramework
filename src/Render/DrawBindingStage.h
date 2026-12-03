#pragma once

#include <utility>

namespace cs::engine
{
	// Locate a stage capture owned by the enclosing draw, rather than creating a
	// temporary capture that restores the resources before the actual draw.
	template <class Scope, class Stage>
	[[nodiscard]] Scope* FindDrawBindingStage(Scope* a_scope, Stage a_stage) noexcept
	{
		for (auto* scope = a_scope; scope; scope = scope->GetPrevious()) {
			if (scope->GetStage() == a_stage)
				return scope;
		}
		return nullptr;
	}

	template <class Scope>
	class ScopedBindingStageSelection
	{
	public:
		ScopedBindingStageSelection(Scope*& a_active, Scope* a_selected) noexcept :
			_active(a_active),
			_previous(std::exchange(a_active, a_selected))
		{}
		~ScopedBindingStageSelection() { _active = _previous; }
		ScopedBindingStageSelection(const ScopedBindingStageSelection&) = delete;
		ScopedBindingStageSelection& operator=(const ScopedBindingStageSelection&) = delete;

	private:
		Scope*& _active;
		Scope* _previous;
	};
}
