# Releasing CTR Decrypted

## Versioning

Set the release version in `CTR_AP_VERSION` in `ap/ap_version.h`. The shipped world has its own version line. Update `CTR_AP_COMPAT_VERSION` when shipping a new world version, alongside the client changes that support it.

## Prepare and playtest

Test the integrated commit on `dev` before moving it to `main`.

1. Run [Build clients](.github/workflows/build.yml) on the candidate and [CTR world](.github/workflows/apworld.yml) at tier `full`. A successful full world run can be reused for a client-only change if `apworld/` is unchanged.
2. Run [Prepare release assets](.github/workflows/release-prepare.yml) with the version, exact native source commit and run IDs. Use its prepared archive, checksums, debug files and player YAML.
3. Play a real generated seed with the exact packaged executable and world. Exercise the changed surfaces. Run the [verifier profiles](tools/verify-profiles/README.md) and review any difference between the reported verdict and the expected one.
4. Tag the tested release commit on `main` when the manual checks pass. Use the same target commit for the release and its artifacts.

Retain the matching debug files for crash reports. A rebuilt executable's symbols may not match the shipped bytes. If publishing a box-authoring build, check that its title identifies it and that it refuses room connections.

## Signed client manifest

The stable release includes every platform. The manifest covers the final client archives. Changes to release paths, archive names or the public key affect visibility and installation for existing clients. Review them as compatibility changes. Code that adds files to the runtime or Cortex Vortex bundle also needs distribution permission for those files.

Sign the prepared `manifest.json` on the maintainer's machine using the offline release key:

```sh
minisign -S -s /path/to/ctr-release-minisign.key -m manifest.json
minisign -Vm manifest.json -p ctr-release-minisign.pub
```

Upload the manifest and signature with the prepared assets. Download the draft into a clean directory and verify the signed release before making it stable:

```sh
python tools/verify-release.py <download-directory> --version vX.Y.Z
```

Keep a Windows-only or incomplete release marked as a prerelease. A Windows-only prerelease uses the Windows subset and does not carry a manifest.

## Release notes

Use the [notes template](tools/extract-assets/RELEASE-NOTES-DRAFT.md). Put verification limits next to the affected feature, give known issues and workarounds, and review for private names and local paths. Make each planned or shipped claim consistent with the roadmap and open commitments.

## Key rotation and loss

Keep the private key and its encrypted backup outside the repository and CI. The corresponding public key belongs in the repository. Treat a replacement key as a client compatibility change. Preserve the old keys needed to verify previous releases and leave old signatures intact. If compromise is suspected, remove affected releases from updater visibility, audit access and publish a new reviewed build after rotating the key.

## After publishing

Update the Archipelago indexes `dowlle/Archipelago-index` and `ionium-ap/Archipelago-index` with the world version and the SHA-256 of the downloaded `ctr.apworld`. For ionium, branch from its `main`. Update [open work](ROADMAP.md) and the affected issues, then announce the release in the Archipelago CTR channel.
