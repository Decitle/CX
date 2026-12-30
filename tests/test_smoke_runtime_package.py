from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import stat
import sys
import tarfile
import tempfile
import unittest
from unittest import mock
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import smoke_runtime_package as smoke


def write_package(root: Path, target: str = "linux-x86_64") -> None:
    runtime = root / "CX-Engine"
    (runtime / "scripts").mkdir(parents=True)
    (runtime / "config.json").write_text(
        '{\n  "window_title": "My Game",\n  "console_enabled": true\n}\n',
        encoding="utf-8",
    )
    (runtime / "scripts" / "main.cx").write_text(
        'canvas "NumberHunt":\n    create text "Number Hunt" at (20, 20) font size 24\n',
        encoding="utf-8",
    )
    (runtime / ("cx-engine.exe" if target.startswith("windows-") else "cx-engine")).write_bytes(b"engine fixture")
    (runtime / ("cx-cli.exe" if target.startswith("windows-") else "cx-cli")).write_bytes(b"cli fixture")
    if not target.startswith("windows-"):
        (runtime / "cx-engine").chmod(0o755)
        (runtime / "cx-cli").chmod(0o755)
    (root / "README.md").write_text("Start Number Hunt.", encoding="utf-8")
    (root / "LICENSES.txt").write_text("License fixture.", encoding="utf-8")

    files = []
    for path in sorted(p for p in root.rglob("*") if p.is_file()):
        files.append({
            "path": path.relative_to(root).as_posix(),
            "size_bytes": path.stat().st_size,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        })
    (runtime / "runtime-manifest.json").write_text(json.dumps({
        "product": "CX Engine",
        "version": "0.11.0-test",
        "target": target,
        "package_type": "minimal-starter-runtime",
        "files": files,
    }), encoding="utf-8")


class RuntimePackageSmokeTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(prefix="cx-package-smoke-test-")
        self.root = Path(self.temporary.name)

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_zip_extracts_and_manifest_verifies(self) -> None:
        package = self.root / "source"
        package.mkdir()
        write_package(package)
        archive = self.root / "runtime.zip"
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as packed:
            for path in package.rglob("*"):
                if path.is_file():
                    packed.write(path, path.relative_to(package).as_posix())
        extracted = self.root / "extract"
        smoke.extract_archive(archive, extracted)
        runtime, engine, cli = smoke.verify_package(extracted, "linux-x86_64")
        self.assertTrue(runtime.is_dir())
        self.assertTrue(engine.is_file())
        self.assertTrue(cli.is_file())
        if os.name != "nt":
            self.assertTrue(cli.stat().st_mode & 0o111,
                            "ZIP extraction must preserve the packaged CLI executable bits")

    def test_tar_gz_extracts_and_manifest_verifies(self) -> None:
        package = self.root / "source"
        package.mkdir()
        write_package(package)
        archive = self.root / "runtime.tar.gz"
        with tarfile.open(archive, "w:gz") as packed:
            for path in package.rglob("*"):
                if path.is_file():
                    packed.add(path, arcname=path.relative_to(package).as_posix(), recursive=False)
        extracted = self.root / "extract"
        smoke.extract_archive(archive, extracted)
        _runtime, _engine, cli = smoke.verify_package(extracted, "linux-x86_64")
        if os.name != "nt":
            self.assertTrue(cli.stat().st_mode & 0o111,
                            "TAR extraction must preserve the packaged CLI executable bits")

    def test_zip_path_traversal_is_rejected(self) -> None:
        archive = self.root / "bad.zip"
        with zipfile.ZipFile(archive, "w") as packed:
            packed.writestr("../escaped.txt", "not allowed")
        with self.assertRaisesRegex(RuntimeError, "Unsafe archive member path"):
            smoke.extract_archive(archive, self.root / "extract")
        self.assertFalse((self.root / "escaped.txt").exists())

    def test_zip_symlink_is_rejected(self) -> None:
        archive = self.root / "link.zip"
        info = zipfile.ZipInfo("CX-Engine/link")
        info.create_system = 3
        info.external_attr = (stat.S_IFLNK | 0o777) << 16
        with zipfile.ZipFile(archive, "w") as packed:
            packed.writestr(info, "target")
        with self.assertRaisesRegex(RuntimeError, "Unsupported ZIP member type"):
            smoke.extract_archive(archive, self.root / "extract")

    def test_manifest_detects_modified_file(self) -> None:
        package = self.root / "source"
        package.mkdir()
        write_package(package)
        (package / "CX-Engine" / "scripts" / "main.cx").write_text("changed", encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "hash/size mismatch"):
            smoke.verify_package(package, "linux-x86_64")

    def test_manifest_detects_wrong_target(self) -> None:
        package = self.root / "source"
        package.mkdir()
        write_package(package)
        with self.assertRaisesRegex(RuntimeError, "target mismatch"):
            smoke.verify_package(package, "windows-x86_64")

    def test_windows_shutdown_terminates_the_process_tree(self) -> None:
        process = mock.Mock()
        process.pid = 4321
        process.poll.side_effect = [None, 0]
        process.wait.return_value = 0
        with (
            mock.patch.object(smoke.os, "name", "nt"),
            mock.patch.object(smoke.subprocess, "run") as taskkill,
        ):
            smoke.stop_process_tree(process)
        taskkill.assert_called_once_with(
            ["taskkill", "/PID", "4321", "/T", "/F"],
            stdout=smoke.subprocess.DEVNULL,
            stderr=smoke.subprocess.DEVNULL,
            check=False,
            timeout=3.0,
        )
        process.terminate.assert_not_called()
        process.wait.assert_called_once_with(timeout=3.0)

    def test_windows_cleanup_retries_a_sharing_violation(self) -> None:
        locked = PermissionError("file is being used by another process")
        locked.winerror = 32
        with (
            mock.patch.object(smoke.os, "name", "nt"),
            mock.patch.object(smoke.shutil, "rmtree", side_effect=[locked, None]) as remove,
            mock.patch.object(smoke.time, "sleep") as sleep,
        ):
            smoke.cleanup_temporary_directory(self.root)
        self.assertEqual(remove.call_count, 2)
        sleep.assert_called_once_with(0.25)

    def test_cli_check_invokes_packaged_executable_and_project(self) -> None:
        package = self.root / "source"
        package.mkdir()
        write_package(package)
        runtime, _engine, cli = smoke.verify_package(package, "linux-x86_64")
        completed = mock.Mock(returncode=0, stdout="Script check passed.\n", stderr="")
        with mock.patch.object(smoke.subprocess, "run", return_value=completed) as run:
            smoke.check_cli(cli, runtime)
        self.assertEqual(run.call_args.args[0], [str(cli), "--check", str(runtime)])
        self.assertEqual(run.call_args.kwargs["cwd"], runtime)


if __name__ == "__main__":
    unittest.main()
