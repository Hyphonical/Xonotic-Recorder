#!/usr/bin/env python3
"""Compresses recorder logs with gzip, replacing each original with its archive."""

from __future__ import annotations

import argparse
import gzip
import sys
import time
from pathlib import Path
from typing import Final

# ── Constants ─────────────────────────────────────────────────────────────────
IDLE_SECONDS: Final = 60.0
COMPRESSION_LEVEL: Final = 9
DEFAULT_DIR: Final = Path.home() / ".xonotic" / "data" / "recordings"

# ── Functions ─────────────────────────────────────────────────────────────────
def main(arguments: list[str] | None = None) -> int:
    options = _parse(arguments)
    if not options.dir.is_dir():
        print(f"{options.dir}: not a directory")
        return 1

    failures = 0
    for path in sorted(options.dir.glob("*.log")):
        try:
            print(f"{path.name}: {compress(path)}")
        except OSError as error:
            failures += 1
            print(f"{path.name}: failed, {error}")

    return 1 if failures else 0


# ── Helpers ───────────────────────────────────────────────────────────────────
def _parse(arguments: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--dir",
        type=Path,
        default=DEFAULT_DIR,
        help="folder holding .log recordings (default: %(default)s)",
    )
    return parser.parse_args(arguments)


def compress(path: Path) -> str:
    """Replaces a log with a verified archive beside it and says what happened."""
    target = path.with_name(path.name + ".gz")
    if target.exists():
        return "skipped, an archive with this name exists"
    if IDLE_SECONDS > time.time() - path.stat().st_mtime:
        return "skipped, written in the last minute"

    data = path.read_bytes()
    partial = target.with_name(target.name + ".part")
    partial.write_bytes(gzip.compress(data, compresslevel=COMPRESSION_LEVEL))
    try:
        verified = gzip.decompress(partial.read_bytes())
    except OSError:
        verified = None
    if verified != data:
        partial.unlink()
        raise OSError("archive does not match the log")
    partial.rename(target)

    return _remove_original(path, target)


def _remove_original(path: Path, archive: Path) -> str:
    try:
        path.unlink()
    except PermissionError:
        # A still-open log keeps its original, and the archive is dropped.
        archive.unlink()
        return "skipped, still open in the game"

    return "compressed"


if __name__ == "__main__":
    sys.exit(main())
