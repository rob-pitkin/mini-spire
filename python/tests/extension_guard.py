"""Detect a C++ extension built before its latest source change (#13).

The editable install builds minispire._core once and keeps it. Python under
python/minispire is read from the checkout on every import, but the engine is
not: after a change to src/, the tests run the old engine until it is rebuilt,
and stale results have been reported as verification. conftest.py runs this
check before any test and fails the run if the extension is stale.

pyproject.toml's [tool.uv] cache-keys make `uv run` rebuild on the same
changes. This check covers what that misses: `.venv/bin/pytest`,
`uv run --no-sync`, and editor test runners.
"""
from __future__ import annotations

from pathlib import Path

# What the extension is compiled from, relative to the repo root.
# pyproject.toml is left out: most edits to it (pytest settings, dependencies)
# do not change the built extension.
SOURCES = ("CMakeLists.txt", "src", "bindings")


def newer_sources(extension: Path, repo: Path) -> list[Path]:
    """Source files modified after `extension` was written, newest first."""
    built = extension.stat().st_mtime_ns
    newer = []
    for name in SOURCES:
        root = repo / name
        files = [root] if root.is_file() else root.rglob("*")
        newer += [
            p for p in files if p.is_file() and p.stat().st_mtime_ns > built
        ]
    return sorted(newer, key=lambda p: p.stat().st_mtime_ns, reverse=True)


def stale_message(extension: Path, repo: Path) -> str | None:
    """Why the run should stop, or None if the extension is current."""
    newer = newer_sources(extension, repo)
    if not newer:
        return None
    shown = "\n".join(f"  {p.relative_to(repo)}" for p in newer[:5])
    more = f"\n  ... and {len(newer) - 5} more" if len(newer) > 5 else ""
    return (
        f"minispire._core was built before {len(newer)} of its source files "
        f"last changed, so these tests would run the old engine:\n"
        f"{shown}{more}\n"
        f"Rebuild it with `uv pip install -e .` and run the tests again."
    )
