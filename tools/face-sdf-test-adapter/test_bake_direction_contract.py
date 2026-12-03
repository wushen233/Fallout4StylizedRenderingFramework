"""Regression tests for the source-facing light azimuth, independent of Blender."""

import math
import unittest

from bake_direction_contract import sun_yaw_degrees


class BakeDirectionTests(unittest.TestCase):
    def test_both_sweeps(self):
        for side, sign in (("left", -1.0), ("right", 1.0)):
            for angle in (0.0, 22.5, 45.0, 90.0, 135.0, 180.0):
                with self.subTest(side=side, angle=angle):
                    yaw = math.radians(sun_yaw_degrees(side, angle))
                    azimuth = math.radians(angle)
                    self.assertAlmostEqual(math.sin(yaw), sign * math.sin(azimuth))
                    self.assertAlmostEqual(-math.cos(yaw), math.cos(azimuth))

    def test_invalid_input(self):
        for side, angle in (("bad", 0), ("left", -1), ("right", 181), ("right", float("nan"))):
            with self.assertRaises(ValueError):
                sun_yaw_degrees(side, angle)


if __name__ == "__main__":
    unittest.main()
