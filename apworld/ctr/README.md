# Crash Team Racing world

An [Archipelago](https://archipelago.gg) world for **Crash Team Racing (PSX, 1999)**, played through the CTR Decrypted client: a native PC build of the CTR decompilation that is itself the Archipelago client. No emulator, no ROM patching.

The world does all the randomization (warp pad requirements and destination shuffle, two-stage requirements, boss, door and gem cup gating, goals) and hands the client its per-seed settings through slot data.

The randomization design builds on Icebound777's CTR randomizer (MIT). The world itself comes from dowlle's CTR Archipelago apworld, which this repository follows and adapts.

## Playing

Each [release](https://github.com/Decryptu/ctr-decrypted/releases) ships the client and `ctr.apworld` together. Keep both on the same release: the source here may be newer than the latest release.

- [Setup checklist](https://decryptu.github.io/ctr-decrypted/start.html)
- [Full setup guide](https://decryptu.github.io/ctr-decrypted/guide.html)
- [YAML builder](https://decryptu.github.io/ctr-decrypted/builder.html)

The YAML builder makes one player's settings file. Give it to whoever generates the room; they install the matching `ctr.apworld`, and each player connects with the slot name from their YAML.

Report bugs, client or generation, on the [issue tracker](https://github.com/Decryptu/ctr-decrypted/issues).

## License

MIT, like [Archipelago](https://github.com/ArchipelagoMW/Archipelago); see [LICENSE](LICENSE), which also carries Icebound777's notice for the requirement logic ported from [his randomizer](https://github.com/icebound777/CTR-Randomizer-Standalone). The client is a separate codebase under GPL-3.0, inherited from the decompilation.
