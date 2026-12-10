# PGXP (precision geometry)

Use **OPTIONS → Video → PGXP** to reduce PS1 texture distortion and geometry wobble. Textures mode corrects texture perspective. Full also smooths geometry. The implementation is adapted from High Octane.

## Precise camera

The integer camera still drives gameplay and visibility decisions. Compare against it when fixing visible stepping in Full. The [rounding detector](DEV-TOOLS.md#rounding-detector) finds paths still drawn from the integer camera.

## Level depth test

Compare the same frame with and without `CTR_DEV_NO_LEVEL_DEPTH=1`. Retail ordering-table overlays such as turbo pads must remain visible, while solid geometry behind the track should be occluded. Converted levels use depth testing for layered scenery. Translucent surfaces test against solid depth without writing depth so a river can still show its bed.

## Debugging

Use [paired captures](DEV-TOOLS.md) and `CTR_DEV_DUMP_FRAME` to locate the first changing draw stage. Check PGXP Off against the legacy result, and compare hole counts at the same aspect ratio and camera pose.
