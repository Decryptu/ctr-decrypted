# Candidate track sources

See the [roadmap](../ROADMAP.md) for priority and the [converter](TRACK-CONVERTER.md) for the shared pipeline.

| Game | Courses not already in MKDS | Storage | Format knowledge |
|---|---|---|---|
| Mario Kart 64 (converted) | 12 race, 4 battle | MIO0-compressed segments; course geometry is F3DEX display lists | Complete decompilation ([n64decomp/mk64](https://github.com/n64decomp/mk64)) |
| Diddy Kong Racing (N64) | 20 race, 4 battle, 5 boss | Rare's compressed asset tables: level headers, level models (segments of batches, triangles, vertices), object maps | Decompilation ([DavidSM64/Diddy-Kong-Racing](https://github.com/DavidSM64/Diddy-Kong-Racing)), targets the US build |
| Diddy Kong Racing DS | the 20 N64 courses remade, plus 4 of its own | `game/assets.bin`: one asset bank of 2305 entries addressed by 16-bit id; each `game/*.lev` is a list of ids; no Nitro formats inside | None known |
| Super Mario Kart | 16 race, 4 battle | Mode 7 tile maps (128×128 tiles of 8×8 pixels, compressed), one tileset and tile-behaviour table per theme, AI zones and target points, objects | Fully documented by Epic Edit and Data Crystal ([SMK notes](https://datacrystal.tcrf.net/wiki/Super_Mario_Kart)) |
| Mario Kart: Super Circuit | 16 race (its 20 SNES remakes repeat Super Mario Kart's layouts) | Mode 7 tile maps, sharing much of Super Mario Kart's structure | Partial: [AdvancedEdit6](https://github.com/aplerdal/AdvancedEdit6) edits tile maps, tilesets and palettes |
| Star Wars Episode I: Racer (N64) | 25 tracks | The PC game's block files (models tagged `Trak`, `Modl`, `Podd`, `Part`; splines; textures), compressed (`Comp`) on N64 | Community tools for the PC files ([OpenSWE1R](https://github.com/OpenSWE1R), [swe1r-assets](https://github.com/akopetsch/swe1r-assets), the blender-swe1r add-on with collision and splines) |
| Wacky Races (PS1, Appaloosa) | 20 tracks (5 worlds × 4: `CC`, `CT`, `DR`, `DT`, `SH`) and one `_B` file per world | One `FIMW00.1` container per track (`<world>/<world>_T<n>.WMI`, 1.5–1.8 MB), a typed chunk table with no names; `.STR` files are streamed audio and video | None known |

Diddy Kong Racing's N64 car courses fit CTR's driving. Its hovercraft and plane courses need different movement. The SNES and GBA tile maps can share a converter with game-specific readers. Episode I: Racer courses need substantial scale adjustment.
