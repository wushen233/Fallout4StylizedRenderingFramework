#!/usr/bin/env python3
"""Small unit checks for the TEST-ONLY Shinano horizon threshold math."""

from __future__ import annotations

import importlib.util
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("generate_shinano_mesh_fixture.py")
SPEC = importlib.util.spec_from_file_location("shinano_fixture", SCRIPT)
assert SPEC and SPEC.loader
FIXTURE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(FIXTURE)


class HorizonThresholdTests(unittest.TestCase):
    def test_nif_uv_maps_to_top_origin_diffuse_rows(self) -> None:
        self.assertEqual(FIXTURE._uv_to_image_pixel(0.25, 0.75, 128), (32.0, 96.0))

    def test_front_and_back_normals_have_midpoint_horizons(self) -> None:
        self.assertTupleAlmostEqual(FIXTURE._thresholds((0.0, 1.0, 0.0)), (0.5, 0.5))
        self.assertTupleAlmostEqual(FIXTURE._thresholds((0.0, -1.0, 0.0)), (0.5, 0.5))

    def test_left_and_right_facing_normals_select_opposite_endpoints(self) -> None:
        self.assertTupleAlmostEqual(FIXTURE._thresholds((1.0, 0.0, 0.0)), (0.0, 1.0))
        self.assertTupleAlmostEqual(FIXTURE._thresholds((-1.0, 0.0, 0.0)), (1.0, 0.0))

    def test_diagonal_normals_have_complementary_horizons(self) -> None:
        self.assertTupleAlmostEqual(FIXTURE._thresholds((1.0, 1.0, 0.0)), (0.25, 0.75))
        self.assertTupleAlmostEqual(FIXTURE._thresholds((1.0, -1.0, 0.0)), (0.75, 0.25))

    def assertTupleAlmostEqual(self, actual: tuple[float, float], expected: tuple[float, float]) -> None:
        for actual_value, expected_value in zip(actual, expected):
            self.assertAlmostEqual(actual_value, expected_value, places=7)


if __name__ == "__main__":
    unittest.main()
