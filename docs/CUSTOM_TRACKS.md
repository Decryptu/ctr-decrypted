# Custom tracks

Use **MODS** on the title screen to install a community track from Project Saphi or the Decrypted catalogue. Install from an xdelta patch with Select or drop the patch on the game window. In Arcade or Time Trial, move right past the last retail track page to race it.

## 3. The package format

Run `python tools/tracks/package.py --help` in the source checkout to package a LEV/VRM pair. [Manifest fixtures](../tools/fixtures/package-manifests.json) show accepted and refused cases, and [the parser](../platform/native_custom_package.cpp) defines the schema. To import a package by hand, place its directory at `assets/tracks/inbox/<pin>/`.

A pin identifies one immutable revision of the package. Changes to the manifest or its declared files need a new pin. Keep the UUID for a revision of the same track. Changes to the LEV or VRM start a distinct records and item-box placement identity. Use the package writer to calculate pins instead of renaming installed directories.

## 4. The Mods screen and the library

L1 and R1 change tabs. Cross installs, updates or opens options on an installed track. L2 refreshes and R2 searches. The Installed tab can turn a track off, remove it or check its files. Turning off removes the track from offline selection. A seed still uses the content it names.

The track picker shows which modes a track can run and explains when it refuses one. Keep the selector usable while jobs are running. Check a fresh installation and an already-installed revision when changing the Mods flow.

## 5. Project Saphi catalogue and install

Use the author's published files and credit. Keep package contents pinned to the exact source revision. If revision or permission is ambiguous, leave the player a source link. Optional music may be restored from Saphi separately from the race package. The game uses fallback music when the track's music is unavailable.

## 8. Savestates

Replays and savestates need the original executable and track files. Keep the package pin from the `F7` capture's `where.txt` when reporting a bug.

## 9. Time Trial records

A race in Arcade uses the lap count selected in the menu. A Time Trial uses the package's lap count. Custom record files are grouped by track layout, lap count and speed class, so a newer layout or a 200cc run cannot replace a Classic ghost.

## 11. Box Author Mode and the AI lap recorder

Follow the [box placement guide](https://github.com/Decryptu/ctr-decrypted/blob/main/docs/HELP_PLACE_BOXES.md) or the AI lap recording section of `SETUP.md` included in the download. Test authored placements in the same track revision, because room locations identify a placement in a particular layout.

## 12. The seed-bound path (Archipelago only)

Use **MODS → Seed** to find missing tracks for the current seed. Install the exact revision the room asks for. If the game cannot download it, the Seed tab lists the known import source when one exists. Play Solo can export a track's YAML from its Mods actions.

A content-plan seed pins the LEV/VRM bytes and declares the capabilities it needs. Keep logical identity, the selected race mode and the physical loader slot separate when changing the loader. Never use another revision to satisfy a room's content requirement.
