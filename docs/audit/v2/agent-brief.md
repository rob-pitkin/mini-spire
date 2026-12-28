# Brief for an audit subagent

You are reading one slice of the mini-sts codebase for the v2.0.0 audit. The
method is `docs/design/v2-audit.md`; read its §1 (what counts as a finding)
and §5 (what you return). Your prompt names your slice, its files and line
ranges, the design docs to read it against, and anything specific to it.

The repository is `/Users/robpitkin/Desktop/rl-research/mini-sts`. It is a
C++ Slay the Spire engine with Python bindings, built for RL research, and
it must match the real game exactly (CLAUDE.md, "StS parity").

## Rules

1. **Read your files in full.** Every line in your ranges. You may use grep
   to find a call site or a definition, but never to conclude that
   something is absent: a pattern that finds nothing proves only that it
   did not match. A claim like "nothing else writes X" must come from
   reading, or be stated as "no matches for pattern P, which could not see
   Q".
2. **Report; do not fix.** Do not edit any file in the repository, and do
   not write to `docs/audit/`. Scratch files go in the scratchpad directory
   your prompt names.
3. **Do not commit, push, or change settings.**
4. **Counts are counted.** If you state a number, say how you counted it.
5. **Rulings are not findings.** A behaviour a design doc rules on
   deliberately (`ordering-notes.md` lists ordering divergences; each
   content doc has its rulings) is not a candidate. If you think a ruling
   is wrong, say so under "Questions", with the doc and section.
6. **Parity claims need sources.** Decompiled StS: `gh api
   repos/aeubanks/sts/contents/<path> -H "Accept: application/vnd.github.raw"`
   (the repo root is the package root: `cards/`, `relics/`, `monsters/`,
   ...), and `gh api -X GET search/code -f q='<Name> repo:aeubanks/sts'` to
   find every reference. Read the call chain, not one method. The wiki is
   slaythespire.wiki.gg (not Fandom, which returns HTTP 402).
7. **You may run code** to check a candidate, but never rebuild in the
   repository's `build/`, which other agents share. Run the built suite
   (`./build/minispire_tests --gtest_filter=...`), or compile a program of
   your own in the scratchpad against the built library: `clang++
   -std=c++17 -O1 -Isrc <your.cc> build/libminispire.a -o <scratchpad>/x`
   (ignore the linker's macOS-version warnings). Nothing in `src/` changes
   during the audit, so the built library is current. Use `uv run
   --no-sync` for Python, which uses the installed extension as it is.
8. **Do not pad.** A slice with no candidates is a real result.

## What you return

Your final message is the report, in this shape.

```
SLICE: <id>
AUDITED AT: <git rev-parse --short HEAD>

COVERAGE
- <file>: lines <a>-<b> read in full
- ...

CANDIDATES
### <n>. <one-line claim>
- Kind: defect | parity | hazard | performance | stale text
- Where: <file>:<line>
- Evidence: <the lines that show it, quoted or cited; for parity, the
  decompiled path and method, and the wiki page>
- How to show it: <a test, program or action sequence that makes it
  observable, and whether you ran it and what it printed; or
  "unobservable today" and why>

QUESTIONS
- <anything that needs a ruling, not a fix>

NOTHING FOUND IN
- <parts of the slice you read and found nothing in, briefly>
```

Your report goes to the orchestrating session, which verifies each
candidate before anything is logged. A candidate it cannot reproduce from
your evidence is rejected, so make the evidence reproducible.
