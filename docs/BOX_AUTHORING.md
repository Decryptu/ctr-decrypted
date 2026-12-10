# Box placement authoring

Use the [player guide](HELP_PLACE_BOXES.md) for the editor, controls and exports. Keep contributions as exported files so placement review can check the same coordinates the player submitted.

## The file

Retail records use a numeric `level_id`, signed 16-bit `pos` in LEV world units and engine `rot_y` (0x1000 per turn). Keep each row on one line for the import scanner. Custom records bind placements to the package UUID and exact LEV/VRM content.

### The row is a ground anchor, and the crate is lifted off it

The exported point is the kart's ground anchor. Preview and runtime lift the crate by its measured base offset. Check pickup collision against the spawned crate so contact follows what the player sees. Exercise a ramp or uneven ground when reviewing an offset change.

Review existing placement order before moving or inserting an entry. Order can define the Archipelago location identity for rooms generated with those placements.
