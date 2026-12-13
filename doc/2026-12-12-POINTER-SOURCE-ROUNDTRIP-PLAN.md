# Pointer Compiler Source Round-Trip

## Problem List

1. P1. Preserve the runnable structured-artifact compiler and restore the archived pointer compiler as the development baseline.
2. P2. Recover ordinary source from a completed artifact and recompile it with the same behavior and checking cost.

## P1. Preserve and restore the baselines

### Subjective (User)

- 2026-12-13, resumed goal, English paraphrase: continue the active plan and
  push main after implementation and verification. Retain A Program's staged
  computation and shared algorithms across compilation, checking and execution.

- 2026-12-12, current chat, English paraphrase: archive the current IR rewrite
  in runnable form. Copy the previous implementation that checks `quick_sorted`
  in about two seconds into active development. Keep the archived original
  unchanged.

### Objective (Code)

- Baseline revision `35638830ec6d51fe80b7708349afc3b652f538f8` with the local
  `src/compiler/` tree and prototypes. The previous compiler is frozen in
  [the pre-rewrite archive](../archive/2026-10-25-pre-ir-rewrite/).
- The archived pointer checker completes the original generic Sorted source
  and its provider in a median of 1.95 seconds in six strict O2 runs.
  [Baseline measurements](evidence/2026-11-07-recursive-function-graphs/quick-sorted-verifier-comparison-2026-12-12.json)
- The structured-artifact snapshot builds all four tools and passes compute,
  saved-work, source CLI and original QuickSort helper checks. All 4,416
  previously tracked prototype paths have byte-identical counterparts in the
  original pointer archive. The live pointer copy uses the old scheduler,
  evaluator and typing code at their original hashes.

### Assessment

- Agent implementation decision. Preserve the current compiler, examples,
  tests and its applicable prototypes as a self-contained build. Keep the
  current compiler's verified execution and unfinished proof boundaries in
  its archive record. Use the old accepted pointer sources and tests as the
  new active compiler at `src/compiler/`.

### Plan

- [x] Preserve and build the structured-artifact snapshot with its own Makefile.
- [x] Copy the pointer compiler and its tests. Rebuild and check the active
  entry points against the archived baseline.

## P2. Recover and recompile source

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: add `.a -> .p -> .a` to the
  restored pointer compiler without losing its proof-checking speed. Preserve
  successful compilation as the condition for the round-trip result.
- Earlier source recovery clarification, English paraphrase: preserve authored
  names, `::` expectations and meaningful nominal distinctions. Physical
  anonymous term sharing can be rebuilt. Use the same declared providers.

### Objective (Code)

- The old `APGSRC70` image retains the syntax DAG and source origins. A
  read-only test decoded the original archived Sorted image and found all
  72 source items. Re-encoding its parsed syntax matches the original
  source parse exactly, including `quick_sorted` and its expectation.
- The old command line loads and saves program images and prints selected
  Core results. The program records enough syntax to validate a source
  projection at its artifact boundary.
- `--source` writes the retained root's authored text after parsing it and
  comparing the complete syntax with the saved root. A source view is carried
  alongside the original image codec. `pg_sources_read` serves the CLI and
  existing callers for both `APGSRC70` and `APGSRCV1`. O2 and ASan/UBSan tests
  reproduce byte-identical compiled images from the original generic Sorted
  source and cover both save modes, multiple roots and incompatible views.
- In six paired runs with the same source and provider, ordinary checking's
  median wall time was 0.828 s for the archive and 0.822 s for the active
  build. Including a save, the medians were 0.858 s and 0.851 s. Every run
  reported 601,644 Solve steps. See [release evidence](evidence/2026-12-12-pointer-source-roundtrip/verification.json).
- The staged publication tree passes the default test suite, source
  compatibility, Generic Sorted and execution checks. Both archives build
  from that same tree. The original pointer archive checks Generic Sorted
  and the structured compiler passes its source, replay and QuickSort helper
  checks.

### Assessment

- Agent implementation decision. Capture the bytes already owned by the shared
  source parser. Retain them at the artifact boundary and associate each view
  with its saved root. Check that they reproduce the root's saved syntax before
  projecting. Reuse the old image codec for the underlying program and preserve
  ordinary Solve, evaluation, and nominal allocation. Keep the old image
  reader available for existing artifacts.

### Plan

- [x] Capture and transport a source view. Add source projection through the
  ordinary artifact CLI and validate it with the shared parser.
- [x] Compile the original generic Sorted theorem, recover its `.p`, compile
  again against the same provider, and compare the images and checking results.
- [x] Exercise independent declarations, aliases, expectations, substituted
  source views, truncated images and the legacy reader. Compare matched
  archived and active timings for normal checking and artifact publication.
- [x] Verify the staged publication tree with the active tests and both archived
  builds.
