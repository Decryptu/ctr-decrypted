# Roadmap

Open work only: what is in progress, what is planned, what may come, and what is not planned. A finished item is deleted. Standing design rules live in the doc of the feature they govern ([docs/](docs/)), not here.

- How to work on the project: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).
- What the upstream trackers say: [docs/UPSTREAM-ISSUES.md](docs/UPSTREAM-ISSUES.md).

## In progress
- Catch up with dowlle's `main` in both repos ([DEVELOPMENT.md](docs/DEVELOPMENT.md), upstream sync): the client (ctr-native-ap) and the apworld are each a full release line behind, missing 0.3.0-alpha4 through 0.3.0-beta2. `python tools/decrypted/upstream_status.py` lists exactly what is missing. Steps, each its own merge on `dev` with green CI and a green full `CTR world` run before the next:
  1. Apworld: import with `sync-upstream.ps1`, merge `clean/apworld-main`. Generation fixes come first so the client merge has a matching world.
  2. Client: import and merge `clean/dowlle-main`. Expect conflicts in custom tracks, the in-game tracker, Play Solo and hub code, where we changed the same areas. Resolve each by keeping the better solution, and keep our own features working.
  3. Afterwards, re-read `docs/UPSTREAM-ISSUES.md` against dowlle's open issues (#704 Pinstripe star icon, #677 credits crash, #499 second key requirement, #707 lost checks after a disconnect, likely fixed by their reconnect resend) and check each in our build.
  Not imported until they merge upstream: dowlle's open PRs (recorded AI lap uploads, 2P Adventure co-op, Wumpa World in Arcade, copied box spot files).
- Converted-track frame budget ([TRACK-CONVERTER.md](docs/TRACK-CONVERTER.md#checks)): reduce CPU terrain-rendering time in dense and open scenes. The target is 60 FPS at 1080p with eight karts, far camera and increased draw distance. Mario Raceway, Rainbow Road, Kalimari Desert and Royal Raceway are the priority cases.
- macOS on Apple Silicon ([docs/MACOS.md](docs/MACOS.md)): built, packaged as an app, assembled into releases and updated like the other targets. Not yet checked: the in-game update on a Mac, which needs two releases that carry macOS; check it on the first update after the first release with macOS. Until that release, the Windows exe runs under CrossOver/Wine with GL 3.x (ctr-native #20, #33).
- Follow-ups from the 0.3.0-beta2 client merge:
  - OPTIONS > Mods has no entry for upstream's per-track actions on its Custom Tracks screen (`game/230/MM_CustomTracks.c` in dowlle's tree, not imported): Export YAML, Relic times, Finish setup, Seed identity, Required files, Installed copies and the track's source page. Add them to our Mods pages, reusing the merged platform code behind them. Bring back the library marquee checks `tools/test-text-box-production.py` dropped with that screen (`CT_Step`, `CT_LibraryMarqueeOwner`).
  - A seeded custom track with no music of its own falls back to a random level's music; offline it falls back to Polar Pass when the track has snow or ice (`CustomOffline_MusicFallbackLevel`). Give `CustomTrack_MusicFallbackLevel` the same snowy rule.
  - `tools/test-podium-duplicate-production.py` (upstream) lifts `CS_Thread_Init` with upstream's names and is left out of `tools/ci/harnesses.txt`. Port its fixture to our cutscene names (`csPodiumNames`, `CS_PODIUM_CAMERA_FRAME`, `CS_SCRIPT`) and list it again.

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
