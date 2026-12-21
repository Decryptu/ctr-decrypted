# Developer tools

Run hidden with an isolated run directory for each comparison. Automated button presses go to the game process.

```powershell
tools/decrypted/devrun.ps1 -Track 3 -Frames 3000 -From 1500 -Every 100 -RunDir C:/t/ctr-before -Out C:/t/ctr-before/shots
```

Use `Get-Help tools/decrypted/devrun.ps1 -Full` on Windows or `tools/decrypted/devrun.sh -h` on Linux and macOS. Pass the player's own NTSC-U disc if the runner has no configured disc. The runner prints the capture folder.

## Environment variables

The readers and defaults live in [native_dev.c](../platform/native_dev.c) and [native_dev_race.c](../platform/native_dev_race.c). Find the exact reader with `rg -n '"CTR_DEV_' platform game ap`. Pass switches as `-Env @{KEY='value'}` on PowerShell or `-E KEY=value` on the shell.

- `CTR_DEV_PAD=500:D,560:L,620:X` taps Down, Left and Cross at presented frames. A third field holds a button for that many frames. Other keys include `O S T Z 2 H J` for Circle, Square, Triangle, Start, L2, R1, L1.
- `CTR_DEV_DRIVE=0:X:20000,2000:L:600` times the script in milliseconds from the lights. Use it for cross-FPS input comparisons.
- `CTR_DEV_DUMP_FRAME`, `CTR_DEV_VRAM_DUMP` and `CTR_DEV_SHOT_PRESENTED` capture polygons, VRAM and the window-sized filtered image respectively. Compare presentation output at the same window and render sizes.
- `CTR_DEV_RACE=<level>` with `CTR_DEV_AUTOPILOT=1` starts a retail race. `CTR_DEV_MODE=tt` starts a Time Trial. `CTR_DEV_CUSTOM=<pin>` starts a track from the run directory's package store. Inspect its log if it falls back to a retail track.

## Capturing a frame while playing

Press **F7** in the game. Keep `where.txt` (level, camera, warp and presentation settings), the frame, polygons, the kart trace and the log together. To reproduce on a rebuilt executable use its `CTR_DEV_WARP` and camera as `CTR_DEV_CAMERA`. To replay the state, use `CTR_DEV_STATE_FILE` with `CTR_DEV_LOAD_STATE` on the original executable, after the correct level has loaded.

## Rounding detector

`tools/decrypted/nudge.ps1` compares a frame with and without a small camera nudge. A draw stage that changes under the integer nudge with PGXP Full may still be using the integer camera.

## Analysis scripts

Use `find_holes.py` on paired renders and `filter_check.py` on presented captures. If the first differing frame has the same polygon dump, inspect VRAM uploads and draw paths missing from that dump. For a crash, resolve addresses from `crash.txt` with `addr2line -f -p -e <exe> <addresses>`.

## Determinism and load addresses

Compare dumps and traces across different renderer backends. Compare pixels on the same backend. Savestates include live addresses and need the same executable and load address.

## Unattended races

```powershell
tools/decrypted/fps-parity.ps1 -Tracks 3
tools/decrypted/fps-parity.ps1 -Ghosts
```

These compare 30 and 60 FPS Time Trials. Use `fps-drive.ps1` for the same scripted input at both rates. The autopilot can repeat a failed jump until the frame limit, so inspect the trace before treating a timeout as a timing regression.

### Judder sweep

`tools/decrypted/judder_sweep.ps1 -Tracks 3 -NoHub` ranks camera and kart channels. Integer channels step by design. Start with the drawn camera channels, then check whether the recorded motion came from steering or rounding.

## Saves and progress

Generate a scratch save with `tools/decrypted/ctr_save.py`. Pass it via `-Save` and select the adventure slot with `CTR_DEV_PROFILE`. Keep the live save outside the run folder.

## Frame timing

Use `tools/decrypted/vsync-check.ps1` to compare presentation modes. Keep display refresh, window size and render scale fixed. For whole-loop AP frame-time captures (`--perf` and `tools/frame-report.py`), see [FRAME_TIMING.md](FRAME_TIMING.md).
