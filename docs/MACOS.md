# macOS

Use the Apple Silicon release. If macOS blocks first launch, follow the [installation guide](../SETUP.md#step-1-get-the-game-executable).

## The app installs the game folder

The app carries the release in `Contents/Resources/game/` and runs it from `~/Library/Application Support/CTR Decrypted/`. A different app build installs its bundled version. Relaunching the same app preserves versions installed by the in-game updater. Settings and saves live in the game folder.

Replace executable files atomically. In-place writes can leave macOS with a cached signature for the old bytes. The install smoke test is `tools/ci/smoke-macos-app.sh`.

## Fixed load address

Replays and savestates contain live pointers, so the launcher asks macOS to disable ASLR for the game. Compare against a Linux build with `-DCTR_FIXED_BASE=OFF` when debugging accidental dependence on host addresses. See [checking the 64-bit engine](64BIT.md#checking).
