# Writing the action mask straight into the byte buffer (#15)

**Status: agreed and built, 2026-12-19.** Rob's rulings are in §5, what was
built in §6.

Rob ruled on 2026-12-19 that this is done before v2.0.0, ahead of the
benchmark pass's published numbers (#23). The fix itself was agreed on
2026-09-14 (benchmarks/README.md, "Open regression: the mask copy"):
`valid_actions` writes into the env's `uint8_t` buffer instead of returning
a `std::vector<bool>`. This doc settles the details that ruling left open.

## 1. The cost

Measured 2026-12-19, Release, on random play (TASKS.md #23; scratch t23/ of
session 68fe42ba):

| step | total | the mask copy | share |
|---|---:|---:|---:|
| `CombatEnv::step` | 6.9 µs | 5.0 µs | 73% |
| `RunEnv::step` | 7.9 µs | 4.4 µs | 56% |

`CombatEnv::compute_mask` and `RunEnv::refresh_buffers` each copy the
`vector<bool>` into the `uint8_t` mask one element at a time, over all
`kTotalActions` = 8,691 actions. `vector<bool>` is bit-packed, so every read
is a shift and a mask, and the loop cannot become a byte copy. About 0.57 ns
per action, the same rate the README measured at 2,135 wide (0.55 ns).
`valid_actions` (0.63 µs) also allocates and clears the `vector<bool>` on
every call.

## 2. What changes

**The writers.** Two new functions write the mask into a caller's buffer of
`kTotalActions` bytes, 1 for legal and 0 for illegal, setting every byte:

```cpp
// turn_loop.h
void write_valid_actions(const CombatState& state, uint8_t* out);
// run_loop.h
void write_run_valid_actions(const RunState& run, uint8_t* out);
```

`write_valid_actions` is today's `valid_actions` body with the
`vector<bool>` swapped for `out`: one `memset` to 0, then the same walks of
the option list, the hand and the belt, and end turn. Its `if (mask[action])
continue;` read works the same on bytes. `write_run_valid_actions` forwards
to it on the combat screen. On the others it zeroes `out` and sets each index
`run_legal_actions` returns, as `run_valid_actions` does today.

**The env buffers.** `CombatEnv::compute_mask` becomes
`write_valid_actions(state_, mask_buffer_.data())`, and `RunEnv::refresh_buffers`
calls `write_run_valid_actions` the same way. The buffers keep their type and
size, so the zero-copy numpy views in bindings/_core.cc do not change.

**A stale bit is the new risk.** The buffer now outlives the call. A writer
that skipped the zero fill would leave last step's legal actions set, and an
agent could pick an action that is now illegal. Today's code cannot fail this
way, because it rebuilds a fresh vector each time. So every writer zeroes
first, and §4 has a test for it.

## 3. Options

**Q1. What happens to `valid_actions` and `run_valid_actions`.**
- **(a) Keep both, as thin wrappers over the writers (recommended).** Each
  writes into a local byte array and converts to `vector<bool>`. That is the
  cost the env pays today, and it moves to callers off the step path: 52
  calls in tests (49 to `valid_actions`, 3 to `run_valid_actions`, counted
  with `git grep -h "valid_actions(" -- tests`, comments left out), the mask
  oracle among them, and `run_legal_actions`'s combat branch.
  The oracle then checks the byte writer through the wrapper, which the
  2026-09-14 agreement asks for ("must keep comparing engine and reference
  masks through whatever the new signature is").
- **(b) Replace them, changing every caller to bytes.** No second spelling of
  the mask, at the cost of editing those 52 test calls for no behaviour
  change.

**Q2. How the buffer is cleared.**
- **(a) A full `memset` of 8,691 bytes on every call (recommended).** Simple,
  and correct by construction. I estimate it at well under 0.5 µs, but have
  not measured it; §4 measures it.
- **(b) Clear only the indices set last time**, kept in a list on the env.
  Faster in principle, but it adds state that `clone()` must copy, and a
  missed index is the stale-bit bug of §2. Worth considering only if (a)
  measures badly.

**Q3. `run_legal_actions`'s combat branch** builds the `vector<bool>` and
scans all 8,691 entries. It is off the step path today, and it is the
`legal_actions()` MCTS will call (v2-spec §10.4). Recommended: leave it, as
the 2026-12-19 ruling defers MCTS's needs. Changing it later to call the
writer is a two-line change.

## 4. Tests and measurement

- The mask oracle (tests/test_mask_oracle.cc) is unchanged. Under Q1 (a) it
  tests the byte writer through `valid_actions`.
- New: over random play in `CombatEnv` and in `RunEnv`, after every step,
  `action_mask()` equals the writer's output for `state()`, byte for byte.
  The assertion holds for every draw, so it can loop over seeds. It is the
  stale-bit test: mutation-checked by removing the zero fill.
- New: an action legal before a step and illegal after it is 0 in the env's
  mask. Built, not drawn: a hand with one Strike and 1 energy, played, so
  Strike's actions go from 1 to 0.
- The benchmark is re-run under #23's conditions, interleaved against HEAD
  before the change. benchmarks/README.md's "Open regression" section is
  updated with the result, which is #23's to publish.

## 5. Rulings

Ruled by Rob, 2026-12-19, each as recommended.

- **Q1.** Keep `valid_actions` and `run_valid_actions` as wrappers over the
  writers, or replace them? **Keep them** (§3).
- **Q2.** A full `memset` on every call, or clear only the last-set indices?
  **The full `memset`, measured** (§3).
- **Q3.** Leave `run_legal_actions`'s combat branch as it is until MCTS?
  **Leave it** (§3).

## 6. As built (2026-12-19)

As §2, with the rulings in §5. Each writer zeroes all `kTotalActions` bytes
first, and each wrapper writes into a zero-initialised array, so a writer
that lost its fill would still give the wrappers the right answer. The tests
that write into the env's buffer or into a junk-filled one are what catch
that.

Tests, in tests/test_mask_buffer.cc:
- `CombatEnv`, 20 seeds of random play: after reset and after every step,
  `action_mask()` equals `valid_actions(state())` byte for byte.
- `RunEnv`, 20 seeds of random play through Neow, the map, rooms and fights:
  the same against `run_valid_actions`.
- Built: one Strike and 1 energy. Strike's action is 1, then 0 once it is
  played.
- Both writers, into a buffer filled with 0x5A: a fight in progress, a fight
  with Burning Pact's choice open, a won fight, and a run at Neow.

C++ 1887/1887 (1883 before, plus the 4 above), pytest 220/220. The mask
oracle is unchanged and passes through the `valid_actions` wrapper.

Six mutations, all caught: the combat writer skipping its zero fill, the run
writer skipping its zero fill off the combat screen, `CombatEnv` and `RunEnv`
never rewriting the mask, a won fight leaving the mask unwritten (caught only
by the new tests), and a choice leaving its options unset.

Measured (benchmarks/README.md, "Fixed regression"): the combat step went
from 6.93 µs to 2.39 µs, `RunEnv::step` from 7.97 µs to 3.66 µs, and the
Python env path from 99k to 190k steps/sec. The zero fill costs 16 ns, so
Q2's alternative is not needed.
