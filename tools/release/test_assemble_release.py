#!/usr/bin/env python3
"""Focused release assembler tests, including tamper and mismatch gates."""

from __future__ import annotations

import hashlib
import importlib.util
import json
import io
import os
import shutil
import subprocess
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch


SCRIPT = Path(__file__).with_name("assemble-release.py")
SPEC = importlib.util.spec_from_file_location("assemble_release", SCRIPT)
assert SPEC and SPEC.loader
ASSEMBLER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ASSEMBLER)

import release_policy  # noqa: E402


def symlink_or_skip(test, target, link):
    """Make a symlink, or skip: Windows refuses one without Developer Mode."""
    try:
        os.symlink(target, link)
    except OSError as error:
        if getattr(error, "winerror", None) == 1314:
            test.skipTest("Windows creates symlinks only with Developer Mode on")
        raise


class AssemblerFixtureTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.source = self.root / "native"
        self.source.mkdir()
        (self.source / ".git").mkdir()
        (self.source / "ap").mkdir()
        (self.source / "ap" / "ap_version.h").write_text(
            '#define CTR_AP_COMPAT_VERSION "v0.2.0"\n#define CTR_AP_VERSION "v0.2.0-rc-prep1"\n'
        )
        self.commit = "a" * 40
        subprocess.run(["git", "-C", str(self.source), "init", "-q"], check=True)
        subprocess.run(["git", "-C", str(self.source), "config", "user.email", "test@example.invalid"], check=True)
        subprocess.run(["git", "-C", str(self.source), "config", "user.name", "Release Test"], check=True)
        subprocess.run(["git", "-C", str(self.source), "add", "."], check=True)
        subprocess.run(["git", "-C", str(self.source), "commit", "-qm", "fixture"], check=True)
        self.commit = subprocess.check_output(["git", "-C", str(self.source), "rev-parse", "HEAD"], text=True).strip()

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def write_sidecar(self, path: Path) -> None:
        path.with_name(path.name + ".sha256").write_text(
            f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n"
        )

    def prepare_assemble_inputs(self, version: str = "0.2.0-rc-prep1") -> tuple[Path, Path]:
        """Make the source, apworld and template pass everything before the output preflight."""
        for relative in ASSEMBLER.NATIVE_COMPANIONS:
            companion = self.source / relative
            if companion.exists():
                continue
            companion.parent.mkdir(parents=True, exist_ok=True)
            companion.write_text(f"tracked companion {relative}\n", encoding="utf-8")
        subprocess.run(["git", "-C", str(self.source), "add", "."], check=True)
        subprocess.run(["git", "-C", str(self.source), "commit", "-qm", "companions"], check=True)

        apworld = self.root / "ctr.apworld"
        with zipfile.ZipFile(apworld, "w") as bundle:
            bundle.writestr(
                "ctr/archipelago.json",
                json.dumps({"game": "Crash Team Racing", "world_version": "0.2.0"}),
            )
            bundle.writestr(
                "ctr/version.py",
                'COMPAT_VERSION = "0.2.0"\n' f'BUILD_VERSION = "{version}"\n',
            )
        template = self.root / "Crash.Team.Racing.yaml"
        template.write_text(
            "game: Crash Team Racing\nCrash Team Racing:\n"
            "  description: Crash Team Racing: 0.2.0\n",
            encoding="utf-8",
        )
        return apworld, template

    def assemble_args(self, output: Path, apworld: Path, template: Path):
        return type("Args", (), {
            "version": "0.2.0-rc-prep1",
            "native_source": self.source,
            "artifacts": self.root,
            "apworld": apworld,
            "template": template,
            "output_dir": output,
        })()

    def test_release_version_is_independent_of_the_apworld_version(self) -> None:
        apworld, template = self.prepare_assemble_inputs()
        ASSEMBLER.validate_apworld(apworld, "1.0.0", "0.2.0")
        ASSEMBLER.validate_template(template, "1.0.0", "0.2.0")
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.validate_apworld(apworld, "1.0.0", "0.2.4")

    ASSET_MEMBERS = (
        "assets/tracks/cortex-vortex/CVortex Arcade All.lev",
        "assets/tracks/cortex-vortex/CVortex Arcade All.vrm",
        "assets/tracks/cortex-vortex/CVortex Relic.lev",
        "assets/tracks/cortex-vortex/CVortex Relic.vrm",
    )

    def write_build_archive(
        self,
        platform: str,
        source_commit: str | None = None,
        assets: bool = False,
        extra: dict[str, bytes] | None = None,
    ) -> tuple[Path, Path]:
        artifact = self.root / platform
        artifact.mkdir()
        binary_name = "ctr_native_ap.exe" if platform == "windows-x86" else "ctr_native_ap"
        debug_name = ASSEMBLER.debug_file_name(binary_name, platform)
        binary = (
            b"CTR Decrypted v0.2.0-rc-prep1\0"
            b"[AP BOOT] ===== client run start ===== (v0.2.0-rc-prep1)\0"
            b'  "client": "v0.2.0-rc-prep1",'
        )
        debug = b"debug"
        metadata = {
            "source_commit": source_commit or self.commit,
            "platform": platform,
            "variant": "ap",
            "executable_sha256": hashlib.sha256(binary).hexdigest(),
            "debug_sha256": hashlib.sha256(debug).hexdigest(),
        }
        archive = artifact / f"ctr-decrypted-{platform}-{self.commit[:12]}.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            root = f"ctr-decrypted-{platform}-{self.commit[:12]}"
            bundle.writestr(f"{root}/{binary_name}", binary)
            bundle.writestr(f"{root}/BUILD.json", json.dumps(metadata))
            if assets:
                bundle.writestr(f"{root}/BUILD-NOTICE.txt", b"internal build, not a release\n")
                for member in self.ASSET_MEMBERS:
                    bundle.writestr(f"{root}/{member}", member.encode())
            for member, payload in (extra or {}).items():
                bundle.writestr(f"{root}/{member}", payload)
        self.write_sidecar(archive)
        debug_path = artifact / debug_name
        debug_path.write_bytes(debug)
        self.write_sidecar(debug_path)
        return artifact, debug_path


    def write_build_tarball(self, platform: str = "linux-x86_64") -> Path:
        """Mirror write_build_archive as a tar.gz, the real Linux CI shape."""
        artifact, _ = self.write_build_archive(platform, assets=True)
        source_zip = next(artifact.glob(f"ctr-decrypted-{platform}-*.zip"))
        tarball = artifact / f"ctr-decrypted-{platform}-{self.commit[:12]}.tar.gz"
        root = f"ctr-decrypted-{platform}-{self.commit[:12]}"
        with zipfile.ZipFile(source_zip) as bundle, tarfile.open(tarball, "w:gz") as out:
            directory = tarfile.TarInfo(root)
            directory.type = tarfile.DIRTYPE
            directory.mode = 0o755
            out.addfile(directory)
            for name in bundle.namelist():
                data = bundle.read(name)
                info = tarfile.TarInfo(name)
                info.size = len(data)
                info.mode = 0o644
                out.addfile(info, io.BytesIO(data))
        source_zip.unlink()
        (artifact / (source_zip.name + ".sha256")).unlink()
        self.write_sidecar(tarball)
        return tarball

    def test_nested_assets_are_carried_and_build_notice_is_dropped(self) -> None:
        artifact, _ = self.write_build_archive("windows-x86", assets=True)
        archive = next(artifact.glob("ctr-decrypted-windows-x86-*.zip"))
        unpacked = self.root / "unpacked-windows"
        binary, _, assets, _ = ASSEMBLER.unpack_artifact(archive, "windows-x86", unpacked)
        self.assertEqual([name for _, name in assets], list(self.ASSET_MEMBERS))
        for path, name in assets:
            self.assertTrue(path.is_file())
            self.assertEqual(path.read_bytes(), name.encode())
        self.assertFalse((unpacked / "BUILD-NOTICE.txt").exists())
        self.assertTrue(binary.is_file())

    def test_nested_assets_in_tarball_are_carried(self) -> None:
        tarball = self.write_build_tarball()
        unpacked = self.root / "unpacked-linux"
        binary, _, assets, _ = ASSEMBLER.unpack_artifact(tarball, "linux-x86_64", unpacked)
        self.assertEqual([name for _, name in assets], list(self.ASSET_MEMBERS))
        self.assertFalse((unpacked / "BUILD-NOTICE.txt").exists())
        # Windows files have no executable bit; the release is assembled on Linux.
        if os.name != "nt":
            self.assertEqual(binary.stat().st_mode & 0o777, 0o755)
        self.assertTrue(binary.is_file())

    def test_vendor_license_members_are_accepted(self) -> None:
        artifact, _ = self.write_build_archive(
            "windows-x86", extra={"LICENSE-xdelta3.txt": b"apache", "LICENSE-utf8proc.md": b"mit"}
        )
        archive = next(artifact.glob("ctr-decrypted-windows-x86-*.zip"))
        binary, _, _, _ = ASSEMBLER.unpack_artifact(archive, "windows-x86", self.root / "unpacked-licenses")
        self.assertTrue(binary.is_file())

    def test_unexpected_nested_directory_is_rejected(self) -> None:
        artifact, _ = self.write_build_archive("windows-x86", extra={"secrets/key.txt": b"nope"})
        archive = next(artifact.glob("ctr-decrypted-windows-x86-*.zip"))
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.unpack_artifact(archive, "windows-x86", self.root / "out-nested")

    def test_vendored_library_licenses_are_accepted(self) -> None:
        extra = {name: name.encode() for name in ASSEMBLER.VENDOR_LICENSES}
        artifact, _ = self.write_build_archive("windows-x86", extra=extra)
        archive = next(artifact.glob("ctr-decrypted-windows-x86-*.zip"))
        unpacked = self.root / "unpacked-licenses"
        ASSEMBLER.unpack_artifact(archive, "windows-x86", unpacked)
        for name in ASSEMBLER.VENDOR_LICENSES:
            self.assertEqual((unpacked / name).read_bytes(), name.encode())

    def test_unexpected_root_member_is_still_rejected(self) -> None:
        artifact, _ = self.write_build_archive("windows-x86", extra={"surprise.txt": b"nope"})
        archive = next(artifact.glob("ctr-decrypted-windows-x86-*.zip"))
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.unpack_artifact(archive, "windows-x86", self.root / "out-root")

    def test_build_archives_reject_player_settings(self) -> None:
        for target_name in ("windows-x86", "linux-x86_64"):
            for name in ("config.ini", "controls.ini", "ap-config.txt"):
                with self.subTest(target=target_name, name=name):
                    artifact, _ = self.write_build_archive(target_name, extra={name: b"player"})
                    target = self.root / f"{target_name}-{name}"
                    artifact.rename(target)
                    archive = next(target.glob(f"ctr-decrypted-{target_name}-*.zip"))
                    with self.assertRaises(ASSEMBLER.AssemblyError):
                        ASSEMBLER.unpack_artifact(archive, target_name, target / "unpacked")

    def test_bundles_carry_assets_with_relative_paths_and_modes(self) -> None:
        artifact, _ = self.write_build_archive("linux-x86_64", assets=True)
        archive = next(artifact.glob("ctr-decrypted-linux-x86_64-*.zip"))
        unpacked = self.root / "bundle-src"
        binary, _, assets, _ = ASSEMBLER.unpack_artifact(archive, "linux-x86_64", unpacked)
        helper = self.root / "support-bundle.sh"
        helper.write_text("#!/bin/sh\n")
        helper.chmod(0o755)
        entries = [(binary, "ctr_native_ap"), (helper, "support-bundle.sh"), *assets]
        root_name = "ctr-decrypted-v0.2.1-alpha1"

        tarball = self.root / "bundle.tar.gz"
        ASSEMBLER.create_archive(tarball, root_name, entries, "linux")
        with tarfile.open(tarball) as bundle:
            modes = {info.name: (info.mode, info.isdir()) for info in bundle.getmembers()}
        for member in self.ASSET_MEMBERS:
            self.assertIn(f"{root_name}/{member}", modes)
            self.assertEqual(modes[f"{root_name}/{member}"][0], 0o644)
        self.assertEqual(modes[f"{root_name}/ctr_native_ap"][0], 0o755)
        self.assertEqual(modes[f"{root_name}/support-bundle.sh"][0], 0o755)
        for directory in ("assets", "assets/tracks", "assets/tracks/cortex-vortex"):
            self.assertEqual(modes[f"{root_name}/{directory}"], (0o755, True))

        zip_path = self.root / "bundle.zip"
        ASSEMBLER.create_archive(zip_path, root_name, entries, "windows")
        with zipfile.ZipFile(zip_path) as bundle:
            names = bundle.namelist()
            for member in self.ASSET_MEMBERS:
                self.assertIn(f"{root_name}/{member}", names)
                self.assertEqual(bundle.read(f"{root_name}/{member}"), member.encode())

    def write_macos_build_archive(self, extra: dict[str, bytes] | None = None) -> Path:
        """A macOS CI archive: the release folder inside the app bundle."""
        artifact, _ = self.write_build_archive("macos-arm64", assets=True)
        source_zip = next(artifact.glob("ctr-decrypted-macos-arm64-*.zip"))
        root = f"ctr-decrypted-macos-arm64-{self.commit[:12]}"
        tarball = artifact / f"{root}.tar.gz"
        app = f"{root}/CTR Decrypted.app"
        skeleton = {"Contents/Info.plist": b"plist", "Contents/MacOS/CTR Decrypted": b"launcher",
                    "Contents/Resources/AppIcon.icns": b"icon", "Contents/_CodeSignature/CodeResources": b"seal",
                    **(extra or {})}
        with zipfile.ZipFile(source_zip) as bundle, tarfile.open(tarball, "w:gz") as out:
            members = [(f"{app}/Contents/Resources/game/{name.split('/', 1)[1]}", bundle.read(name))
                       for name in bundle.namelist()]
            members += [(f"{app}/{name}", data) for name, data in skeleton.items()]
            for name, data in members:
                info = tarfile.TarInfo(name)
                info.size = len(data)
                info.mode = 0o644
                out.addfile(info, io.BytesIO(data))
        source_zip.unlink()
        (artifact / (source_zip.name + ".sha256")).unlink()
        self.write_sidecar(tarball)
        return tarball

    def test_macos_archive_keeps_the_app_and_puts_the_release_folder_inside(self) -> None:
        tarball = self.write_macos_build_archive()
        unpacked = self.root / "macos"
        binary, _, assets, bundle = ASSEMBLER.unpack_artifact(tarball, "macos-arm64", unpacked)
        self.assertEqual(binary, unpacked / "ctr_native_ap")
        self.assertEqual([name for _, name in assets], list(self.ASSET_MEMBERS))
        # The old seal is not carried over: the release bundle is sealed again.
        self.assertEqual(sorted(p.relative_to(bundle).as_posix() for p in bundle.rglob("*") if p.is_file()),
                         ["Contents/Info.plist", "Contents/MacOS/CTR Decrypted", "Contents/Resources/AppIcon.icns"])
        sealed = []
        release = self.root / "release.tar.gz"
        with patch.object(ASSEMBLER, "seal_macos_app", lambda app: sealed.append(app.name)):
            ASSEMBLER.create_archive(release, "ctr-decrypted-v0.2.1", [(binary, "ctr_native_ap"), *assets], "macos",
                                     bundle)
        self.assertEqual(sealed, ["CTR Decrypted.app"])
        with tarfile.open(release) as out:
            modes = {info.name: info.mode for info in out.getmembers() if info.isfile()}
        app = "ctr-decrypted-v0.2.1/CTR Decrypted.app"
        self.assertEqual(modes[f"{app}/Contents/Resources/game/ctr_native_ap"], 0o755)
        self.assertEqual(modes[f"{app}/Contents/MacOS/CTR Decrypted"], 0o755)
        for member in self.ASSET_MEMBERS:
            self.assertEqual(modes[f"{app}/Contents/Resources/game/{member}"], 0o644)
        self.assertEqual({name.split("/")[1] for name in modes}, {"CTR Decrypted.app"})

    def test_macos_archive_refuses_files_outside_the_release_folder_and_bundle(self) -> None:
        tarball = self.write_macos_build_archive({"Contents/MacOS/extra-tool": b"x"})
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.unpack_artifact(tarball, "macos-arm64", self.root / "macos-extra")

    def test_macos_archive_is_sealed_only_with_codesign(self) -> None:
        with patch.object(ASSEMBLER.shutil, "which", lambda name: None):
            with self.assertRaises(ASSEMBLER.AssemblyError):
                ASSEMBLER.seal_macos_app(self.root / "CTR Decrypted.app")

    def test_macos_archive_places_recomplauncher_json_beside_the_app(self) -> None:
        tarball = self.write_macos_build_archive()
        unpacked = self.root / "macos-rl"
        binary, _, assets, bundle = ASSEMBLER.unpack_artifact(tarball, "macos-arm64", unpacked)
        manifest = self.root / "recomplauncher.json"
        manifest.write_text('{"format": 1}\n', encoding="utf-8")
        release = self.root / "release-rl.tar.gz"
        with patch.object(ASSEMBLER, "seal_macos_app", lambda app: None):
            ASSEMBLER.create_archive(
                release,
                "ctr-decrypted-v0.2.1",
                [(binary, "ctr_native_ap"), (manifest, "recomplauncher.json"), *assets],
                "macos",
                bundle,
            )
        with tarfile.open(release) as out:
            names = {info.name for info in out.getmembers() if info.isfile()}
        self.assertIn("ctr-decrypted-v0.2.1/recomplauncher.json", names)
        self.assertNotIn("ctr-decrypted-v0.2.1/CTR Decrypted.app/Contents/Resources/game/recomplauncher.json", names)

    def write_client_archives(self, output: Path) -> dict[str, Path]:
        archives = {}
        for target in release_policy.TARGETS:
            archive = output / release_policy.client_asset_name("1.2.3", target)
            archive.write_bytes(f"{target}-final".encode())
            archives[target] = archive
        return archives

    def test_manifest_uses_final_archive_bytes_and_stable_format(self) -> None:
        output = self.root / "release"
        output.mkdir()
        archives = self.write_client_archives(output)
        self.assertEqual(
            [path.name for path in archives.values()],
            ["ctr-decrypted-v1.2.3-windows-x86.zip", "ctr-decrypted-v1.2.3-linux-x86_64.tar.gz",
             "ctr-decrypted-v1.2.3-linux-arm64.tar.gz", "ctr-decrypted-v1.2.3-macos-arm64.tar.gz"],
        )

        manifest = ASSEMBLER.write_manifest(output, "1.2.3")

        def line(target: str) -> str:
            path = archives[target]
            return f'    "{path.name}": "{hashlib.sha256(path.read_bytes()).hexdigest()}"'

        self.assertEqual(
            manifest.read_text(encoding="utf-8"),
            "{\n"
            '  "artifacts": {\n'
            f"{line('linux-arm64')},\n"
            f"{line('linux-x86_64')},\n"
            f"{line('macos-arm64')},\n"
            f"{line('windows-x86')}\n"
            "  },\n"
            '  "version": "v1.2.3"\n'
            "}\n",
        )
        self.assertTrue(manifest.read_bytes().endswith(b"\n"))
        self.assertFalse(manifest.read_bytes().endswith(b"\n\n"))

    def test_manifest_tracks_replaced_archive_bytes(self) -> None:
        output = self.root / "release"
        output.mkdir()
        archives = self.write_client_archives(output)
        manifest = ASSEMBLER.write_manifest(output, "1.2.3")
        original = manifest.read_text(encoding="utf-8")

        archives["linux-arm64"].write_bytes(b"arm64-replaced")
        manifest.unlink()
        changed = ASSEMBLER.write_manifest(output, "1.2.3").read_text(encoding="utf-8")

        self.assertNotEqual(original, changed)
        self.assertIn(hashlib.sha256(b"arm64-replaced").hexdigest(), changed)
        self.assertNotIn(hashlib.sha256(b"linux-arm64-final").hexdigest(), changed)

    def test_manifest_refuses_to_overwrite(self) -> None:
        output = self.root / "release"
        output.mkdir()
        self.write_client_archives(output)
        ASSEMBLER.write_manifest(output, "1.2.3")
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.write_manifest(output, "1.2.3")

    def test_manifest_refuses_dangling_symlink_without_following_it(self) -> None:
        # Path.exists() follows a dangling symlink and reports it absent, so the
        # old writer followed the link and created the file outside the release.
        output = self.root / "release"
        output.mkdir()
        self.write_client_archives(output)
        outside = self.root / "outside" / "escaped.json"
        outside.parent.mkdir()
        symlink_or_skip(self, outside, output / "manifest.json")

        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.write_manifest(output, "1.2.3")

        self.assertFalse(os.path.lexists(outside))
        self.assertTrue((output / "manifest.json").is_symlink())

    def test_preflight_refuses_dangling_symlink_without_following_it(self) -> None:
        output = self.root / "release"
        output.mkdir()
        outside = self.root / "outside" / "escaped.json"
        outside.parent.mkdir()
        symlink_or_skip(self, outside, output / "manifest.json")

        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.refuse_existing_entries(
                output,
                [*ASSEMBLER.standard_asset_names("1.2.3"), "manifest.json"],
            )

        self.assertFalse(os.path.lexists(outside))
        self.assertTrue((output / "manifest.json").is_symlink())

    def test_manifest_refuses_existing_directory(self) -> None:
        output = self.root / "release"
        output.mkdir()
        self.write_client_archives(output)
        (output / "manifest.json").mkdir()
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.write_manifest(output, "1.2.3")
        self.assertTrue((output / "manifest.json").is_dir())

    def test_preflight_refuses_existing_regular_file(self) -> None:
        output = self.root / "release"
        output.mkdir()
        (output / "ctr-decrypted-v1.2.3-windows-x86.zip").write_bytes(b"w")
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.refuse_existing_entries(
                output, [*ASSEMBLER.standard_asset_names("1.2.3"), "manifest.json"]
            )

    def test_preflight_refuses_existing_directory(self) -> None:
        output = self.root / "release"
        output.mkdir()
        (output / "manifest.json").mkdir()
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.refuse_existing_entries(
                output, [*ASSEMBLER.standard_asset_names("1.2.3"), "manifest.json"]
            )

    def test_preflight_accepts_a_clean_output_directory(self) -> None:
        output = self.root / "release"
        output.mkdir()
        ASSEMBLER.refuse_existing_entries(
            output, [*ASSEMBLER.standard_asset_names("1.2.3"), "manifest.json"]
        )

    def test_assemble_preflight_refuses_dangling_symlink_before_writing(self) -> None:
        apworld, template = self.prepare_assemble_inputs()
        output = self.root / "release"
        output.mkdir()
        outside = self.root / "outside" / "escaped.json"
        outside.parent.mkdir()
        symlink_or_skip(self, outside, output / "manifest.json")
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.assemble(self.assemble_args(output, apworld, template))
        self.assertFalse(os.path.lexists(outside))

    def test_standard_asset_policy_is_shared(self) -> None:
        self.assertEqual(list(ASSEMBLER.ASSET_NAMES), list(release_policy.STANDARD_ASSET_NAMES))
        self.assertEqual(
            ASSEMBLER.standard_asset_names("1.2.3"),
            release_policy.standard_asset_names("1.2.3"),
        )

    def test_each_target_takes_the_debug_sidecar_beside_its_archive(self) -> None:
        """Both Linux builds name their sidecar ctr_native_ap.debug; each
        release asset must come from its own target's artifact folder."""
        debugs = {}
        for target in release_policy.TARGETS:
            artifact, debug = self.write_build_archive(target, assets=True)
            if target != "windows-x86":
                zipped = next(artifact.glob("*.zip"))
                zipped.unlink()
                (artifact / (zipped.name + ".sha256")).unlink()
                self.write_tarball_from(artifact, target)
            debug.write_bytes(f"{target} debug".encode())
            self.write_sidecar(debug)
            debugs[target] = debug
        found = {}
        for target in release_policy.TARGETS:
            archive = ASSEMBLER.find_one(
                self.root, lambda p, target=target: ASSEMBLER.ARTIFACT_ARCHIVE[target].fullmatch(p.name) is not None,
                target)
            name = ASSEMBLER.debug_file_name(ASSEMBLER.CLIENT_BINARY[release_policy.target_os(target)], target)
            found[target] = ASSEMBLER.find_one(archive.parent, lambda p, name=name: p.name == name, target)
        self.assertEqual(found, debugs)

    def write_tarball_from(self, artifact: Path, target: str) -> None:
        root = f"ctr-decrypted-{target}-{self.commit[:12]}"
        tarball = artifact / f"{root}.tar.gz"
        with tarfile.open(tarball, "w:gz") as out:
            info = tarfile.TarInfo(f"{root}/ctr_native_ap")
            info.size = 1
            out.addfile(info, io.BytesIO(b"x"))
        self.write_sidecar(tarball)

    def test_tampered_artifact_sidecar_is_rejected(self) -> None:
        artifact, _ = self.write_build_archive("windows-x86")
        (artifact / "ctr_native_ap.exe.debug.sha256").write_text("0" * 64 + "  ctr_native_ap.exe.debug\n")
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.check_checksum(artifact / "ctr_native_ap.exe.debug")

    def test_provenance_mismatch_is_rejected(self) -> None:
        artifact, debug = self.write_build_archive("linux-x86_64", source_commit="b" * 40)
        archive = next(artifact.glob("ctr-decrypted-linux-x86_64-*.zip"))
        unpacked = self.root / "unpacked"
        binary, metadata, _, _ = ASSEMBLER.unpack_artifact(archive, "linux-x86_64", unpacked)
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.validate_build(self.source, "linux-x86_64", archive, debug, binary, metadata)

    def test_validate_build_calls_real_package_client_verify(self) -> None:
        """A changed verify signature must fail at the assembler call site."""
        package_script = self.source / "tools" / "ci" / "package-client.py"
        package_script.parent.mkdir(parents=True)
        shutil.copy2(SCRIPT.parent.parent / "ci" / "package-client.py", package_script)
        package_client = ASSEMBLER.load_package_client(self.source)
        self.assertIsNotNone(package_client)
        artifact, debug = self.write_build_archive("windows-x86")
        archive = next(artifact.glob("ctr-decrypted-windows-x86-*.zip"))
        binary, metadata, _, _ = ASSEMBLER.unpack_artifact(archive, "windows-x86", self.root / "unpacked")
        shutil.copy2(debug, binary.with_name(binary.name + ".debug"))
        # The tiny fixture binary is intentionally invalid. Stop inside the
        # real verify() at its first ABI check after validating the call shape.
        with patch.object(ASSEMBLER, "load_package_client", return_value=package_client), \
             patch.object(package_client, "output", return_value=" .debug_info"), \
             patch.object(package_client, "verify", wraps=package_client.verify) as verify:
            with self.assertRaisesRegex(
                ASSEMBLER.AssemblyError,
                "package-client validation failed: Shipped executable still contains debug sections",
            ):
                ASSEMBLER.validate_build(self.source, "windows-x86", archive, debug, binary, metadata)
            verify.assert_called_once_with("windows-x86", binary, "ap")

    def test_rehearsal_label_keeps_real_source_identity_checks(self) -> None:
        apworld, template = self.prepare_assemble_inputs()
        args = self.assemble_args(self.root / "release", apworld, template)
        args.version = "0.0.0-rehearsal"
        args.rehearsal = True
        with self.assertRaisesRegex(ASSEMBLER.AssemblyError, "windows-x86 AP archive"):
            ASSEMBLER.assemble(args)
        args.rehearsal = False
        with self.assertRaisesRegex(ASSEMBLER.AssemblyError, "requested '0.0.0-rehearsal'"):
            ASSEMBLER.assemble(args)

    def test_traversal_member_is_rejected(self) -> None:
        archive = self.root / "bad.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("root/../../outside", b"x")
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.unpack_artifact(archive, "windows-x86", self.root / "out")

    def test_tracked_source_change_is_rejected_before_packaging(self) -> None:
        header = self.source / "ap" / "ap_version.h"
        header.write_text(header.read_text() + "// changed\n")
        args = type("Args", (), {
            "version": "0.2.0-rc-prep1",
            "native_source": self.source,
            "artifacts": self.root,
            "apworld": self.root / "ctr.apworld",
            "template": self.root / "Crash.Team.Racing.yaml",
            "output_dir": self.root / "release",
        })()
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.assemble(args)


class AuthoringDownloadTests(unittest.TestCase):
    """The separate box authoring download: its own archive, never the client's."""

    # Reuse the fixture repository without re-running the fixture's own tests.
    setUp = AssemblerFixtureTests.setUp
    tearDown = AssemblerFixtureTests.tearDown
    write_sidecar = AssemblerFixtureTests.write_sidecar

    def write_authoring_archive(self, variant: str = "authoring", authoring: bool = True) -> Path:
        artifact = self.root / "windows-authoring"
        artifact.mkdir()
        binary = b"authoring binary"
        debug = b"authoring debug"
        metadata = {
            "source_commit": self.commit,
            "platform": "windows-x86",
            "variant": variant,
            "authoring": authoring,
            "executable_sha256": hashlib.sha256(binary).hexdigest(),
            "debug_sha256": hashlib.sha256(debug).hexdigest(),
        }
        root = f"ctr-decrypted-box-authoring-windows-x86-{self.commit[:12]}"
        archive = artifact / f"{root}.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr(f"{root}/ctr_native_ap_authoring.exe", binary)
            bundle.writestr(f"{root}/BUILD.json", json.dumps(metadata))
            bundle.writestr(f"{root}/BUILD-NOTICE.txt", b"internal build\n")
            bundle.writestr(f"{root}/HELP-PLACE-BOXES.md", b"guide\n")
            bundle.writestr(f"{root}/AUTHORING-BUILD.txt", b"notice\n")
            bundle.writestr(f"{root}/LICENSE", b"license\n")
        self.write_sidecar(archive)
        debug_path = artifact / "ctr_native_ap_authoring.exe.debug"
        debug_path.write_bytes(debug)
        self.write_sidecar(debug_path)
        return artifact

    def test_authoring_download_is_repackaged_under_the_release_name(self) -> None:
        artifact = self.write_authoring_archive()
        output = self.root / "release"
        output.mkdir()
        staging = self.root / "staging"
        staging.mkdir()
        archive = ASSEMBLER.assemble_authoring(
            self.source, "0.2.0-rc-prep1", "windows-x86", artifact, output, staging
        )
        self.assertEqual(archive.name, "ctr-decrypted-v0.2.0-rc-prep1-box-authoring-windows-x86.zip")
        self.assertTrue(Path(str(archive) + ".sha256").is_file())
        with zipfile.ZipFile(archive) as bundle:
            names = sorted(bundle.namelist())
        root = "ctr-decrypted-v0.2.0-rc-prep1-box-authoring"
        self.assertEqual(names, [
            f"{root}/AUTHORING-BUILD.txt",
            f"{root}/HELP-PLACE-BOXES.md",
            f"{root}/LICENSE",
            f"{root}/ctr_native_ap_authoring.exe",
        ])

    def test_player_client_archive_is_not_accepted_as_authoring(self) -> None:
        artifact = self.write_authoring_archive(variant="ap", authoring=False)
        output = self.root / "release"
        output.mkdir()
        staging = self.root / "staging"
        staging.mkdir()
        with self.assertRaises(ASSEMBLER.AssemblyError):
            ASSEMBLER.assemble_authoring(
                self.source, "0.2.0-rc-prep1", "windows-x86", artifact, output, staging
            )

    def test_authoring_names_are_outside_the_standard_set_and_manifest(self) -> None:
        names = release_policy.authoring_asset_names("0.2.0")
        self.assertEqual(len(names), 2 * len(release_policy.TARGETS))
        self.assertFalse(set(names) & set(release_policy.standard_asset_names("0.2.0")))
        self.assertFalse(set(names) & set(release_policy.signed_asset_names("0.2.0")))


if __name__ == "__main__":
    unittest.main()
