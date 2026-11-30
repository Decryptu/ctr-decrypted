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
| `20261129-180259` | Yoshi Valley | Fallen with no Aku Aku rescue |

For these captures, `level=6` is the host slot shared by offline custom tracks. New offline captures put the manifest pin and title in `where.txt`. Custom races routed through Archipelago record the LEV and VRM hashes and the title when it is available.

## 1. Leaving the course: no boundary, no rescue

- **Seen:** Choco Mountain, D.K.'s Jungle Parkway (river bank, road side), Frappe Snowland, Wario Stadium: the kart drives anywhere around the course and cuts whole sections. Yoshi Valley: a fall with no Aku Aku, a softlock. D.K.'s Jungle Parkway: the river has no floor, the kart falls through the level.
- **Current code:** a ground triangle whose three source vertices carry flag 2 requests Aku Aku, matching MK64's collision flag `0x800`. This adds 2,660 upward-facing rescue triangles across 11 courses. Ground below the source rescue height is clipped at that height, with the submerged side marked for rescue. Sherbet Land's dry snow tunnel keeps its source exception. Flat default-surface basins well below the entire route are rescue surfaces, including Yoshi Valley's canyon floor. The Jungle Parkway water mesh supplies a separate rescue surface at the river height.
- **Runtime:** a kart can request rescue without a saved ground block on a converted course. Aku Aku uses the kart's authored start-grid position and heading when there is no safe saved block. Falling below the LEV's representable height also requests rescue. Invalid checkpoint links or a full search without a safe spawn fall back to the last grounded quad, using its unsigned LEV vertex indices.
- **No-checkpoint fall:** hidden races clear the saved block and place the kart at Y = −32,770. All 16 MK64 packages and the MKDS Rainbow Road and Wario Stadium controls trigger Aku Aku and return to a grounded start-grid position facing the authored heading.
- **Race checks:** the Yoshi Valley canyon, Jungle Parkway river, and a source-marked slope on Choco Mountain all trigger Aku Aku and return the kart to drivable ground. Choco Mountain's rebuilt package hit all nine targeted rescue probes and completed two autopilot laps without recovery hops. A separate sample of 9,782 collision probes found zero holes and zero ground-layer errors. Checking all 16 source routes found no new rescue faces under route samples and all 128 grid positions still found drivable ground.
- **Start-grid approaches:** 32 native drives held full throttle across the road, two sides on each of the 16 courses. Six triggered Aku Aku and returned to ground, 11 drove on slow terrain, 14 finished below speed 450 without reaching slow terrain, and one repeatedly spun on the Koopa Troopa Beach approach. There were zero forced-flight frames.
- **Lap approaches:** 192 native drives held full throttle to both sides at six checkpoints spread across each of the 16 laps. Aku Aku returned 34 karts to ground, 44 reached slow terrain, three spun, 110 came to a stop or near stop, and one kept rolling back down a cliff. Six slope or barrier approaches and four late rescues were driven for 20.6 seconds to confirm the outcome. All runs exited cleanly with zero forced-flight frames and zero lap awards.
- **Reported shortcuts:** full-throttle drives from both Jungle Parkway shortcut captures trigger Aku Aku and return to ground. The reported Choco Mountain hills approach repeatedly tumbles. These checks cover the captured headings.
- **Choco Mountain cliff approaches:** two runs that were still moving after 8.3 seconds were extended to 20.6 seconds. One bank brought the kart to speed −132 and the other sent it back down toward the road. The source collision at the endpoints is unflagged Cliff, which has no terrain speed penalty. The results are consistent with the source collision and slope, so these approaches need no extra wall or rescue flag. [Surface types](https://raw.githubusercontent.com/n64decomp/mk64/master/include/mk64.h), [kart attribute tables](https://raw.githubusercontent.com/n64decomp/mk64/master/src/data/kart_attributes.c).
- **Grass:** MKDS's mud variants apply only to its own reader. Applying them to MK64's synthetic grass type gave that surface CTR's Mud. MK64 packages use the grass particles and sound from Slow Grass and a speed multiplier of 77/256, matching the midpoint of the source's four-tyre sum, about 0.26–0.34 on flat, straight grass. The separate 0.58 coefficient affects acceleration. Check the reachability of remaining off-road routes, including overlaps between rescue surfaces and regular collision. [Player controller](https://raw.githubusercontent.com/n64decomp/mk64/master/src/player_controller.c), [kart attribute tables](https://raw.githubusercontent.com/n64decomp/mk64/master/src/data/kart_attributes.c).
- **Rough ground:** three vertices with flag 1 mark the source terrain tumble surface. Converted collision preserves the underlying material and requests CTR's spin response when a kart crosses it at speed. This marks 778 source faces across five courses, with no hits on the sampled centre lines. On Choco Mountain a scripted drive into the marked slope enters the spin state.
- **Done when:** on every MK64 course, an autopilot run or a scripted drive off the route either is stopped, is slowed as much as MK64 slows it, or gets Aku Aku. Every point below the fall height returns the kart to the track.

## 2. One-sided walls

- **Seen:** D.K.'s Jungle Parkway's guard rails near the start, and Kalimari Desert's rails along the train tracks, stop a kart from the front only. From behind it drives through.
- **Current code:** the shared converter writes both windings once for each source wall after grid snapping, including MKDS walls. Generated flight-exit walls and solid scenery keep their intended direction. The 16 MK64 exports contain 14,724 paired wall pieces. Scripted drives hit the tested Jungle Parkway rail and three Kalimari Desert rail sections from both sides. The Kalimari kart stopped 25–27 LEV units from the wall plane in all six approaches. Check the adjacent stretches for unwanted stops in live races.

## 3. The drawn surface and the ground disagree

- **Seen:** D.K.'s Jungle Parkway (`174135`): the road drawn above the ground the kart stands on, hiding the kart's body. Frappe Snowland: the same at the road's sides.
- **Current code:** opaque, shallow road overlays flagged draw-only by MK64 become drivable when every sample follows underlying road and the difference is small. The source-coordinate check finds this condition in Yoshi Valley, Frappe Snowland and Jungle Parkway. The Jungle Parkway race trace at the reported spot settles 64 LEV units higher.
- **Collision checks:** all 16 courses completed a native autopilot lap and 248,470 in-game probes found no collision holes or incorrect source ground layers. A further 107,773 probes on the updated packages for Jungle Parkway and the five overlap-affected courses also found neither, and all six packages completed native laps. Thirty samples on four courses are more than 16 LEV units from the nearest drawn surface, including non-road geometry. The collision checker prints the largest differences with their location, terrain and material. Use `--draw-gaps <csv>` for every difference above the threshold.
- **Reachability checks:** 1,127,996 source-ground samples across Koopa Troopa Beach, Royal Raceway, Sherbet Land and Wario Stadium found zero holes or incorrect ground layers. Direct drives toward the largest draw gaps stopped short at walls or on a marked tumble slope. The converter's road-floor check found a drawn floor at all 155,818 sampled road points reachable from the route on those four courses.

## 4. Surfaces drawing over each other, and holes

- **Seen:** D.K.'s Jungle Parkway and Royal Raceway: surfaces fight where they meet or overlap (earth and grass edges). Choco Mountain (`173838`): hairline holes between shapes. Koopa Troopa Beach (`175647`): odd texture on both sides of the tunnel's holes. D.K.'s river: unclear whether the water is drawn at all.
- **Current code:** render refinement inserts T-junction vertices into their neighbour before splitting long edges. The MK64 reader drops repeated faces with the same winding, texture coordinates, colours and material, even when separate vertex records describe them. The Jungle Parkway river's separate translucent display list is drawn. Opaque and cutout passes use separate texture alpha. The reader applies the original course's runtime vertex colours to the waterfall and other affected geometry.
- **Visual check:** a fixed-camera comparison of the reported Choco Mountain seam drops from 24 exposed pixels to zero in the road crop. The grid at the Koopa Troopa Beach opening aligned with the waterfall's projected polygon edges. The renderer used to expand those polygons, blending the shared edges twice. Blended converted polygons now keep their original coverage. In an 800 × 600 fixed-camera comparison of the same package, the grid disappears, with 17,390 pixels changing in the 380 × 360 crop around the opening. The source's mottled rock texture and the translucent waterfall remain visible. The renderer change leaves all 480,000 pixels in the Choco Mountain control frame identical.
- **View-dependent materials:** the single exported mesh uses the most common source material for an exact opaque face. For coplanar faces that the source draws together, the first opaque face wins when the order agrees in every common view. For faces that never share a view, the more frequently drawn face has priority. Clipping uses the surviving geometry of the winning face. Fully opaque geometry in a section marked for cutouts follows the same rules. Textures with cutouts, translucent geometry and decal passes keep their separate geometry.
- **Overlap checks:** the original section-exclusive check sampled 679,936 points across five courses and found zero lost coverage. Samples with competing textures fell from 179,872 to 717 and from 93,958 to zero on the affected Royal Raceway faces. The fixed-camera race view loses the mottled overlap in the grass beside the turbo ramp. The draw-order check also removes all three Jungle Parkway overlaps, covering 691.5 source square units. A grid of 1,141,720 points across the two affected textures found 24,897 overlapping points before clipping, zero overlapping interiors afterward, and zero lost coverage. In a fixed-camera race view the three dirt triangles disappear from the grass edge. The 800 × 600 before and after frames differ at 35,072 pixels.
- **Rebuilt courses:** Jungle Parkway, Royal Raceway, Wario Stadium, Mario Raceway, Koopa Troopa Beach, Kalimari Desert and Luigi Raceway each completed a native lap with zero forced-flight frames, primitive reserve refusals, full render lists or dropped BSP records.
- **Shared converter regression:** MKDS Wario Stadium and Rainbow Road both rebuilt and completed a native autopilot lap. Across 20,026 collision probes there were zero holes and zero ground-layer errors. Rainbow Road retained its two flight records and used them in the race. Neither package uses MK64's grass multiplier.

## 5. Wrong terrain effects

- **Seen:** Frappe Snowland's snow off the road throws grass particles.
- **Current mapping:** off-road snow uses CTR Snow. Off-road dirt, off-road sand and wet sand use CTR Slow Dirt. Traces confirm Snow on Frappe Snowland, Slow Dirt on Kalimari Desert and Slow Grass on Mario Raceway. Sustained peak speeds were 55% on snow, 39% in the sampled dirt stretch and 31% on grass, relative to asphalt. CTR's particle and sound emitters use the corresponding terrain metadata.
- **Package and race checks:** the 16 local packages contain 699 Snow collision blocks on Frappe Snowland, 3,153 Slow Grass blocks across six courses and 1,492 Slow Dirt blocks across four courses. Scripted runs on Frappe Snowland, Mario Raceway and Kalimari Desert show white snow, green grass and orange dirt particles respectively. CTR uses ground sound 24 for both grass and dirt. Snow requests sound 23, whose sample is absent from the Crash Cove fallback bank. Standalone packages with driveable snow or ice now use Polar Pass's fallback bank and song when they have no admitted custom audio. In the same Frappe drive, the terrain emitter went from no sound allocation to sound 23 on all 261 moving, grounded snow frames above speed 2,500. Grass and dirt each kept sound 24 on all 298 equivalent frames. All three runs produced mixed PCM audio.

## 6. Jumps the kart should make on its own

- **Seen:** D.K.'s Jungle Parkway's river jump and Royal Raceway's big jump are flights (the kart carried on a path, [Flights](TRACK-CONVERTER.md#flights)). The owner wants real jumps: the kart comes off a turbo at full speed.
- **Current code:** the converter detects long gaps preceded by source boost ramps and emits a physical jump trigger. Lower gravity applies only over the gap. Steering, speed and landing use normal kart physics. Jungle Parkway and Royal Raceway both land in a scripted full-throttle approach using their own boost pads at 30 and 60 FPS. Both also complete an autopilot lap with no forced-flight frames.
- The MKDS moving-floor heuristic is disabled for MK64. It took Wario Stadium's stacked roads for a sudden climb and inserted an unnecessary flight.
- **Package check:** all 16 packages have zero forced-flight records. The two boost jump records are the only entries in the jump table.

## 7. Course objects and effects

The source initializes ordinary track objects, vehicles and special objects through separate entry points. Standard item boxes are imported on all 16 courses. The viewport draws the ROM's cloud and star sprites against the CTR sky gradient. [Special objects and sky initialization](https://github.com/n64decomp/mk64/blob/master/src/code_8006E9C0.c#L619-L946), [ordinary track objects](https://github.com/n64decomp/mk64/blob/master/src/racing/actors.c#L985-L1116), [object updates](https://github.com/n64decomp/mk64/blob/master/src/update_objects.c).

| Course | Objects and effects |
| --- | --- |
| Luigi Raceway | Trees, rotating hot-air balloon, moving item box, staging balloons, clouds |
| Moo Moo Farm | Trees, cows, moles and dirt bursts, clouds |
| Koopa Troopa Beach | Palms, elevated item box, 10 patrolling crabs, 10 animated gulls, clouds |
| Kalimari Desert | Cacti, trains and their exhaust, crossing signals, clouds |
| Toad's Turnpike | Cars, buses, tanker trucks, box trucks, stars |
| Frappe Snowland | Trees, 19 two-part snowmen with fragments, falling snow |
| Choco Mountain | Falling rocks |
| Mario Raceway | Trees, piranha plants, Mario signs, staging balloons, clouds |
| Wario Stadium | Wario signs, stars |
| Sherbet Land | 15 animated penguins, clouds |
| Royal Raceway | Trees, piranha plants, staging balloons, clouds |
| Bowser's Castle | Shrubs, 12 Thwomps, flame from all five statues |
| D.K.'s Jungle Parkway | Jungle trees, paddle boat and its exhaust, eight flickering torch sprites, grass-triggered Kiwano fruit |
| Yoshi Valley | Trees, rolling egg, four animated flagpoles, 15 patrolling hedgehogs, clouds |
| Banshee Boardwalk | Tilting trash bin, two bat swarms, two Boo groups, jumping Cheep Cheep |
| Rainbow Road | Three roaming Chain Chomps, ten neon signs, stars |

- **Finish marker:** D.K.'s Jungle Parkway has a checkered overhead marker centred on the start line. Its posts use the surrounding terrain height and are drawn only.
- **Item boxes:** Koopa Troopa Beach's separately spawned item box keeps its elevated collision centre. Luigi Raceway's rotating balloon and crate share the same height curve. The crate uses CTR's item selection. Regular item boxes follow the ground.
- **Patrols:** Crabs and hedgehogs follow ROM endpoints on the converted ground. Crab frames change with the patrol phase. The crab loop approximates the source state machine with repeated endpoint waits.
- **Snowmen:** The body and head share CTR's burst and regrowth animation. A body struck by a kart emits the ROM's snow shards around the impact.
- **Articulated models:** The converter reads the ROM armature and animation channels for gulls, penguins and Chain Chomps. The six shore penguins use repeating walks. Chomps use a closed, side-to-side path against traffic.
- **Course hazards and scenery:** Bowser's Castle uses the 150cc Thwomp roster with authored paths for horizontal patrols and CTR's solid and crush reactions. Both sizes of statue use the ROM's tinted particle sheet. Banshee Boardwalk uses proximity to trigger bat swarms and the Cheep Cheep jump. Its Boos use the shared mover behavior and two source poses. Distant neon signs fit inside the LEV coordinate limit by moving toward the course centre and scaling by the same amount.
- **Particles:** Start-area balloons rise once. Train and ferry exhaust starts from the live vehicle's chimney position. Falling snow uses the original texture and a viewport-relative field. Kiwano fruit targets each local driver's kart when it touches grass, with a CTR spin and a nudge back toward the route.

## 8. Start positions

- **Seen:** Toad's Turnpike's start grid is off to the side of the road.
- **Current code:** `start_grid` projects the positions from MK64's Grand Prix spawn routine onto the converter's start-line coordinates. The routine centers Turnpike at world X=0 and places every course's rows along world +Z. All eight source grid positions resolve to usable ground on all 16 courses. Rebuild and package them with the next catalogue.
