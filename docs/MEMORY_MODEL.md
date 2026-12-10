# CTR memory model

The retail address and layout sources are [the executable region structs](../include/regionsEXE.h) and [the matching metadata](../metadata/retail/ntsc-u-926/matching.json). The native port compiles the overlays in while tracking the logically resident overlay for game transitions.

The mempack pressure mode exercises retail-sized allocation pressure. Check it when code adds level or overlay allocations. [Native pointer contracts](64BIT.md) explain which allocations must live in PSX space.

The scratchpad is shared by rendering, collision and effects. A helper can overwrite scratchpad state even when its arguments do not alias the caller's data. Preserve retail packet layout when changing primitive links so the native renderer can map 24-bit tokens back to host addresses.
