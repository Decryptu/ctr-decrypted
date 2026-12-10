# AP box face texture

`convert.py` bakes the AP box art into `ap/ap_box_texture_data.h`, the static
128x64 RGBA atlas the AP build compiles in and uploads as its sideload texture.
The engine never decodes a PNG: decoding happens here, at authoring time, with
the Python standard library only.

## Regenerating

```
cd tools/apbox-texture
python convert.py ../../ap/ap_box_texture_data.h
```

## Validating

```
python validate.py ../../ap/ap_box_texture_data.h
```

`validate.py` checks the generated data against what `ap/ap_box_texture.c` and
the renderer require: the declared atlas size, an array of exactly the right
length, every rect inside the atlas and non-overlapping, no rect left blank, and
the pixels of each rect matching the source PNG they came from. It cannot tell
you the box looks right in a race. It tells you the data is well-formed and
faithful to the art, which is the failure mode that otherwise shows up only as a
box drawn in the wrong colours or not drawn at all.

Confirm the artist's intent before changing which edge pixels are sampled. The source art includes a narrow band that the current UVs barely expose.

## Attribution

Both credits are permanent and belong in `THIRD_PARTY_NOTICES.md`, the in-game
credits and the release notes:

- Box art: JurnthReinal.
- The Archipelago icon it derives from: (c) 2022 Krista Corkos and Christopher
  Wilson, CC BY-NC 4.0 -- attribution required, non-commercial only. The license
  text as supplied with the art is `LICENSE-archipelago-icon.txt` in this
  directory.

Credit the artist as "JurnthReinal" and by no other name.
