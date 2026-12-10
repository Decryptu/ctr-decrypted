# 60 FPS mode

**OPTIONS → Video → 60 FPS (Next Load)** controls the mode. It is enabled by default and changes at the next level load. Replays restore the recorded mode.

## Recorded data stays in 30 FPS units

Keep retail ghost tapes and recorded AI laps in 30 FPS units so they work in both modes. Keep replay input in its recorded timing. When changing simulation code, check wall-clock duration and event counts separately: a timer can end on time while a collision or repeated event still runs twice as often. Frame-scaled helpers are in [macros.h](../include/macros.h).

## Checking

Run [the unattended race comparison](DEV-TOOLS.md#unattended-races) for physics, clocks and cross-mode ghosts. For visual or sound changes, compare at equal race time and include a transition or restart. Compare presentation pacing separately with `tools/decrypted/vsync-check.ps1`.

At 60 FPS a collision tested at more positions may land differently. Reproduce the same input first and inspect the first changed event before treating a later trace difference as a regression.
