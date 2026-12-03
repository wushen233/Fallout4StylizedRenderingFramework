"""Blender Sun rotation contract for the +Y-front, +X-right test mesh."""

import math


def sun_yaw_degrees(side: str, angle: float) -> float:
    if side not in ("left", "right") or not math.isfinite(angle) or not 0.0 <= angle <= 180.0:
        raise ValueError("Expected left/right and an azimuth in [0,180]")
    # Rx(90) maps the local -Z ray to +Y. Rz(yaw) then rotates
    # that ray; the direction TO the light is (sin(yaw), -cos(yaw)).
    return 180.0 + (angle if side == "left" else -angle)
