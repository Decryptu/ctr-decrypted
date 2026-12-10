# Track converters

The tools convert courses from your own Mario Kart DS or Mario Kart 64 ROM and your own NTSC-U CTR disc into a [custom track package](CUSTOM_TRACKS.md#3-the-package-format). Game-specific readers pass a course to `trackconv.build`. See [candidate formats](TRACK-SOURCES.md) for future readers.

## Use
1. Build CrashTeamEditor's headless converter once, from an MSYS2 shell:
   `MSYSTEM=MINGW32 /c/msys64/usr/bin/bash.exe -lc "bash tools/tracks/cte/build.sh C:/t/cte"`.
   It clones [CrashTeamEditor](https://github.com/mateusfavarin/CrashTeamEditor) (MIT) at a pinned commit, applies `crashteameditor.patch`, adds `headless.cpp` and builds `C:\t\cte\cte_headless.exe`. Python needs `numpy` and `Pillow`.
2. Convert: `python tools/tracks/mkds_convert.py <rom.nds> cross_course --title "Figure-8 Circuit" --disc <ctr-u.bin>`, or `python tools/tracks/mk64_convert.py <rom.z64> mario_raceway --title "Mario Raceway" --disc <ctr-u.bin>`. `--disc` is the player's CTR (USA) disc image, which the crate and fruit models come from. It writes the OBJ, LEV and probe points to `C:\t\<game>-<course>` and installs the package in its `packages` folder, printing the pin. The same input always gives the same pin. `--store <install>\assets\tracks\packages` installs into a game folder instead.
3. Check: `tools\tracks\check_track.ps1 -Course cross_course` (`-Work C:\t\mk64-mario_raceway` for another game's). It races three laps on autopilot, hidden and fast-forwarded (`devrun.ps1`), and prints `PASS` or what failed. Frames land in `<work>\shots`.

`tools/tracks/track_batch.py <mkds|mk64> <rom> --disc <ctr-u.bin> --check [--version X.Y.Z] [course ...]` does both for every race course of a game (`--version` is the package version they all get: the catalogue gives every track one), four races at a time, and prints a line for each; each course's output is in `convert.log` and `check.log` in its work folder.

## Movers

The converters bake moving parts and texture sequences into CTR assets. Check placement, visibility and collision independently. A visible object can still have an incorrect hit box, or be out of phase when the kart arrives.

## Pictures

`tools/tracks/track_picture.py` builds the Mods preview. Keep the visual framing useful at the menu thumbnail size.

## After CrashTeamEditor

`lev_patch.py` finishes the LEV. The collision-only subtree stays out of all visibility lists, while collision continues to use it. Ground normals must use the final quantized vertices. Test far faces and depth together when changing geometry: far simplification can bend thin or uneven faces, and overlapping solid and translucent surfaces need different depth rules.

## Checks

Run `tools/tracks/check_track.ps1` before play-testing. It exercises collision probes, visible ground, movers, and render budgets. Follow up with a lap on road edges, crossings and shortcuts, then inspect clipping, translucent effects and object timing in the far camera. Autopilot completion alone misses those problems. Use `tools/tracks/track_fps.ps1` for the performance cases in the [roadmap](../ROADMAP.md).

## Mario Kart 64

The source renderer selects display lists by view. A converted level combines them into one mesh. When changing the selection, check for overlapping coarse geometry at road edges and tunnels, and preserve the source collision independently. The [MK64 decompilation](https://github.com/n64decomp/mk64) provides the course, actor and collision reference.

Track titles follow the source game. Package metadata keeps the source game and a separate track key so remakes with the same title remain distinct in Play Solo and seeds.
