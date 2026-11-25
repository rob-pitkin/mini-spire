"""The stale-extension check (#13), on files with fixed timestamps.

Each test builds a small repo under tmp_path and sets every mtime itself, so
nothing depends on when this checkout's extension was really built.
"""
from __future__ import annotations

import os
from pathlib import Path

from .extension_guard import newer_sources, stale_message

BUILT = 1_000_000_000_000_000_000  # the extension's mtime, in nanoseconds
SECOND = 1_000_000_000


def _file(path: Path, mtime_ns: int) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("")
    os.utime(path, ns=(mtime_ns, mtime_ns))
    return path


def _repo(tmp_path: Path) -> Path:
    _file(tmp_path / "ext" / "_core.so", BUILT)
    return tmp_path


def _ext(repo: Path) -> Path:
    return repo / "ext" / "_core.so"


def test_a_source_edited_after_the_build_is_reported(tmp_path):
    repo = _repo(tmp_path)
    edited = _file(repo / "src" / "query.cc", BUILT + SECOND)
    assert newer_sources(_ext(repo), repo) == [edited]


def test_sources_from_before_or_at_the_build_are_not_reported(tmp_path):
    # The build reads its sources before it writes the extension, so a source
    # with the extension's own timestamp went into it.
    repo = _repo(tmp_path)
    _file(repo / "src" / "old.cc", BUILT - SECOND)
    _file(repo / "src" / "same.cc", BUILT)
    assert newer_sources(_ext(repo), repo) == []


def test_every_compiled_input_is_checked(tmp_path):
    # A nested header, the bindings, and CMakeLists.txt, which is a file
    # rather than a directory.
    repo = _repo(tmp_path)
    nested = _file(repo / "src" / "detail" / "x.h", BUILT + 1)
    binding = _file(repo / "bindings" / "_core.cc", BUILT + 2)
    cmake = _file(repo / "CMakeLists.txt", BUILT + 3)
    assert newer_sources(_ext(repo), repo) == [cmake, binding, nested]


def test_files_the_extension_is_not_built_from_are_ignored(tmp_path):
    # Python is read from the checkout on import, and the C++ tests are not
    # part of the extension.
    repo = _repo(tmp_path)
    _file(repo / "python" / "minispire" / "env.py", BUILT + SECOND)
    _file(repo / "tests" / "test_query.cc", BUILT + SECOND)
    _file(repo / "pyproject.toml", BUILT + SECOND)
    assert newer_sources(_ext(repo), repo) == []


def test_the_message_names_the_newest_change_and_the_fix(tmp_path):
    repo = _repo(tmp_path)
    assert stale_message(_ext(repo), repo) is None

    _file(repo / "src" / "query.cc", BUILT + SECOND)
    message = stale_message(_ext(repo), repo)
    assert message is not None
    assert "src/query.cc" in message
    assert "uv pip install -e ." in message
