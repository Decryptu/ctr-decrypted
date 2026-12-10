<p align="center"><img src="platform/icon/icon-256.png" alt="CTR Decrypted icon: Ripper Roo"></p>

# CTR Decrypted

A native PC version of **Crash Team Racing (PS1, 1999)** with the [Archipelago](https://archipelago.gg) multiworld randomizer built in and High Octane-style enhancements.

- No emulator and no ROM patching: the game is compiled from the [CTR-native](https://github.com/CTR-tools/ctr-native) decompilation.
- You supply your own NTSC-U disc image; the game reads its assets from it.

<p align="center"><img src="docs/images/readme-oxide.jpg" alt="N. Oxide racing on Hot Air Skyway at 16:9"></p>

CTR Decrypted is built on [dowlle/ctr-native-ap](https://github.com/dowlle/ctr-native-ap) and stays compatible with its seeds and `ctr.apworld`. It adds enhancements ported from [Crash Team Racing - High Octane](https://github.com/Rinnegatamante/Crash-Team-Racing-High-Octane) and fixes of its own. [ROADMAP.md](ROADMAP.md) has what is planned.

The project site, [decryptu.github.io/ctr-decrypted](https://decryptu.github.io/ctr-decrypted/), has an interactive [setup checklist](https://decryptu.github.io/ctr-decrypted/start.html) for joining, hosting or playing solo, these docs as pages, and the YAML builder.

## Features

<p align="center">
  <img src="docs/images/readme-archipelago.jpg" width="49%" alt="Items from another player in the in-race Archipelago feed on Crash Cove">
  <img src="docs/images/readme-mods.jpg" width="49%" alt="The Mods screen browsing community tracks">
</p>

On top of the Archipelago client:

- **Custom tracks** (**MODS** on the title screen): install community tracks from Project Saphi, the CTR Decrypted catalogue, an xdelta patch or by hand, and race them in Arcade and Time Trial. A seed can put one into a Gem Cup ([docs/CUSTOM_TRACKS.md](docs/CUSTOM_TRACKS.md)).
- **Custom racers** (**MODS → Racers**): community characters in the character select, beside the retail racers and N. Oxide ([docs/CUSTOM_RACERS.md](docs/CUSTOM_RACERS.md)).
- **Play Solo** (title screen): generate and play a one-player seed on your own machine, with no room to host.
- **200cc** (Arcade, VS and Time Trial): every racer, bots included, about 20% faster, picked on the SPEED screen after the difficulty, player count or Time Trial row. Time Trial keeps its 200cc records and ghosts apart from Classic ones ([docs/SPEED-CLASS.md](docs/SPEED-CLASS.md)).
- **Ghost replay tools** (**TIME TRIAL → GHOST REPLAY**): up to 7 ghosts per track, deterministic input replays with pause, single-frame step, speed scaling (`0.25X`–`2.00X`), a live DualShock input viewer, Challenge Ghost, and Time Trial personal-best splits ([docs/GHOST-REPLAY.md](docs/GHOST-REPLAY.md)).
- **1 to 9 laps** (Arcade and VS, single races and cups): the LAPS box offers every count from 1 to 9 instead of 3, 5 and 7, and picking a cup opens it too ([docs/LAP-COUNT.md](docs/LAP-COUNT.md)).
- **Japanese Fake Crash**: with a Japanese disc, one script brings in that release's fixed face and paler kart ([docs/CUSTOM_RACERS.md](docs/CUSTOM_RACERS.md#regional-fake-crash-assets)).

And in OPTIONS:

- **Save backups**: the last 10 copies of your save and Play Solo progress, with a restore in **OPTIONS → Backups** ([SETUP.md](SETUP.md#backups-going-back-to-an-earlier-save)).
- **60 FPS**, on by default, in every mode ([docs/60FPS.md](docs/60FPS.md)).
- **PGXP anti-wobble** and perspective-correct textures ([docs/PGXP.md](docs/PGXP.md)).
- **Screen filters**: Sharp Bilinear, FXAA, Scanlines, CRT, LCD, and colour filters including colour-blind corrections ([docs/SCREEN-FILTERS.md](docs/SCREEN-FILTERS.md)).
- **Extras**: character-select stats, NTSC-U/PAL Penta stats, reserves meter, kept reserve fire, blue fire at Ultimate Speed Fire, slide meter gradient, cyan super pads ([docs/EXTRAS.md](docs/EXTRAS.md)).
- **Cheats**: the retail cheat codes as toggles in **OPTIONS → Cheats** ([docs/CHEATS.md](docs/CHEATS.md)).
- **Playable N. Oxide**, unlocked by beating him in Adventure.
- Widescreen, render scale, increased draw distance ([docs/LEVEL-VISIBILITY.md](docs/LEVEL-VISIBILITY.md)), remappable controls, and native Switch 2 Pro Controller support (with Steam closed).
- **Options > Gameplay** lets you choose Camera Distance (Near/Far) and Race HUD (Map/Speedometer). The one-player camera distance (`L2`) and the map or speedometer (`Triangle`) you pick are kept across races and sessions (`camera_far` and `hud_speedometer` under `[State]` in `config.ini`). Split screen starts near, as the original does.

## Getting started

**1. Download** `ctr-decrypted-vX.Y.Z-windows-x86.zip` from the [latest release](https://github.com/Decryptu/ctr-decrypted/releases/latest) and extract it (Linux and Steam Deck: the `-linux-x86_64.tar.gz`, or `-linux-arm64.tar.gz` on an ARM computer; see [docs/STEAM-DECK.md](docs/STEAM-DECK.md). Mac: the `-macos-arm64.tar.gz`, then open the app once from System Settings > Privacy & Security > Open Anyway; see [SETUP.md](SETUP.md)). After that the game updates itself: the main menu offers each new version, and your settings and saves stay.

**2. Add your disc image.** This project contains no game assets. You need a retail **NTSC-U** copy of Crash Team Racing, dumped as a raw single-track `.bin` (MODE2/2352). A 2048-byte `.iso` won't work: it loses the audio and video sectors. On the first launch the game looks in the game folder, Downloads, Desktop, Documents and Games, and otherwise opens a file picker. You can also put it in an `assets` folder next to the executable:

```
CTR-Decrypted/
  ctr_native_ap.exe
  assets/
    ctr-u.bin
```

**3. Connect to your Archipelago room.** The first launch opens a short setup: enter the server address (for example `archipelago.gg:38281`), your slot name and the password, then pick a few options. Each of the four Adventure saves on memory card 1 keeps its own room: change one in **OPTIONS → Connection** (pick the save, then **Hosted room**), and loading that save connects to it. For a local seed, choose **Play Solo** on the title screen.

In a connected Adventure, pause and choose **Archipelago Chat** to read recent room messages. Use Up and Down to scroll, Cross to type, or Square to start with `!hint` in the message field. Enter or Cross sends the message. Escape or Triangle cancels editing, and Triangle returns to the pause menu. Chat uses the host keyboard or the system on-screen keyboard where available.

## Making a multiworld

- Each player makes a YAML options file with the [YAML builder](https://decryptu.github.io/ctr-decrypted/builder.html), which always matches the latest release's `ctr.apworld`.
- The person generating the room puts the release's `ctr.apworld` into Archipelago's `custom_worlds` folder and generates with every player's YAML.
- Host the result on [archipelago.gg](https://archipelago.gg/uploads) or your own Archipelago server.

[Start here](https://decryptu.github.io/ctr-decrypted/start.html) turns this into a checklist for your case; [SETUP.md](SETUP.md) has the full walkthrough and troubleshooting.

## Building from source

See [BUILDING.md](BUILDING.md) and [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## License

GPL-3.0, inherited from CTR-native. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The `ctr.apworld` is MIT-licensed. This repository contains no game assets.

## Credits

- [CTR-tools/ctr-native](https://github.com/CTR-tools/ctr-native) and [CTR-ModSDK](https://github.com/CTR-tools/CTR-ModSDK): the decompilation and native port everything here is built on.
- [dowlle/ctr-native-ap](https://github.com/dowlle/ctr-native-ap) and [ctr-archipelago-apworld](https://github.com/dowlle/ctr-archipelago-apworld): the Archipelago client and world this project is based on.
- [Rinnegatamante/Crash-Team-Racing-High-Octane](https://github.com/Rinnegatamante/Crash-Team-Racing-High-Octane): the source of the 60 FPS mode and other enhancements ported here.
- [thecodingbob/ctr-native](https://github.com/thecodingbob/ctr-native): the config menu, widescreen, borderless fullscreen and dithering options.
- [CTR Turbocharged](https://github.com/CameronRedmore/Crash-Team-Racing-Turbocharged), DuckStation (Stenzek) and iCatButler: the PGXP precision geometry, via High Octane.
- Icebound777 and Taor: the [CTR randomizer](https://github.com/icebound777/CTR-Randomizer-Standalone) whose design the Archipelago integration builds on.
- [AlienGenie](https://github.com/Tumlee/CTR-AlwaysJumpingMod): the CTR-AlwaysJumpingMod, whose idea and jump-buffer method the Always Jumping trap is based on.
- [PsyCross](https://github.com/OpenDriver2/PsyCross), [SDL3](https://github.com/libsdl-org/SDL), [apclientpp](https://github.com/black-sliver/apclientpp).

Crash Team Racing is a trademark of Sony Interactive Entertainment. This project is not affiliated with Sony or Naughty Dog.
