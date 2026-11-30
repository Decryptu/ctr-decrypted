import unittest
from types import SimpleNamespace

import numpy as np

from mk64_convert import Course
from trackconv import KCL_BOOST_RAMP, ramp_skirt


def road(height):
    return [(np.array((x, height, z), float), (x, z), (128, 128, 128), None)
            for x, z in ((0, 0), (0, 40), (80, 0))]


class SurfaceConversionTests(unittest.TestCase):
    def test_raised_copy_over_existing_road(self):
        base, duplicate, deck = road(0), road(20), road(37)
        duplicate[2][0][1] = 0  # sloped copy that rises from the base to 20 units above it
        course = Course.__new__(Course)
        course.scale = 1
        course.mats = [SimpleNamespace(polygon_attr=31 << 16, tex='road')]
        course.textures = SimpleNamespace(images={'road': np.full((2, 2, 4), 255, dtype=np.uint8)})
        course.triangles = [(0, base), (0, duplicate), (0, deck)]
        course.draw_only_ground = [(0, duplicate), (0, deck)]

        course.trim_draw_only_overlaps()

        self.assertEqual(len(course.triangles), 2)
        self.assertIs(course.triangles[0][1], base)
        self.assertIs(course.triangles[1][1], deck)

    def test_low_wall_at_boost_ramp_lip(self):
        floor = tuple(v[0] for v in road(0)) + (np.array((0, 1, 0), float),)
        ramp = (*floor, KCL_BOOST_RAMP << 8)
        flat_road = (*floor, 0)
        edge = tuple(np.array(p, float) for p in ((0, 0, 3), (0, 0, 30)))
        normal = np.array((-1, 0, 0), float)
        skirt = (*edge, np.array((0, -8, 3), float), normal, 0)
        retaining_wall = (*edge, np.array((0, -40, 3), float), normal, 0)

        self.assertTrue(ramp_skirt(skirt, [ramp], 1))
        self.assertFalse(ramp_skirt(skirt, [flat_road], 1))
        self.assertFalse(ramp_skirt(retaining_wall, [ramp], 1))


if __name__ == '__main__':
    unittest.main()
