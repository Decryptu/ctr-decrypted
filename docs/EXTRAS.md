# Extras

Use **OPTIONS → Extras** for character stats, region options, the opponent roster, boost and drift displays, and gameplay modifiers. The menu shows which changes apply on the next race or level load.

## Penta stats

Choose NTSC-U or PAL handling for Penta. A loaded Archipelago Adventure seed owns its own stat rules. With either setting Penta uses Aku Aku and the PAL engine sound.

## Voices

Place your raw MODE2/2352 PAL or Japanese disc BIN alongside the NTSC-U BIN in `assets/`. Choose **Voices** and leave the page to import the pack. Music stays the same. With a PAL disc present, the game also imports UK English for Penta's finished lines.

`tools/decrypted/voice_map.py` can regenerate the clip map from the three regional discs. Regional releases omit or reorder some clips, so compare a known line against the original disc when changing the map.

## Time Trial

The Nitro-Fueled driving adjustments turn off automatically in Time Trial to preserve comparable records and ghosts. Cosmetic options remain available.
