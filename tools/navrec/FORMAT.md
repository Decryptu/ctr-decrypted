# AI lap recording container

`.navlap` is a little-endian binary format. V2 identifies a retail track by level ID. V3 identifies a custom track by UUID and navigation revision. V1 used a different magic and cannot be read as this format.

Reserved fields are written as zero. Readers ignore them and bound text reads to the field width even if no NUL is present. The [format reader and writer](../../ap/ap_navrec_format.h) and [round-trip harness](../test-navrec.c) are the executable reference.

## Layout

```
+--------------------------------------+  0x00
|  FileHeader            96/128 bytes  |
+--------------------------------------+  headerSize
|  LapDirectory[lapCount]    32 bytes  |
|  each, lapCount is 1 to 3            |
+--------------------------------------+  headerSize + 32*lapCount
|  Lap payloads, in directory order:   |
|    NavFrame[nodeCount]  20 bytes ea. |
|    timestamps[nodeCount] 4 bytes ea. |
+--------------------------------------+  totalSize - 8
|  Trailer: contentHash      8 bytes   |
+--------------------------------------+  totalSize
```

Payload offsets are not implied by the layout. Every lap payload is located
through the explicit `framesOffset` and `timestampsOffset` in its directory
entry, and a reader must validate those offsets rather than recompute them. The
writer emits them in directory order and contiguously, but a reader that assumes
so would be trusting the writer instead of checking the file.

### FileHeader, 96 or 128 bytes at 0x00

| Offset | Size | Type   | Field            | Value and meaning |
|--------|------|--------|------------------|-------------------|
| 0x00   | 4    | u8[4]  | magic            | `4E 41 56 32`, ASCII `NAV2`. The container family marker. Constant across format versions 2 and later. |
| 0x04   | 2    | u16    | formatVersion    | 2 for retail/legacy recordings; 3 for custom-track recordings. |
| 0x06   | 2    | u16    | headerSize       | 96 for v2; 128 for v3. The lap directory begins here. |
| 0x08   | 4    | u32    | totalSize        | Total file size in bytes, including the 8-byte trailer. |
| 0x0C   | 4    | s32    | levelId          | Engine `gGT->levelID` at record time. Retail recordings match this slot. For a custom recording it identifies which slot served the package. |
| 0x10   | 32   | u8[32] | clientVersion    | `CTR_AP_VERSION` from `ap/ap_version.h` at record time, NUL padded. Informational: a reader must not reject on it. It exists so a physics or recorder change in a later build can be traced to the laps it invalidated. |
| 0x30   | 32   | u8[32] | driverName       | Sanitized driver name, NUL padded. May be all-NUL, meaning the recorder had no name to write. |
| 0x50   | 2    | s16    | characterId      | `driver->driverID` of the recording player (`include/namespace_Vehicle.h`, offset 0x4A in `struct Driver`). -1 when unknown. |
| 0x52   | 2    | s16    | difficultyPreset | Engine AI-difficulty value in force at record time, as `g_config.aiDifficulty` stores it (0 vanilla, 0x50, 0xa0, 0xf0, 0x140, 0x280). -1 when unknown. |
| 0x54   | 1    | u8     | shortcutTier     | Declared shortcut-knowledge tier of the seed that was connected at record time. 0 unknown or no seed, 1 easy, 2 medium, 3 hard. Derived from `ctr_cfg.shortcut_knowledge` (0/1/2) plus one, and left at 0 when `ctr_cfg.schema_version` is 0, which is the engine's own "no slot data parsed" state. |
| 0x55   | 1    | u8     | lapCount         | 1 to 3. |
| 0x56   | 1    | u8     | navFrameSize     | 20. Written so a reader on a hypothetical future engine can refuse a file whose node stride it does not agree with, instead of walking it at the wrong pitch. A version 2 reader requires exactly 20. |
| 0x57   | 1    | u8     | reserved0        | 0. |
| 0x58   | 4    | u32    | trackKind        | 0 when the level shipped a retail nav table (`level1->LevNavTable` non-null with at least one non-null lane), 1 when it did not. Custom tracks are 1. This is the reason a lap's `shortcutFlag` can be "unknown" and is recorded separately so a consumer does not have to infer it. |
| 0x5C   | 4    | u32    | reserved1        | 0. |

Version 3 adds:

| Offset | Size | Type | Field | Value and meaning |
|--------|------|------|-------|-------------------|
| 0x60 | 1 | u8 | identityKind | 1, meaning a custom-track identity. |
| 0x61 | 3 | u8[3] | reserved | 0. |
| 0x64 | 16 | u8[16] | trackUuid | Permanent author-controlled package UUID. Renames, translations, textures and music do not change it. |
| 0x74 | 4 | u32 | navRevision | Navigation compatibility revision. The custom pages and content-plan races use the first four bytes of the LEV SHA-256 in digest order, with zero mapped to 1. Legacy event packages can configure a revision. |
| 0x78 | 8 | u8[8] | reserved | 0. |

A custom loader sets the active UUID and revision before bot navigation is
initialized and clears it before an ordinary retail load. Playback requires an
exact UUID and revision match. A v2 level-ID-only recording is never eligible
while a custom identity is active, even if both use the same physical slot.

### LapDirectory entry, 32 bytes, at headerSize + 32 * index

| Within | Size | Type | Field            | Value and meaning |
|--------|------|------|------------------|-------------------|
| 0x00   | 4    | u32  | nodeCount        | Decimated nodes in this lap. 8 to 1024 inclusive. |
| 0x04   | 4    | u32  | lapFrames        | Lap length in engine frames, which is the lap time. The recorder samples once per race frame, so this is also the number of raw samples the lap was driven over. |
| 0x08   | 4    | u32  | sampleCount      | Raw samples actually banked for this lap. Equal to `lapFrames` unless the per-lap sample cap was hit, in which case it is lower and the lap is marked dirty. Diagnostic only. |
| 0x0C   | 4    | u32  | framesOffset     | Absolute offset of this lap's `NavFrame` array. |
| 0x10   | 4    | u32  | timestampsOffset | Absolute offset of this lap's timestamp array. |
| 0x14   | 1    | u8   | cleanFlag        | 1 when the lap was clean, 0 otherwise. The writer saves clean laps. |
| 0x15   | 1    | u8   | shortcutFlag     | 0 no, 1 yes, 2 unknown. |
| 0x16   | 1    | u8   | laneHint         | 0 to 2. The engine lane this lap should fill by default. The writer assigns 0, 1, 2 in the order laps are written. |
| 0x17   | 1    | u8   | reserved0        | 0. |
| 0x18   | 2    | u16  | maskFires        | How many times the Mask held item was FIRED during this lap by the recording player. |
| 0x1A   | 2    | u16  | turboFires       | How many times the Turbo held item was fired during this lap. |
| 0x1C   | 4    | u32  | reserved1        | 0. |

### NavFrame record, 20 bytes

Written raw, exactly as the engine holds it, so the reader can hand the array
straight to `sdata->NavPath_ptrNavFrameArray[]` with no per-node conversion. The
layout is `struct NavFrame` from `include/namespace_Bots.h` and is repeated here
so a non-C reader can parse the file without the engine headers.

| Within | Size | Type | Field |
|--------|------|------|-------|
| 0x00   | 2 | s16   | pos.x |
| 0x02   | 2 | s16   | pos.y |
| 0x04   | 2 | s16   | pos.z |
| 0x06   | 4 | u8[4] | rot, of which only rot[1] (yaw, the CTR angle shifted right by 4) is meaningful for a ground path |
| 0x0A   | 2 | s16   | distToNextNavXYZ |
| 0x0C   | 2 | s16   | distToNextNavXZ |
| 0x0E   | 2 | s16   | flags |
| 0x10   | 2 | s16   | pathChangeOpcode |
| 0x12   | 1 | u8    | goBackCount |
| 0x13   | 1 | u8    | specialBits |

Positions use the engine's `Driver.posCurr >> 8` space. Keep the node stride compatible with the retail `NavFrame` layout.

### Timestamp array, 4 bytes per node

One little-endian `u32` frame index per node. The first is zero. Entries never decrease, and equal indices are valid. Frame counts use 30 FPS units.

### Trailer, 8 bytes at totalSize - 8

FNV-1a 64 of all prior bytes, offset basis `0xcbf29ce484222325` and prime `0x100000001b3`. This checksum detects corruption in transit or storage.

## Playback boundaries

Use the complete parser before admitting a recording. A rejected or incompatible recording leaves track navigation available. A custom UUID and navigation revision must match the loaded track even when two tracks use the same physical slot.

The loader clears lane changes and unsafe rewind flags. It rejects a constant checkpoint index because the engine can otherwise rewind forever. Keep checkpoint indices through decimation. A playable lane also needs a closed path and a blendable finish seam. Verify seams and intentional shortcuts in game in addition to the format tests.
