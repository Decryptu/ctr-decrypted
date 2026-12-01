import struct
import unittest
from types import SimpleNamespace

import numpy as np

import lev_patch
import mk64
from mk64_convert import Course, WALL, lit_colour, split_face
from trackconv import KCL_BOOST_RAMP, ONE_SIDED_WALL, ground_under, overlap_floor_wall_seams, ramp_skirt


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

    def test_unmarked_display_copy_does_not_replace_collision(self):
        base, duplicate, deck = road(0), road(12), road(20)
        normal = np.array((0, 1, 0), float)
        course = Course.__new__(Course)
        course.scale = 1
        course.mats = [SimpleNamespace(polygon_attr=31 << 16, tex='road')]
        course.textures = SimpleNamespace(images={'road': np.full((2, 2, 4), 255, dtype=np.uint8)})
        course.triangles = [(0, base), (0, duplicate), (0, deck)]
        course.draw_only_ground = []
        collision = [(*[v[0] for v in face], normal, 0) for face in (base, deck)]

        course.trim_draw_only_overlaps(collision)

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

    def test_drop_face_collides_from_below_only(self):
        course = Course.__new__(Course)
        course.scale = 1
        floor = (*[v[0] for v in road(0)], np.array((0, 1, 0), float), 0)
        wall = (*[np.array(v, float) for v in ((0, 0, 5), (0, 0, 20), (0, -30, 5))],
                np.array((-1, 0, 0), float), WALL << 8)
        course.surfaces = [0xff, 0xff]
        result = course.drop_buried_walls([floor, wall])
        self.assertEqual(len(result), 2)
        self.assertEqual(result[-1][4], (WALL << 8) | ONE_SIDED_WALL)

    def test_actor_light_keeps_rgb_channels(self):
        course = mk64.Course.__new__(mk64.Course)
        commands = struct.pack('>6I', 0x03860010, 0x06000018, 0x03880010, 0x06000028, 0xb8000000, 0)
        directional = struct.pack('>3B5x3b5x', 11, 38, 164, 0, 127, 0)
        course.seg = {6: commands + directional + bytes((4, 15, 65))}
        rsp = mk64.RSP()
        list(course.run(0x06000000, rsp))
        self.assertEqual(lit_colour((0, 127, 0), rsp.state), (15, 53, 229))
        self.assertEqual(lit_colour((0, 128, 0), rsp.state), (4, 15, 65))

    def test_banked_collision_matches_close_visible_floor(self):
        course = Course.__new__(Course)
        course.scale = 1
        course.mats = [SimpleNamespace(polygon_attr=31 << 16, tex='road')]
        course.textures = SimpleNamespace(images={'road': np.full((2, 2, 4), 255, dtype=np.uint8)})
        course.triangles = [(0, road(5)), (0, road(40))]
        collision = [v[0] for v in road(0)]
        collision[1][1] = -20
        normal = np.cross(collision[1] - collision[0], collision[2] - collision[0])
        course.kcl = [(*collision, normal / np.linalg.norm(normal), 0)]
        course.surfaces = [0xff]

        course.match_drawn_floor()

        self.assertAlmostEqual(ground_under(20, 10, 100, course.kcl)[0], 5)
        self.assertAlmostEqual(ground_under(5, 28, 100, course.kcl)[0], -14)

    def test_collapsed_footprint_leaves_floor_intact(self):
        floor = [dict(pos=v[0]) for v in road(0)]
        point = np.array((15, 3, 10), float)

        inside, outside = split_face(floor, [point] * 3, (2, 0))

        self.assertEqual(inside, [])
        self.assertEqual(len(outside), 1)
        self.assertIs(outside[0], floor)

    def test_floor_wall_render_overlap_leaves_wall_intact(self):
        floor = [dict(pos=v[0]) for v in road(0)]
        wall = [floor[1], floor[0], dict(pos=np.array((0, 20, 0), float))]
        [(render_floor, _), (render_wall, _)] = overlap_floor_wall_seams([(floor, 'road'), (wall, 'wall')], 1)

        self.assertIs(render_wall, wall)
        np.testing.assert_array_equal(render_floor[0]['pos'], (-1, 1, 0))
        np.testing.assert_array_equal(render_floor[1]['pos'], (-1, 1, 40))
        np.testing.assert_array_equal(render_floor[2]['pos'], (80, 0, 0))

    def test_physical_jump_gate_flags(self):
        data = bytearray(512)

        def pointer(at, target):
            struct.pack_into('<I', data, at, target)

        gate = {'gate': [320, 320, -36], 'points': [[0, 0, 0, 0, 4096, 0]]}
        lev_patch.add_flights(data, pointer, [gate, dict(gate, from_ground=True)])
        _, table = struct.unpack_from('<II', data, lev_patch.OFF_NUM_FLIGHTS)
        old, new = (struct.unpack_from('<I', data, table + i * 8 + 4)[0] for i in range(2))
        self.assertEqual(struct.unpack_from('<h', data, old + 6)[0], 0)
        self.assertEqual(struct.unpack_from('<h', data, new + 6)[0], lev_patch.FLIGHT_GATE_FROM_GROUND)


if __name__ == '__main__':
    unittest.main()
