from __future__ import annotations

from pathlib import Path

import pytest

from .extension_guard import stale_message


def pytest_configure(config: pytest.Config) -> None:
    # Fail before collection, so a stale engine never produces a result.
    import minispire._core

    message = stale_message(Path(minispire._core.__file__), config.rootpath)
    if message is not None:
        raise pytest.UsageError(message)
