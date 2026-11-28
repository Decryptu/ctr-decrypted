# Track sources: games to convert after Mario Kart DS

What each candidate game stores for a course, how far its format is known, and the order converters get built in. The Mario Kart DS converter is described in [TRACK-CONVERTER.md](TRACK-CONVERTER.md); everything here reuses its back end (OBJ, CrashTeamEditor, `lev_patch.py`, the checks).

## What a converter needs from a game
`Course` in `mkds_convert.py` is where MKDS data enters the pipeline, and it is what a new game has to provide:
- drawn triangles with a material each (texture, UVs, vertex colours, two-sided or not, blend);
- collision triangles with a surface kind (road, offroad, wall, kill plane, boost, jump, mud, water);
- a closed route for one lap (CPU lanes, checkpoints, the minimap's trim), the start line and the spawns;
- item boxes, and objects as scenery or movers;
- a sky gradient or a backdrop model.

Today `Course` reads NitroFS and KCL types directly. Before a second game, split it: a game-neutral course (the list above, KCL types turned into surface kinds) and one reader per game. `convert` and `lev_patch.py` then take only the neutral course.

## The games

| Game | Courses not already in MKDS | Storage | Format knowledge |
|---|---|---|---|
| Mario Kart 64 | 12 race, 4 battle | MIO0-compressed segments; course geometry is F3DEX display lists | Complete decompilation ([n64decomp/mk64](https://github.com/n64decomp/mk64)) |
| Diddy Kong Racing (N64) | 20 race, 4 battle, 5 boss | Rare's compressed asset tables: level headers, level models (segments of batches, triangles, vertices), object maps | Decompilation ([DavidSM64/Diddy-Kong-Racing](https://github.com/DavidSM64/Diddy-Kong-Racing)), targets the US build |
| Diddy Kong Racing DS | the 20 N64 courses remade, plus 4 of its own | `game/assets.bin`: one asset bank of 2305 entries addressed by 16-bit id; each `game/*.lev` is a list of ids; no Nitro formats inside | None known |
| Super Mario Kart | 16 race, 4 battle | Mode 7 tile maps (128×128 tiles of 8×8 pixels, compressed), one tileset and tile-behaviour table per theme, AI zones and target points, objects | Fully documented by Epic Edit and Data Crystal ([SMK notes](https://datacrystal.tcrf.net/wiki/Super_Mario_Kart)) |
| Mario Kart: Super Circuit | 16 race (its 20 SNES remakes repeat Super Mario Kart's layouts) | Mode 7 tile maps, sharing much of Super Mario Kart's structure | Partial: [AdvancedEdit6](https://github.com/aplerdal/AdvancedEdit6) edits tile maps, tilesets and palettes |
| Star Wars Episode I: Racer (N64) | 25 tracks | The PC game's block files (models tagged `Trak`, `Modl`, `Podd`, `Part`; splines; textures), compressed (`Comp`) on N64 | Community tools for the PC files ([OpenSWE1R](https://github.com/OpenSWE1R), [swe1r-assets](https://github.com/akopetsch/swe1r-assets), the blender-swe1r add-on with collision and splines) |
| Wacky Races (PS1, Appaloosa) | 20 tracks (5 worlds × 4: `CC`, `CT`, `DR`, `DT`, `SH`) and one `_B` file per world | One `FIMW00.1` container per track (`<world>/<world>_T<n>.WMI`, 1.5–1.8 MB), a typed chunk table with no names; `.STR` files are streamed audio and video | None known |

### Mario Kart 64
The closest to MKDS: 3D courses at kart scale. The decompilation gives each course's display lists (drawn mesh and textures), the surface type the game assigns to each collision section, the waypoint paths (one to four per course: route, lanes, checkpoints), item boxes, trees and other actors, and the start grid. The four N64 courses MKDS remade (Moo Moo Farm, Frappe Snowland, Choco Mountain, Banshee Boardwalk) can be compared with their MKDS conversions. A F3DEX display-list runner takes the place of `nitro3d`. **First.**

### Diddy Kong Racing
3D at kart scale, decompiled, but each course is built for a car, a hovercraft or a plane, and its level header says which. Only car courses convert to CTR: the hovercraft needs water to drive on and the plane needs open air. Checkpoints and AI nodes are objects in the course's object map, as are balloons (item boxes). The 4 courses only DKR DS has (`forward_meandering_mount`, `forward_splashdown_pass`, `forward_strangled_shrine`, `forward_thunder_cove`) need the DS asset bank reversed from nothing, so they come after the N64 courses, if at all. **Second.**

### Super Mario Kart and Super Circuit
Flat courses: a tile map with a behaviour per tile (road, offroad, wall, pit, boost, jump bar, item panel, coins). One converter turns a tile map into a level: floor quads textured from the tiles, walls stood up along wall tiles, pits as kill planes, the AI target points as the route. Super Circuit shares enough of Super Mario Kart's structure to use the same back end with its own reader. Their eight courses that MKDS remade are already converted, in 3D. **Third**, as one converter for both.

### Star Wars Episode I: Racer
3D with collision meshes and splines, and the PC format is mostly known, but its tracks are kilometres long at podracer speed: a CTR kart would need them scaled down by an order of magnitude and its lap would still run several minutes. Kept for after the kart racers.

### Wacky Races
A PS1 game, so its textures and geometry are already PS1-shaped, but nothing about `FIMW` is documented. The way in is retail: run it in PCSX-Redux and follow what the loader does with the chunk table. Last.
