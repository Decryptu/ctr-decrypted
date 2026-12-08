# Roadmap

Open work only: what is in progress, what is planned, what may come, and what is not planned. A finished item is deleted. Standing design rules live in the doc of the feature they govern ([docs/](docs/)), not here.

- How to work on the project: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).
- What the upstream trackers say: [docs/UPSTREAM-ISSUES.md](docs/UPSTREAM-ISSUES.md).

## In progress
- Catch up with dowlle's `main` in both repos ([DEVELOPMENT.md](docs/DEVELOPMENT.md), upstream sync): the client (ctr-native-ap) is missing 0.3.0-alpha4 through 0.3.0-beta2. `python tools/decrypted/upstream_status.py` lists exactly what is missing. The apworld half (world and its `tools/`) is merged on `dev`.
  - Client: being merged on branch `sync/dowlle-beta2`, worktree `..\ctrd-sync`, with the merge of `clean/dowlle-main` in progress there (`git diff --name-only --diff-filter=U` lists what is left). dowlle follows ctr-native only up to early July while we follow it further, so most conflicts are dowlle's AP features landing in code ctr-native restructured: port each feature into our structure (ctr-native's names, `slots.inst`, the 64-bit engine's PSX-address data), never revert to dowlle's version of the function. dowlle's Options > Custom Tracks page is not built (CUSTOM_TRACKS.md, section 4); its changes this round (YAML export, install-missing notices, Relic Race data through installs, author credits, withdrawal by Saphi ID) are carried into the Mods screen by hand. After the merge: `merge_audit.py`, every build variant, the harnesses, CI, then merge into `dev`.
  - Afterwards, check dowlle's open issues against our build: #704 Pinstripe star icon, #677 credits crash, #499 second key requirement, #707 lost checks after a disconnect (likely fixed by their reconnect resend).
  - Not imported until they merge upstream: dowlle's open PRs (recorded AI lap uploads, 2P Adventure co-op, Wumpa World in Arcade, copied box spot files).

## Planned
- Track converters for more games ([docs/TRACK-SOURCES.md](docs/TRACK-SOURCES.md)): Diddy Kong Racing's car courses, then one tile-map converter for Super Mario Kart and Super Circuit.
- Custom battle arenas ([CUSTOM_TRACKS.md](docs/CUSTOM_TRACKS.md)): a package marked as an arena, listed and played from Battle (spawn points for four, weapon crates, no laps), which packages cannot be today. Then the converted arenas: Mario Kart 64's four battle courses and Mario Kart DS's six battle stages ([TRACK-CONVERTER.md](docs/TRACK-CONVERTER.md)).

## Maybe
- Track converters for Star Wars Episode I: Racer (needs its tracks scaled to kart size), Wacky Races PS1 and the four Diddy Kong Racing DS courses (both formats undocumented) ([docs/TRACK-SOURCES.md](docs/TRACK-SOURCES.md)).
- CTR Native Expanded's two-player co-op Adventure. The Archipelago client would need to know about a second player.
- More multiplayer from CTR Native Expanded: 3P/4P Arcade, eight racers in split screen, full-detail split screen, Oxide Station in multiplayer, race tracks in Battle, ending a race when one racer is left.
- Mirror mode, reverse tracks, Super/Ultra Hard, extra arcade modes, boss fights on any track (High Octane; CTR Native Expanded also has Super/Ultra Hard in Adventure, with matching relic and crystal times). Less useful for Archipelago play.
- Racers from other games (low priority): Mario Kart DS karts and drivers, or other PS1 formats, as custom racers.
- Better bots (low priority): smarter driving, item use, lines and shortcuts, with no stat advantage.
- PAL disc support (low priority): the port boots and plays from a PAL dump, with High Octane's multilanguage text. This is not taking single PAL assets or fixes onto the NTSC-U disc. Upstream removed it on purpose (ctr-native #51, #54).

## Not planned
- PS Vita and web builds, AdHoc netplay.
- Chaos effects as Archipelago traps or buffs (CTR Native Expanded's race effects). Trap items and their ids come from dowlle's apworld, which we follow; we add none of our own.
- High Octane's online leaderboard, which depends on its author's server.
- JP disc support: the port booting and playing from a Japanese dump. Upstream removed it on purpose (ctr-native #51). Single Japanese assets on the NTSC-U disc, such as Fake Crash ([CUSTOM_RACERS.md](docs/CUSTOM_RACERS.md)), are a separate thing.
- Travelling floors on converted courses (Bowser Castle's slabs, Delfino Square's drawbridge): the engine's track collision is static, so they keep a fixed shape ([TRACK-CONVERTER.md](docs/TRACK-CONVERTER.md)).
- Upstream's MSVC build (`build-msvc.bat`, the MSVC presets in `CMakePresets.json`). The client and our platform code use GCC extensions; Windows builds use MSYS2 MinGW32.
- Nitro-Fueled Engine Swap, Drift driving class and Ring Rally mode.
