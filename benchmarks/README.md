# Benchmarks

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target minispire_bench
uv run python benchmarks/bench.py --json benchmarks/results.json
```

**Release only.** Debug and ASan builds differ by an order of magnitude and are
not publishable numbers.

## The two numbers, and why both

| | what it measures | M1 MacBook Pro |
|---|---|---:|
| **engine path** | `CombatEnv` driven from C++ — step, observation, mask. No Python. | ~438k steps/sec |
| **env path** | the same work through pybind11 + the Gymnasium wrapper, end to end. | ~259k steps/sec |

The 1.7× gap between them is the cost of crossing into Python once per step.

The engine path bounds what the binding layer could ever reach; the env path is
what a training loop actually gets. Publishing one without the other invites the
reader to assume the wrong one.

## What this harness is careful not to do

The figure published before ROB-81 was mostly measuring itself. A per-step
Python list comprehension over the mask cost roughly eight times the engine work
it was timing, and because that scan scales with the action space, the reported
number *fell 25% while the engine got 2.3× faster*. A benchmark that moves
opposite to the thing it measures cannot support a claim.

Two habits follow from that:

- **The headline is measured end to end, not derived by subtraction.** The
  `env_e2e` loop reads the mask, picks a legal action, steps, and resets, timed
  from *outside* the loop with no `perf_counter` calls inside it. An earlier
  version reported a `net` figure by timing its own action sampling and
  subtracting it — an estimate wearing a measurement's clothes, and one whose
  instrumentation landed inside the region it was correcting. The two agree to
  within half a percent, which is reassuring but is not a reason to keep
  publishing the derived one.
- **Sampling is still reported, separately.** A trained policy consumes the mask
  directly and never allocates an array of legal indices, so the harness's
  `flatnonzero` + RNG cost is not the environment's. It is about a third of wall
  time, which is the whole reason the two numbers differ.
- **The engine path drives `CombatEnv`, not raw `CombatState`.** An earlier
  draft of this benchmark timed `valid_actions` + `apply_action` only, which
  skips computing the observation — strictly less work than the env path does,
  making the binding look ~4.7× more expensive than it is. Same work on both
  sides or the comparison is meaningless.

## Batching

The batch sizes step N environments round-robin in **one thread**. That measures
how per-step Python overhead amortises, and the honest answer today is that it
does not — the numbers are flat. Real vectorisation needs ROB-57 (thread-safe
`CombatEnv`); until then, treat the batched rows as a control rather than a
scaling result.

## Fixed regression: the mask copy (#15, 2026-12-19)

> **Fixed 2026-12-19, before v2.0.0 (#15, `docs/design/mask-buffer.md`).**
> `write_valid_actions` and `write_run_valid_actions` now write straight into
> the env's byte buffer; `valid_actions` and `run_valid_actions` remain as
> wrappers for callers off the step path. Release, interleaved three rounds
> against the binary built from the commit before (`667e2bc`), each a median
> of 5 trials, at load averages from 25 (just after the builds) down to 6.9:
>
> | | before | after |
> |---|---:|---:|
> | `CombatEnv` step (`apply_action_us`) | 6.93 µs | 2.39 µs |
> | `RunEnv::step`, random play | 7.97 µs | 3.66 µs |
> | combat reset | 15.9 µs | 11.2 µs |
> | engine path | 93.8k steps/sec | 171k steps/sec |
> | env path (`bench.py`, 1 env) | 99k steps/sec | 190k steps/sec |
>
> The three rounds spread by 0.5% at most for `CombatEnv`, and by 2.5% at
> most for `RunEnv::step`. The env path's two runs
> were not interleaved: before at load 2.7, after at load 8.2. The zero fill
> of all 8,691 bytes costs 16 ns. Before the fix, the copy was 5.0 µs of
> the combat step and 4.4 µs of the run step. The section below is the
> regression as it was found, kept as the record.

Widening the action space to v2's 2,135 (commit `a9198af`) cost 14% on the
engine path, measured with `minispire_bench 300000`, Release, run twice and
interleaved against the parent commit:

| | `8319163` (1,622 actions) | `a9198af` (2,135 actions) |
|---|---:|---:|
| engine steps/sec | 347k | 298k |
| `apply_action_us` (includes obs + mask rebuild) | 1.95 | 2.25 |
| `action_select_us` (harness mask scan) | 0.524 | 0.686 |

The 347k baseline is lower than the ~438k in the table above because the
engine has grown since that measurement (Powers, relics, a 270-card
vocabulary). The comparison here is only between these two commits.

**Cause, isolated with a microbenchmark:**

| cost | measured |
|---|---:|
| `decode_action`, combat actions | 2.4 ns (the arithmetic it replaced: 3.1 ns) |
| `valid_actions` | 324 ns |
| `compute_mask` copy loop, 1,622 wide | 896 ns |
| `compute_mask` copy loop, 2,135 wide | 1,175 ns |

`CombatEnv::compute_mask` copies the `std::vector<bool>` returned by
`valid_actions` into the `uint8_t` mask one element at a time, with a bounds
check per element. `vector<bool>` is bit-packed, so every read is a shift and a
mask, and the loop cannot be turned into a byte copy. That loop is now about
half of `step()`, and it grows linearly with the action space. The harness's
`action_select_us` grew by exactly the width ratio (×1.316), for the same
reason.

**Agreed fix:** `valid_actions` writes straight into the env's `uint8_t` buffer
instead of returning a `vector<bool>`. That removes both the copy and the
allocation. The mask oracle (`tests/test_mask_oracle.cc`) must keep comparing
engine and reference masks through whatever the new signature is.

**Sequencing (Rob, 2026-09-14):** batched into the optimisation pass that
follows v2, when v2 is benchmarked against v1. Not fixed piecemeal now.

## Results

`results.json` records the machine, the observation and action sizes, and the
raw numbers, because throughput claims are meaningless without them — the same
build on a different machine is a different number.
