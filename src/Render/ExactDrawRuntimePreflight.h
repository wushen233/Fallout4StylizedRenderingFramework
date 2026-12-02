#pragma once

namespace cs::engine::face_transport::exact_draw
{
	// Call only after the existing six renderer-route detours have resolved
	// their IDs successfully. Diagnostic only; never grants install permission.
	void LogRuntimePreflight();
}
