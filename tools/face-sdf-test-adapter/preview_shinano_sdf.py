#!/usr/bin/env python3
"""Render offline angle previews from a reconstructed Shinano threshold map."""

from __future__ import annotations

import argparse
from pathlib import Path

import cv2
import numpy as np


def smoothstep(edge0: np.ndarray, edge1: np.ndarray, value: np.ndarray) -> np.ndarray:
    denominator = np.maximum(edge1 - edge0, 1.0e-6)
    t = np.clip((value - edge0) / denominator, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def render(threshold: np.ndarray, coverage: np.ndarray, angle_degrees: float, softness: float) -> np.ndarray:
    angle = np.float32(angle_degrees / 180.0)
    visibility = smoothstep(threshold - softness, threshold + softness, threshold - angle)
    return np.where(coverage >= 0.5, np.round(visibility * 255.0), 0).astype(np.uint8)


def save_preview(path: Path, image: np.ndarray, label: str) -> None:
    canvas = cv2.cvtColor(image, cv2.COLOR_GRAY2BGR)
    cv2.putText(canvas, label, (24, 48), cv2.FONT_HERSHEY_SIMPLEX, 1.0, (0, 180, 255), 2, cv2.LINE_AA)
    if not cv2.imwrite(str(path), canvas):
        raise RuntimeError(f"failed to write {path}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", required=True, type=Path, help="R3 source-data directory")
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--softness", type=float, default=0.03)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)

    left = cv2.imread(str(args.source / "threshold-maps/left_threshold.png"), cv2.IMREAD_UNCHANGED)
    right = cv2.imread(str(args.source / "threshold-maps/right_threshold.png"), cv2.IMREAD_UNCHANGED)
    coverage = cv2.imread(str(args.source / "masks/uv_coverage.png"), cv2.IMREAD_GRAYSCALE)
    if left is None or right is None or coverage is None or left.shape != right.shape or left.shape[:2] != coverage.shape:
        raise RuntimeError("threshold maps and coverage must have matching dimensions")
    left = left.astype(np.float32) / 65535.0
    right = right.astype(np.float32) / 65535.0
    coverage = coverage.astype(np.float32) / 255.0

    angles = (0.0, 45.0, 90.0, 135.0, 180.0)
    for angle in angles:
        save_preview(args.output / f"Preview-SDF-Left-{int(angle):03d}deg.png", render(left, coverage, angle, args.softness), f"LEFT {int(angle):03d} deg")
        save_preview(args.output / f"Preview-SDF-Right-{int(angle):03d}deg.png", render(right, coverage, angle, args.softness), f"RIGHT {int(angle):03d} deg")
    print(f"generated {len(angles) * 2} previews at {args.output}")


if __name__ == "__main__":
    main()
