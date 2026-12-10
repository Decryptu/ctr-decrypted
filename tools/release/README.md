# CTR release preparation

Use [Prepare release assets](../../.github/workflows/release-prepare.yml) for the normal release. It assembles the matched client and world artifacts into an unsigned bundle. For a local rehearsal, use `python tools/release/assemble-release.py --help` on macOS with GNU binutils on `PATH`. Preserve the directory structure from the build artifact download.

`python tools/verify-release.py <directory> --version vX.Y.Z --pre-sign` validates the complete unsigned assembly. For signing and published verification, follow the [release process](../../RELEASING.md#signed-client-manifest).
