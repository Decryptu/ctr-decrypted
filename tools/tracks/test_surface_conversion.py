import struct
import unittest
from types import SimpleNamespace

import numpy as np

import lev_patch
import mk64
from mk64_convert import Course, WALL, lit_colour, split_face
from trackconv import KCL_BOOST_RAMP, ONE_SIDED_WALL, ground_under, overlap_floor_wall_seams, pair_quads, ramp_skirt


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

    def test_sloped_drop_lip_collides_from_below_only(self):
        course = Course.__new__(Course)
        course.scale = 1
        floor = (*[v[0] for v in road(0)], np.array((0, 1, 0), float), 0)
        # Top edge slopes by 2 units and its highest corner sits on the road's lateral edge (z=40).
        wall = (*[np.array(v, float) for v in ((0, -2, 0), (0, 0, 40), (0, -30, 40))],
                np.array((-1, 0, -0.02), float), WALL << 8)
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

    def test_collision_rises_to_close_visible_floor_without_a_step(self):
        course = Course.__new__(Course)
        course.scale = 1
        course.mats = [SimpleNamespace(polygon_attr=31 << 16, tex='road')]
        course.textures = SimpleNamespace(images={'road': np.full((2, 2, 4), 255, dtype=np.uint8)})
        cover = [(np.array((x, 5, z), float), (x, z), (128, 128, 128), None) for x, z in ((-10, -10), (-10, 100), (140, -10))]
        course.triangles = [(0, cover)]  # over the first collision triangle, not the far corner of the second
        up = np.array((0, 1, 0), float)
        covered = [np.array(p, float) for p in ((0, 0, 0), (0, 0, 40), (80, 0, 0))]
        beside = [np.array(p, float) for p in ((0, 0, 40), (80, 0, 40), (80, 0, 0))]
        course.kcl = [(*covered, up, 0), (*beside, up, 0)]
        course.surfaces = [0xff, 0xff]

        course.match_drawn_floor()

        self.assertAlmostEqual(ground_under(20, 10, 100, course.kcl)[0], 5)
        # the neighbour shares the raised corners, so the two meet: no riser between them
        corners = {tuple(np.round(p, 6)) for tri in course.kcl for p in tri[:3]}
        self.assertEqual(len(corners), 4)
        self.assertAlmostEqual(ground_under(79.9, 39.9, 100, course.kcl)[0], 0, delta=0.2)

    def test_ground_reaches_the_foot_of_a_leaning_face(self):
        course = Course.__new__(Course)
        course.scale = 1
        up = np.array((0, 1, 0), float)
        sand = [np.array(p, float) for p in ((0, 0, 0), (0, 0, 40), (-80, 0, 0))]
        # a rock face rising from 6 units beyond the sand's edge and leaning back over it
        foot, top = 6, -10
        rock = [np.array(p, float) for p in ((foot, -1, -10), (foot, -1, 50), (top, 30, 20))]
        lean = np.cross(rock[1] - rock[0], rock[2] - rock[0])
        course.kcl = [(*sand, up, 0), (*rock, lean / np.linalg.norm(lean), WALL << 8)]
        course.surfaces = [0xff, 0xff]

        self.assertEqual(course.close_floor_slits(), 1)
        self.assertIsNotNone(ground_under(3, 20, 10, course.kcl))

    def test_collapsed_footprint_leaves_floor_intact(self):
        floor = [dict(pos=v[0]) for v in road(0)]
        point = np.array((15, 3, 10), float)

        inside, outside = split_face(floor, [point] * 3, (2, 0))

        self.assertEqual(inside, [])
        self.assertEqual(len(outside), 1)
        self.assertIs(outside[0], floor)

    def test_shared_floor_wall_and_slope_edges_stay_watertight(self):
        floor = [dict(pos=v[0]) for v in road(0)]
        wall = [floor[1], floor[0], dict(pos=np.array((0, 20, 0), float))]
        bank = [floor[0], floor[1], dict(pos=np.array((-20, -10, 0), float))]
        [(render_floor, _), (render_wall, _), (render_bank, _)] = overlap_floor_wall_seams(
            [(floor, 'road'), (wall, 'wall'), (bank, 'bank')], 4)

        self.assertIs(render_floor, floor)
        self.assertIs(render_wall, wall)
        self.assertIs(render_bank, bank)

    def test_floor_reaches_across_a_slit_to_a_face_it_never_met(self):
        floor = [dict(pos=v[0]) for v in road(0)]
        rock = [dict(pos=np.array(p, float)) for p in ((-2, 0, 40), (-2, 0, 0), (-30, 20, 20))]
        [(render_floor, _), (render_rock, _)] = overlap_floor_wall_seams([(floor, 'sand'), (rock, 'rock')], 1)

        self.assertIs(render_rock, rock)
        np.testing.assert_allclose(render_floor[0]['pos'], (-3, -0.25, 0))
        np.testing.assert_allclose(render_floor[1]['pos'], (-3, -0.25, 40))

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

    def test_thin_fence_kept_while_wide_stair_dropped(self):
        # A 10-unit-high wall with a 6-unit-wide top cap (wooden fence) stays solid;
        # a 10-unit-high wall with a 30-unit-wide upper tread (staircase) is dropped.
        def quad_floor(x0, x1, y, z0=-20, z1=20):
            up = np.array((0.0, 1.0, 0.0))
            return [
                (np.array((x0, y, z0)), np.array((x0, y, z1)), np.array((x1, y, z0)), up, 0),
                (np.array((x1, y, z0)), np.array((x0, y, z1)), np.array((x1, y, z1)), up, 0),
            ]
        wall = (np.array((0.0, 10.0, -20.0)), np.array((0.0, 10.0, 20.0)), np.array((0.0, 0.0, 0.0)),
                np.array((1.0, 0.0, 0.0)), WALL << 8)
        lower = quad_floor(0.0, 30.0, 0.0)

        course = Course.__new__(Course)
        course.scale = 1.0
        fence_tris = lower + quad_floor(-6.0, 0.0, 10.0) + [wall]
        course.surfaces = [0] * len(fence_tris)
        kept_fence = course.drop_buried_walls(fence_tris)
        self.assertEqual(sum(1 for t in kept_fence if (t[4] >> 8) & 0xff == WALL), 1)

        stair_tris = lower + quad_floor(-30.0, 0.0, 10.0) + [wall]
        course.surfaces = [0] * len(stair_tris)
        kept_stair = course.drop_buried_walls(stair_tris)
        self.assertEqual(sum(1 for t in kept_stair if (t[4] >> 8) & 0xff == WALL), 0)

    def test_pair_quads_rejects_near_straight_corner(self):
        # Two triangles sharing (0,0)-(10,0) where the 4th corner (5, 0.05) creates a ~179 deg corner
        def v(x, z):
            return {'pos': np.array((x, 0.0, z)), 'uv': np.array((x / 10.0, z / 10.0)), 'col': np.array((1.0, 1.0, 1.0))}
        t1 = ([v(0, 0), v(10, 0), v(5, -10)], 'm')
        t2 = ([v(10, 0), v(0, 0), v(5, 0.05)], 'm')
        quads, tris = pair_quads([t1, t2], max_dev=0.05)
        self.assertEqual(len(quads), 0)
        self.assertEqual(len(tris), 2)


if __name__ == '__main__':
    unittest.main()
