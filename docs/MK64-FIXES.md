# MK64 courses: open fixes

The owner's playtest of the 16 Mario Kart 64 courses (catalogue v1.6.0, game v1.20.0) found the problems below. Almost none is one course's problem: each section is one root cause, fixed once in the converter (`tools/tracks/mk64_convert.py`, `trackconv.py`) or the game, then checked on every course it can touch, MKDS's 32 included where the code is shared. The courses named are where it was seen, not the whole list. Delete a section when it is fixed and released; delete this file and its `ROADMAP.md` row when it is empty.

What each section says about the code is the current state, read from the source. A "Likely cause" is not proven yet: confirm it first against MK64 itself (its decompilation, the ROM, `mkds_view.py`-style renders), never against an earlier build, and prove each fix with numbers on drawn output or a race trace (`find_holes.py`, `collision_check.py`, `check_track.ps1`, captures from fixed `CTR_DEV_CAMERA` positions).

## The owner's captures

`F7` folders in `C:\Users\gurva\Games\CTR\CTR Decrypted\debug\captures\`. They were made with that folder's `ctr_native_ap.exe` (v1.20.0) and the v1.6.0 packages: a `state.ctrstates` loads only in that exact exe ([DEV-TOOLS.md](DEV-TOOLS.md)). `where.txt` has the `CTR_DEV_WARP` and `camera` lines.

| Folder | Course | What |
|---|---|---|
| `20261129-173555` | Choco Mountain | Off the road, driving over the hills |
| `20261129-173838` | Choco Mountain | Hairline holes between surfaces |
| `20261129-174135` | D.K.'s Jungle Parkway | Only the kart's wheels show: the drawn road is above the ground the kart stands on |
| `20261129-174607` | D.K.'s Jungle Parkway | Shortcut along the river bank |
| `20261129-174742` | D.K.'s Jungle Parkway | Shortcut beside the road |
| `20261129-175647` | Koopa Troopa Beach | The rock's tunnel: odd texture on both sides of the holes |
| `20261129-180259` | Probably Yoshi Valley (minimap; y -3600) | Fallen with no Aku Aku rescue |

**Tool fix first:** `where.txt` says `level=6` for a custom track and nothing about which one. An `F7` capture on a custom track must record the package pin and title (`platform/native_dev*.c`, the capture writer), or every report needs the frames read by eye, as above.

## 1. Leaving the course: no boundary, no rescue

- **Seen:** Choco Mountain, D.K.'s Jungle Parkway (river bank, road side), Frappe Snowland, Wario Stadium: the kart drives anywhere around the course and cuts whole sections. Yoshi Valley: a fall with no Aku Aku, a softlock. D.K.'s Jungle Parkway: the river has no floor, the kart falls through the level.
- **Current code:** walls come only from MK64 triangles whose normal is mostly horizontal (`collision`: "the game tests a triangle facing most along y as ground"). The fall floor is built `FALL_DEPTH` under the lowest collision, or at the course's `fall` height (`D_8015F8E4`), and left out in `FALL_CELL` squares over dry ground under it (`dry`).
- **Likely causes, to confirm:**
  - MK64 calls Lakitu whenever a kart goes under the course's fall height, whatever ground is there. Here a kart that lands on real collision under that height (a canyon floor, a riverbed) just stands there. Ground under the fall height should be a fall surface (Aku Aku), not a floor.
  - MK64's water (D.K.'s river) is a Lakitu height, not a floor. It needs a fall surface at the water's height, and the water drawn (see 4).
  - MK64's off-road drag is huge (0.58 for what lies off the road, `SURFACES` comment). CTR's `Slow Grass` slows far less, so routes MK64 makes useless are fast here. Compare the two games' off-road top speeds and pick the CTR terrain (or a stronger one) to match.
  - Places MK64 keeps a kart out of with invisible walls or out-of-bounds surfaces (`0xfd`, etc.) may not all be read. List every surface and every collision list `render_courses.c` and `collision.c` use, and check each is converted.
- **Done when:** on every MK64 course, an autopilot run or a scripted drive off the route either is stopped, is slowed as much as MK64 slows it, or gets Aku Aku. Every point below the fall height returns the kart to the track.

## 2. One-sided walls

- **Seen:** D.K.'s Jungle Parkway's guard rails near the start, and Kalimari Desert's rails along the train tracks, stop a kart from the front only. From behind it drives through.
- **Likely cause:** MK64 tests a wall from both sides; a CTR wall quadblock stops a kart from its front. A thin wall MK64 collides with from both sides needs a back-facing copy, or the CTR wall test needs to collide from both sides. Find out which side CTR tests first (the game's wall collision code), then fix it for every course, MKDS's thin walls included.

## 3. The drawn surface and the ground disagree

- **Seen:** D.K.'s Jungle Parkway (`174135`): the road drawn above the ground the kart stands on, hiding the kart's body. Frappe Snowland: the same at the road's sides.
- **Likely cause:** MK64 draws its display lists and collides with other triangles. Where the two differ in height, the kart sinks into what is drawn. `collision_check.py` already measures "drawn surface - game ground" (p99 and how many points are over 16 units): run it on every MK64 course, and fix at the root, by snapping or by building the floor from what is drawn where they match, not by moving one course.

## 4. Surfaces drawing over each other, and holes

- **Seen:** D.K.'s Jungle Parkway and Royal Raceway: surfaces fight where they meet or overlap (earth and grass edges). Choco Mountain (`173838`): hairline holes between shapes. Koopa Troopa Beach (`175647`): odd texture on both sides of the tunnel's holes. D.K.'s river: unclear whether the water is drawn at all.
- **Likely causes:** MK64 draws decals (a second surface on the first, through its render mode) where CTR has none, so coplanar surfaces fight (`overlays` in `mk64_convert.py` handles part of it). The holes are seams `overlap_tjunctions` does not close ([TRACK-CONVERTER.md](TRACK-CONVERTER.md)). For the water and the tunnel, compare with MK64's own render (render mode, both sides, alpha) for each display list.
- **Prove with:** `find_holes.py` totals before and after on every MK64 course; A/B captures from fixed cameras.

## 5. Wrong terrain effects

- **Seen:** Frappe Snowland's snow off the road throws grass particles.
- **Likely cause:** `SURFACES` turns MK64's surface types into a few KCL classes (road, off-road, weak off-road), which lose the material. The CTR terrain (and its particles and sound) should follow MK64's material: snow, sand, dirt, grass. A new KCL class where CTR has a fitting terrain, as ice got `0x18`.

## 6. Jumps the kart should make on its own

- **Seen:** D.K.'s Jungle Parkway's river jump and Royal Raceway's big jump are flights (the kart carried on a path, [Flights](TRACK-CONVERTER.md#flights)). The owner wants real jumps: the kart comes off a turbo at full speed.
- **To do:** make a gap a jump when a CTR kart can clear it at the speed the course gives it there (after its boost pads), shaping the take-off into a ramp if needed (a kicker at the island's end on D.K.'s, the ramp's lip on Royal Raceway). Geometry changes for this are accepted. A flight stays only for what no tuning can jump. Check with the autopilot and with a human-style approach speed.

## 7. Missing objects

- **Seen:** Bowser's Castle has no Thwomps. Banshee Boardwalk has none of its bats, Boos or fish. D.K.'s Jungle Parkway has no start banner or flag.
- **To do:** go through each course's actors and extra display lists in the decompilation (`spawn_course_actors`, `render_<course>`, `update_<course>`, the object spawners) and list what is not converted. Build the missing ones as movers (`mkds_movers.py`; MKDS's Bowser Castle Thwomps may already be one to reuse). Check the other 14 courses the same way: what one list shows missing elsewhere is part of this.

## 8. Start positions

- **Seen:** Toad's Turnpike's start grid is off to the side of the road.
- **Likely cause:** the grid is placed by a rule from the path's start (`GRID_SIDE`, `GRID_FIRST`, `GRID_STEP`, `start_line`). Take the start positions from what the game itself does for each course (its spawn code), so no course needs its own exception.
