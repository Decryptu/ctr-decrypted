# Track sources: games to convert

What each candidate game stores for a course, how far its format is known, and the order converters get built in. Mario Kart DS and Mario Kart 64 convert ([TRACK-CONVERTER.md](TRACK-CONVERTER.md)); a new game needs only a reader.

## What a reader gives
A reader builds a course object and calls `trackconv.build` (`mk64_convert.Course` is the smallest example):
- `triangles` and `mats`: drawn triangles, each with a material carrying `nitro3d.Material`'s fields and a `tex0` that decodes its texture;
- `kcl`: collision triangles with a KCL attribute naming the surface, the first `ground_triangles` of them the course's own ground (it is centred on these); `source_ground()` for the collision check;
- `route` (one closed lap, each point with its half width), `start_line`, `start`, `item_boxes`, `wood_boxes`;
- `sky_colours()`, `below_horizon`, `picture()`, `credit`;
- what only MKDS has, empty elsewhere: loops, cannons, movers, texture patterns, overlays, water and far materials.

## The games

| Game | Courses not already in MKDS | Storage | Format knowledge |
|---|---|---|---|
| Mario Kart 64 (converted) | 12 race, 4 battle | MIO0-compressed segments; course geometry is F3DEX display lists | Complete decompilation ([n64decomp/mk64](https://github.com/n64decomp/mk64)) |
| Diddy Kong Racing (N64) | 20 race, 4 battle, 5 boss | Rare's compressed asset tables: level headers, level models (segments of batches, triangles, vertices), object maps | Decompilation ([DavidSM64/Diddy-Kong-Racing](https://github.com/DavidSM64/Diddy-Kong-Racing)), targets the US build |
| Diddy Kong Racing DS | the 20 N64 courses remade, plus 4 of its own | `game/assets.bin`: one asset bank of 2305 entries addressed by 16-bit id; each `game/*.lev` is a list of ids; no Nitro formats inside | None known |
| Super Mario Kart | 16 race, 4 battle | Mode 7 tile maps (128×128 tiles of 8×8 pixels, compressed), one tileset and tile-behaviour table per theme, AI zones and target points, objects | Fully documented by Epic Edit and Data Crystal ([SMK notes](https://datacrystal.tcrf.net/wiki/Super_Mario_Kart)) |
| Mario Kart: Super Circuit | 16 race (its 20 SNES remakes repeat Super Mario Kart's layouts) | Mode 7 tile maps, sharing much of Super Mario Kart's structure | Partial: [AdvancedEdit6](https://github.com/aplerdal/AdvancedEdit6) edits tile maps, tilesets and palettes |
| Star Wars Episode I: Racer (N64) | 25 tracks | The PC game's block files (models tagged `Trak`, `Modl`, `Podd`, `Part`; splines; textures), compressed (`Comp`) on N64 | Community tools for the PC files ([OpenSWE1R](https://github.com/OpenSWE1R), [swe1r-assets](https://github.com/akopetsch/swe1r-assets), the blender-swe1r add-on with collision and splines) |
| Wacky Races (PS1, Appaloosa) | 20 tracks (5 worlds × 4: `CC`, `CT`, `DR`, `DT`, `SH`) and one `_B` file per world | One `FIMW00.1` container per track (`<world>/<world>_T<n>.WMI`, 1.5–1.8 MB), a typed chunk table with no names; `.STR` files are streamed audio and video | None known |

### Mario Kart 64
Converted: the 16 race courses with what moves in them ([TRACK-CONVERTER.md](TRACK-CONVERTER.md#mario-kart-64)), in the track catalogue. Its battle courses wait for custom battle arenas (`ROADMAP.md`).

### Diddy Kong Racing
**Next.** 3D at kart scale, decompiled, but each course is built for a car, a hovercraft or a plane, and its level header says which. Only car courses convert to CTR: the hovercraft needs water to drive on and the plane needs open air. Checkpoints and AI nodes are objects in the course's object map, as are balloons (item boxes). The 4 courses only DKR DS has (`forward_meandering_mount`, `forward_splashdown_pass`, `forward_strangled_shrine`, `forward_thunder_cove`) need the DS asset bank reversed from nothing, so they come after the N64 courses, if at all.

### Super Mario Kart and Super Circuit
Flat courses: a tile map with a behaviour per tile (road, offroad, wall, pit, boost, jump bar, item panel, coins). One converter turns a tile map into a level: floor quads textured from the tiles, walls stood up along wall tiles, pits as kill planes, the AI target points as the route. Super Circuit shares enough of Super Mario Kart's structure to use the same back end with its own reader. Their eight courses that MKDS remade are already converted, in 3D. After Diddy Kong Racing, as one converter for both.

### Star Wars Episode I: Racer
3D with collision meshes and splines, and the PC format is mostly known, but its tracks are kilometres long at podracer speed: a CTR kart would need them scaled down by an order of magnitude and its lap would still run several minutes. Kept for after the kart racers.

### Wacky Races
A PS1 game, so its textures and geometry are already PS1-shaped, but nothing about `FIMW` is documented. The way in is retail: run it in PCSX-Redux and follow what the loader does with the chunk table. Last.
