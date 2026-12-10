# Pointers and the 64-bit engine

## PSX space and PSX addresses

Disc structures preserve their byte layout on every host. Use `PSX_PTR(T)` and `PSX_GET`/`PSX_SET` from [ctr_psx_ptr.h](../include/ctr_psx_ptr.h). Allocate host-built disc-format data with `PsxSpace_Alloc` so its addresses can be stored in those fields. A native instance lives in a PSX-space pool because level files can point at it.

Use native pointers and field access for ordinary runtime structs. Audit retail byte offsets, word copies and scratchpad offsets around widened fields. The compiler can catch a direct narrowing cast. An integer intermediate can hide it.

## Checking

Compare fixed-base and `-DCTR_FIXED_BASE=OFF` 64-bit builds against the 32-bit reference with the [hidden runner](DEV-TOOLS.md). Exercise a battle arena for the blank nav template, a converted track for visibility and movers, and the AP title screen for the relocated Roo. Compare traces and polygon dumps first when a different GPU or rasterizer changes pixels.

For matched PS1 code, run `python tools/matching/match.py check --reference-root <dir>` before and after against [the pinned retail inputs](../metadata/retail/ntsc-u-926/matching.json). Use a Linux filesystem with LF sources for the matching compiler.
