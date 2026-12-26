#!/usr/bin/env python3
"""Syntax-check CX/Skript snippets embedded in public Markdown documentation.

Only fenced blocks explicitly labelled ```cx or ```skript are checked.
Each block is parsed in its own temporary project so independent examples do not
collide through duplicate function, canvas, or event declarations.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path


FENCE = re.compile(
    r"^\x60\x60\x60(?P<language>cx|skript)(?:[ \t][^\r\n]*)?\r?\n"
    r"(?P<source>.*?)^\x60\x60\x60[ \t]*$",
    re.IGNORECASE | re.MULTILINE | re.DOTALL,
)


@dataclass(frozen=True)
class Snippet:
    source_path: Path
    display_path: str
    start_line: int
    language: str
    source: str


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Parse-check fenced CX and Skript code samples in Markdown documentation."
    )
    parser.add_argument("--cli", required=True, help="Path to the built cx-cli executable.")
    parser.add_argument("--docs", required=True, help="Documentation directory to scan recursively.")
    parser.add_argument(
        "--extra",
        action="append",
        default=[],
        help="Additional Markdown file to scan; may be supplied more than once.",
    )
    parser.add_argument(
        "--repo-root",
        default=".",
        help="Repository root used as the working directory and for readable source paths.",
    )
    parser.add_argument("--timeout", type=float, default=45.0, help="Per-snippet CLI timeout in seconds.")
    return parser.parse_args()


def display_path(path: Path, repo_root: Path) -> str:
    try:
        return path.resolve().relative_to(repo_root.resolve()).as_posix()
    except ValueError:
        return path.name


def collect_snippets(docs: Path, extra_files: list[Path], repo_root: Path) -> list[Snippet]:
    markdown_files: set[Path] = set()
    if not docs.is_dir():
        raise FileNotFoundError(f"Documentation directory not found: {docs}")
    markdown_files.update(path.resolve() for path in docs.rglob("*.md") if path.is_file())
    markdown_files.update(path.resolve() for path in extra_files if path.is_file())

    snippets: list[Snippet] = []
    for path in sorted(markdown_files):
        try:
            document = path.read_text(encoding="utf-8")
        except (OSError, UnicodeError) as exc:
            raise RuntimeError(f"Could not read documentation file {path}: {exc}") from exc

        for match in FENCE.finditer(document):
            source = match.group("source")
            if not source.strip():
                continue
            start_line = document.count("\n", 0, match.start()) + 1
            snippets.append(
                Snippet(
                    source_path=path,
                    display_path=display_path(path, repo_root),
                    start_line=start_line,
                    language=match.group("language").lower(),
                    source=source,
                )
            )
    return snippets


def check_snippet(
    cli: Path,
    snippet: Snippet,
    number: int,
    temporary_root: Path,
    repo_root: Path,
    timeout: float,
) -> bool:
    project = temporary_root / f"snippet_{number:04d}"
    scripts = project / "scripts"
    scripts.mkdir(parents=True, exist_ok=False)
    source_file = scripts / "main.cx"

    # A leading comment ties any parser line number back to the Markdown source.
    source_file.write_text(
        f"# Extracted from {snippet.display_path}:{snippet.start_line} ({snippet.language})\n"
        + snippet.source,
        encoding="utf-8",
    )

    try:
        result = subprocess.run(
            [str(cli), "--check", str(project)],
            cwd=repo_root,
            text=True,
            encoding="utf-8",
            errors="replace",
            capture_output=True,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired:
        print(
            f"FAIL: {snippet.display_path}:{snippet.start_line} "
            f"({snippet.language}) exceeded {timeout:g} seconds.",
            file=sys.stderr,
        )
        return False
    except OSError as exc:
        print(
            f"FAIL: {snippet.display_path}:{snippet.start_line}: could not run cx-cli: {exc}",
            file=sys.stderr,
        )
        return False

    if result.returncode == 0:
        return True

    print(
        f"FAIL: {snippet.display_path}:{snippet.start_line} "
        f"({snippet.language}, snippet {number})",
        file=sys.stderr,
    )
    if result.stdout:
        print(result.stdout, file=sys.stderr, end="" if result.stdout.endswith("\n") else "\n")
    if result.stderr:
        print(result.stderr, file=sys.stderr, end="" if result.stderr.endswith("\n") else "\n")
    return False


def main() -> int:
    args = parse_args()
    repo_root = Path(args.repo_root).expanduser().resolve()
    cli_arg = Path(args.cli).expanduser()
    cli = (repo_root / cli_arg).resolve() if not cli_arg.is_absolute() else cli_arg.resolve()
    docs_arg = Path(args.docs).expanduser()
    docs = (repo_root / docs_arg).resolve() if not docs_arg.is_absolute() else docs_arg.resolve()
    extra_files = []
    for raw in args.extra:
        path = Path(raw).expanduser()
        extra_files.append((repo_root / path).resolve() if not path.is_absolute() else path.resolve())

    if not cli.is_file():
        print(f"cx-cli executable not found: {cli}", file=sys.stderr)
        return 2

    try:
        snippets = collect_snippets(docs, extra_files, repo_root)
    except (FileNotFoundError, RuntimeError) as exc:
        print(str(exc), file=sys.stderr)
        return 2

    if not snippets:
        print("No fenced CX/Skript documentation snippets were found.", file=sys.stderr)
        return 2

    failures = 0
    with tempfile.TemporaryDirectory(prefix="cx-doc-snippets-") as temporary:
        temporary_root = Path(temporary)
        for number, snippet in enumerate(snippets, start=1):
            if not check_snippet(cli, snippet, number, temporary_root, repo_root, args.timeout):
                failures += 1

    if failures:
        print(
            f"Documentation syntax checks failed: {failures} of {len(snippets)} snippets.",
            file=sys.stderr,
        )
        return 1

    print(
        f"All documentation syntax snippets passed: {len(snippets)} "
        "CX/Skript code blocks parsed without errors."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
