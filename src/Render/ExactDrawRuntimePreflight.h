#pragma once

#include "Render/ExactDrawAnchorContract.h"

#include <string_view>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace cs::engine::face_transport::exact_draw
{
	// Call only after the existing six renderer-route detours have resolved
	// their IDs successfully. Diagnostic only; never grants install permission.
	void LogRuntimePreflight();
	void LogOGCommandBufferImage(std::string_view a_phase) noexcept;
}

namespace cs::engine::face_transport::exact_draw
{
	struct COMAnchorGroup
	{
		RuntimeVersion runtime{};
		std::uintptr_t imageBase{};
		std::size_t imageSize{};
	};

	// Only after the route installer has validated all seven anchors.
	std::optional<COMAnchorGroup> RevalidateCOMAnchorGroup();
	void RequestCOMDrawObservation() noexcept;
	bool IsCOMDrawObservationPending() noexcept;
	void InstallRequestedCOMDrawObservation(ID3D11Device* a_device, ID3D11DeviceContext* a_context);
	bool IsCOMDrawObservationInstalled() noexcept;
	void LogCOMDrawObservationState() noexcept;
}
