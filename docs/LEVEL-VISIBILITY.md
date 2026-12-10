# Level visibility

The Video menu's **Increase Draw Distance** extends the view. Wide or far cameras can see past the view for which retail tracks' precomputed visibility lists were authored.

## The stages

Native terrain ignores camera-local visibility lists but preserves BSP leaves absent from every list. Converted tracks put their collision-only geometry in those leaves. Instances keep their own lists because warp-pad and cutscene logic use them. Custom LEVs can also have textureless trigger faces mixed with terrain, so all draw paths must skip missing textures.

For one-texture-LOD tracks, extending the far clip alone avoids extra subdivisions of the same texture. Keep the existing 2P emitter until a capture reproduces a defect in that emitter.

## Retry lists

Each viewport owns its retry and clip storage. Bounds and frame resets are exercised by `tools/test-native-rendered-lists.py` and `tools/test-native-clip-scratch.c`. High- and low-resolution emitters share scratch, so initialize the texture state before reusing it for another block.

## The sky

Clip adjacent sky faces through the same projection path so their edges agree. Near-plane cuts, a far camera and widescreen can otherwise leave clear-colour seams.

## Checking it

For a visibility regression compare the same view with and without `CTR_DEV_RETAIL_CULL=1`. Recreate a player's view from the `F7` capture's `where.txt`. For split screen, include 2P, 3P and 4P and compare holes and arena peaks. See the [hidden runner](DEV-TOOLS.md).
