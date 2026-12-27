"""JSONL trajectory logging for human play.

Every state the player saw and every action they took, appended as one JSON
object per line. Human games are the only source of expert trajectories this
project has, so a fight played and not recorded is data thrown away.

Lifted out of play.py when the print-and-prompt loop was retired (ROB-83): the
logging belonged to the loop only by accident of where it was written, and
dropping it along with the loop would have been a silent regression.
"""
from __future__ import annotations

import datetime as _dt
import gzip
import json
import pathlib
import sys

import numpy as np

import minispire
from minispire import _core


def open_log(seed: int, directory: str | pathlib.Path = "logs", *,
             run: bool = False) -> tuple[object, str | None]:
    """Open the trajectory log for a fight, or for a whole run. Returns
    (file_or_None, path_or_None).

    A run's log is gzipped (run-tui.md §9.7, Q29 (b)): its observation is
    11,149 floats, so a plain line is about 117 KB, and gzip makes a step
    about 600 bytes. Every line is flushed (log_run_state, log_run_action),
    so a log cut short reads to its last whole line.

    A failure to open is a warning, never fatal — losing the recording of a
    game is worse than not playing it, but not much worse.
    """
    log_dir = pathlib.Path(directory)
    try:
        log_dir.mkdir(exist_ok=True)
        timestamp = _dt.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")
        if run:
            path = log_dir / f"{timestamp}-run-seed{seed}.jsonl.gz"
            return gzip.open(path, "wt"), str(path)
        path = log_dir / f"{timestamp}-seed{seed}.jsonl"
        return open(path, "w"), str(path)
    except OSError as exc:
        print(f"warning: could not open log file: {exc}", file=sys.stderr)
        return None, None


def log_state(log, env, obs: np.ndarray) -> None:
    """Record the state the player is about to act on.

    The full obs vector, not a summary: this is training data, and which parts
    matter is not knowable when the line is written.
    """
    if log is None:
        return
    log.write(json.dumps({
        "event": "state",
        "turn": int(env.turn_number),
        "outcome": str(env.outcome),
        "obs": [float(x) for x in obs],
        "action_mask": [bool(b) for b in env.action_masks()],
    }) + "\n")


def log_action(log, turn: int, action: int, reward: float, terminated: bool) -> None:
    """Record the action taken and what it produced."""
    if log is None:
        return
    log.write(json.dumps({
        "event": "action",
        "turn": turn,
        "action": action,
        "reward": float(reward),
        "terminated": bool(terminated),
    }) + "\n")


# --- A whole run (run-tui.md §9.7) ------------------------------------------


def _write(log, record: dict) -> None:
    # Flushed line by line: gzip's sync flush keeps everything written so far
    # readable if the app is killed before the file is closed.
    log.write(json.dumps(record) + "\n")
    log.flush()


def log_run_start(log, run_env) -> None:
    """The run's first line: which run, by the seed it was started from, and
    which layout its lines hold (LAYOUT_VERSION is the observation's,
    run_obs.h)."""
    if log is None:
        return
    _write(log, {
        "event": "run",
        "seed": int(run_env.run_seed),
        "obs_size": int(run_env.OBS_SIZE),
        "num_actions": int(len(run_env.action_mask())),
        "layout_version": int(_core.LAYOUT_VERSION),
        "version": minispire.__version__,
    })


def log_run_state(log, run_env, obs: np.ndarray) -> None:
    """Record the state the player is about to act on, with the screen it is
    shown on. The full obs vector, as a fight's: see log_state."""
    if log is None:
        return
    in_fight = run_env.phase == _core.Phase.Combat
    _write(log, {
        "event": "state",
        "floor": int(run_env.floor),
        "phase": str(run_env.phase),
        "screen": str(run_env.view().screen),
        "turn": int(run_env.turn_number) if in_fight else None,
        "outcome": str(run_env.outcome),
        "obs": [float(x) for x in obs],
        "action_mask": [bool(b) for b in run_env.action_mask()],
    })


def log_run_action(log, floor: int, action: int, reward: float,
                   terminated: bool, truncated: bool) -> None:
    """Record the action taken, on the floor it was taken, and what it produced."""
    if log is None:
        return
    _write(log, {
        "event": "action",
        "floor": int(floor),
        "action": int(action),
        "reward": float(reward),
        "terminated": bool(terminated),
        "truncated": bool(truncated),
    })
