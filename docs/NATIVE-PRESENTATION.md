# Native UI, split screen and movie playback

Check widgets at 4:3 and 16:9 with identical inputs. Keep each widget's frame and fill under the same aspect transform, including the speedometer needle and the progress bars.

## Split screen

Viewports share scissor edges at odd window sizes. Verify the join between players' views and the HUD in 2P, 3P and 4P. Geometry visibility and retry storage are described in [Level visibility](LEVEL-VISIBILITY.md#retry-lists).

## Scrapbook

Movie playback keeps its authored 4:3 picture. Check filters, audio, skip and natural EOF at both frame rates. `CTR_DEV_SCRAPBOOK=1` enters directly with the [hidden runner](DEV-TOOLS.md). The STR and XA harnesses cover record layouts, malformed frames, underrun and restart.
