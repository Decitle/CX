#!/usr/bin/env python3
"""Extract, verify, and smoke-test a packaged CX Engine starter runtime."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile


def safe_member_path(raw_name: str) -> PurePosixPath:
    """Validate an archive member name as a portable relative POSIX path."""
    if not raw_name or "\\" in raw_name or "\x00" in raw_name:
        raise RuntimeError(f"Unsafe archive member path: {raw_name!r}")
    segments = raw_name.split("/")
    if any(part in {"", ".", ".."} for part in segments):
        raise RuntimeError(f"Unsafe archive member path: {raw_name!r}")
    if any(":" in part for part in segments):
        raise RuntimeError(f"Unsafe archive member path: {raw_name!r}")
    path = PurePosixPath(raw_name)
    if path.is_absolute() or not path.parts:
        raise RuntimeError(f"Unsafe archive member path: {raw_name!r}")
    return path


def _write_member(destination: Path, relative: PurePosixPath, source, mode: int | None = None) -> None:
    target = destination.joinpath(*relative.parts)
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.exists():
        raise RuntimeError(f"Duplicate archive member: {relative.as_posix()}")
    with target.open("xb") as output:
        shutil.copyfileobj(source, output)
    # The packaged CLI and engine must remain executable after extraction on
    # POSIX systems. Only regular-file permission bits are copied; special file
    # types and links are rejected before this helper is called.
    if mode is not None:
        os.chmod(target, stat.S_IMODE(mode))


def extract_archive(archive: Path, destination: Path) -> None:
    """Safely extract only regular files/directories from a ZIP or TAR.GZ."""
    if not archive.is_file():
        raise RuntimeError(f"Runtime archive does not exist: {archive}")
    destination.mkdir(parents=True, exist_ok=True)
    if any(destination.iterdir()):
        raise RuntimeError("Extraction destination must be empty.")

    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as packed:
            bad_member = packed.testzip()
            if bad_member:
                raise RuntimeError(f"ZIP integrity failure in {bad_member}")
            for item in packed.infolist():
                raw_name = item.filename.rstrip("/") if item.is_dir() else item.filename
                relative = safe_member_path(raw_name)
                mode = (item.external_attr >> 16) & 0xFFFF
                file_type = stat.S_IFMT(mode)
                is_directory = item.is_dir() or file_type == stat.S_IFDIR
                if stat.S_ISLNK(mode) or (not is_directory and file_type not in (0, stat.S_IFREG)):
                    raise RuntimeError(f"Unsupported ZIP member type: {item.filename}")
                target = destination.joinpath(*relative.parts)
                if is_directory:
                    target.mkdir(parents=True, exist_ok=True)
                else:
                    with packed.open(item, "r") as source:
                        permission_mode = stat.S_IMODE(mode) if mode else None
                        _write_member(destination, relative, source, permission_mode)
        return

    if tarfile.is_tarfile(archive):
        with tarfile.open(archive, "r:gz") as packed:
            for item in packed.getmembers():
                raw_name = item.name.rstrip("/") if item.isdir() else item.name
                relative = safe_member_path(raw_name)
                if item.isdir():
                    destination.joinpath(*relative.parts).mkdir(parents=True, exist_ok=True)
                elif item.isfile():
                    source = packed.extractfile(item)
                    if source is None:
                        raise RuntimeError(f"Could not read TAR member: {item.name}")
                    with source:
                        _write_member(destination, relative, source, item.mode)
                else:
                    raise RuntimeError(f"Unsupported TAR member type: {item.name}")
        return

    raise RuntimeError("Runtime archive must be a ZIP or TAR.GZ file.")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def verify_package(root: Path, expected_target: str) -> tuple[Path, Path, Path]:
    """Validate package layout and its complete file manifest."""
    runtime = root / "CX-Engine"
    manifest_path = runtime / "runtime-manifest.json"
    required_files = (
        root / "README.md",
        root / "LICENSES.txt",
        runtime / "config.json",
        runtime / "scripts" / "main.cx",
        manifest_path,
    )
    for required in required_files:
        if not required.is_file():
            raise RuntimeError(f"Runtime package is missing required file: {required.relative_to(root)}")

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if not isinstance(manifest, dict):
        raise RuntimeError("Runtime manifest must be a JSON object.")
    if manifest.get("product") != "CX Engine" or manifest.get("package_type") != "minimal-starter-runtime":
        raise RuntimeError("Runtime manifest does not describe a CX Engine starter runtime.")
    if manifest.get("target") != expected_target:
        raise RuntimeError(
            f"Runtime target mismatch: expected {expected_target}, found {manifest.get('target')!r}."
        )
    entries = manifest.get("files")
    if not isinstance(entries, list):
        raise RuntimeError("Runtime manifest has no file list.")

    listed: dict[str, dict] = {}
    for entry in entries:
        if not isinstance(entry, dict) or not isinstance(entry.get("path"), str):
            raise RuntimeError("Runtime manifest contains an invalid file entry.")
        relative = safe_member_path(entry["path"]).as_posix()
        if relative in listed:
            raise RuntimeError(f"Runtime manifest lists a duplicate path: {relative}")
        listed[relative] = entry

    actual: dict[str, Path] = {}
    for path in root.rglob("*"):
        if path.is_symlink():
            raise RuntimeError(f"Runtime package contains a symbolic link: {path.relative_to(root)}")
        if path.is_file() and path != manifest_path:
            actual[path.relative_to(root).as_posix()] = path
    if set(actual) != set(listed):
        missing = sorted(set(listed) - set(actual))
        extra = sorted(set(actual) - set(listed))
        raise RuntimeError(f"Runtime manifest path mismatch: missing={missing}, extra={extra}")

    for name, path in actual.items():
        entry = listed[name]
        if not isinstance(entry.get("size_bytes"), int) or not isinstance(entry.get("sha256"), str):
            raise RuntimeError(f"Runtime manifest entry is incomplete: {name}")
        if path.stat().st_size != entry["size_bytes"] or sha256(path) != entry["sha256"]:
            raise RuntimeError(f"Runtime manifest hash/size mismatch: {name}")

    windows = expected_target.startswith("windows-")
    engine = runtime / ("cx-engine.exe" if windows else "cx-engine")
    cli = runtime / ("cx-cli.exe" if windows else "cx-cli")
    if not engine.is_file() or not cli.is_file():
        raise RuntimeError("Runtime package is missing its graphical engine or CLI executable.")
    scripts = runtime / "scripts"
    if not any("Number Hunt" in path.read_text(encoding="utf-8", errors="replace")
               for path in scripts.rglob("*.cx")):
        raise RuntimeError("The packaged starter project is not the Number Hunt game.")
    return runtime, engine, cli


def check_cli(cli: Path, runtime: Path, timeout: float = 30.0) -> None:
    """Run the CLI shipped inside the archive against the extracted project."""
    try:
        result = subprocess.run(
            [str(cli), "--check", str(runtime)],
            cwd=runtime,
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        raise RuntimeError(f"Packaged CLI check timed out after {timeout:.0f} seconds.") from exc
    if result.stdout:
        print(result.stdout.rstrip())
    if result.returncode != 0:
        if result.stderr:
            print(result.stderr.rstrip(), file=sys.stderr)
        raise RuntimeError(f"Packaged cx-cli --check exited with code {result.returncode}.")


def stop_process_tree(process: subprocess.Popen, timeout: float = 3.0) -> None:
    """Stop a smoke-tested application and any child processes it launched."""
    if os.name == "nt" and process.poll() is None:
        # Terminating only the Popen root can leave a child holding the extracted
        # executable open on Windows, especially after the graphical host starts.
        try:
            subprocess.run(
                ["taskkill", "/PID", str(process.pid), "/T", "/F"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                check=False,
                timeout=timeout,
            )
        except subprocess.TimeoutExpired:
            # Fall through to the direct process termination below.
            pass

    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=timeout)


def cleanup_temporary_directory(directory: Path, attempts: int = 6) -> None:
    """Remove extracted package files, retrying brief Windows sharing violations."""
    for attempt in range(attempts):
        try:
            shutil.rmtree(directory)
            return
        except OSError as exc:
            winerror = getattr(exc, "winerror", None)
            retryable = os.name == "nt" and winerror in {5, 32, 33}
            if not retryable or attempt + 1 >= attempts:
                raise
            time.sleep(min(0.25 * (2 ** attempt), 2.0))


def check_graphical(engine: Path, runtime: Path, seconds: float) -> None:
    """Confirm the packaged graphical application stays alive for a short launch window."""
    duration = max(1.0, seconds)
    with tempfile.TemporaryFile() as log:
        try:
            process = subprocess.Popen(
                [str(engine), str(runtime)],
                cwd=runtime,
                stdout=log,
                stderr=subprocess.STDOUT,
            )
        except OSError as exc:
            raise RuntimeError(f"Could not start packaged graphical runtime: {exc}") from exc
        try:
            deadline = time.monotonic() + duration
            while time.monotonic() < deadline:
                code = process.poll()
                if code is not None:
                    log.seek(0)
                    output = log.read().decode("utf-8", errors="replace")
                    if output:
                        print(output, file=sys.stderr)
                    raise RuntimeError(
                        f"Packaged graphical runtime exited before {duration:.1f} seconds (code {code})."
                    )
                time.sleep(0.1)
            print(f"Packaged graphical runtime stayed open for {duration:.1f} seconds.")
        finally:
            stop_process_tree(process)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True, help="Native CX Engine ZIP or TAR.GZ archive")
    parser.add_argument("--target", required=True, help="Expected native target, e.g. linux-x86_64")
    parser.add_argument("--seconds", type=float, default=4.0, help="Graphical launch smoke interval")
    parser.add_argument("--skip-graphical", action="store_true", help="Validate extraction and packaged CLI only")
    args = parser.parse_args()

    try:
        temporary = Path(tempfile.mkdtemp(prefix="cx-package-smoke-"))
        try:
            root = temporary / "extracted"
            extract_archive(args.archive.resolve(), root)
            runtime, engine, cli = verify_package(root, args.target)
            check_cli(cli.resolve(), runtime.resolve())
            if not args.skip_graphical:
                check_graphical(engine.resolve(), runtime.resolve(), args.seconds)
            print(f"Runtime package smoke test passed: {args.target} ({args.archive.name})")
        finally:
            cleanup_temporary_directory(temporary)
    except (OSError, RuntimeError, ValueError, json.JSONDecodeError, tarfile.TarError, zipfile.BadZipFile) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
