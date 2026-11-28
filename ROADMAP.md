# Roadmap

Open work only: what is in progress, what is planned, what may come, and what is not planned. A finished item is deleted. Standing design rules live in the doc of the feature they govern ([docs/](docs/)), not here.

- How to work on the project: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).
- What the upstream trackers say: [docs/UPSTREAM-ISSUES.md](docs/UPSTREAM-ISSUES.md).

## In progress
- macOS on Apple Silicon ([docs/MACOS.md](docs/MACOS.md)): built, packaged as an app, assembled into releases and updated like the other targets. Not yet checked: the in-game update on a Mac, which needs two releases that carry macOS; check it on the first update after the first release with macOS. Until that release, the Windows exe runs under CrossOver/Wine with GL 3.x (ctr-native #20, #33).

- Mario Kart 64 race courses ([TRACK-CONVERTER.md](docs/TRACK-CONVERTER.md#mario-kart-64)): the fixes for the last five failing courses (Sherbet Land's snow tunnel under its water level, Bowser's Castle's drawbridge skirt and jump, Royal Raceway's and Kalimari Desert's upside-down block normals, Wario Stadium's and Sherbet Land's floor check) wait for a full `track_batch.py mk64 --check` run; 11 of 16 passed before them.

## Planned
- Track converters for more games ([docs/TRACK-SOURCES.md](docs/TRACK-SOURCES.md)): Diddy Kong Racing's car courses, then one tile-map converter for Super Mario Kart and Super Circuit.
- Mario Kart 64 courses ([TRACK-CONVERTER.md](docs/TRACK-CONVERTER.md#mario-kart-64)): what moves (Toad's Turnpike's traffic, Kalimari Desert's train, D.K.'s Jungle Parkway's boat, Choco Mountain's rocks, piranha plants, Moo Moo Farm's cows and moles), Koopa Troopa Beach's and D.K.'s Jungle Parkway's palm trees, the Mario and Wario signs, Sherbet Land's ice as CTR ice, the four battle courses, and a release of the 16 race courses in the catalogue.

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
