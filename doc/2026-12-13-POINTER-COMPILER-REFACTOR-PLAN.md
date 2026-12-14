# Pointer Compiler Responsibility Refactor

## Problem List

1. P1. Separate the saved program reader from its writer.
2. P2. Give typed computation and source declaration processing clear owners.
3. P3. Consolidate the structural projection work shared by functions and CBPV.
4. P4. Share the advance path for an owned typed query.
5. P5. Remove requests that only retrieve available structure.

## P1. Separate the saved program reader from its writer

### Subjective (User)

- 2026-12-13, current chat, English paraphrase: report the pointer compiler's
  current code size and help refactor the codebase.
- 2026-12-13, current chat, English paraphrase: clarify whether the previous
  pointer compiler already supported recovery through `.a -> .p -> .a`.
- Earlier direction, English paraphrase: retain the shared computation and
  verification approach, the pointer compiler's checking speed, and the
  `.a -> .p -> .a` property.

### Objective (Code)

- At HEAD `641673832d1452d421296a3448843cdaf3dddda9`, `src/compiler/` has
  40,061 C lines and 5,972 header lines. `tests/` has 47,471 executable test
  lines and 9,093 `.p` fixture lines. Counts include comments and blanks.
- The October pointer archive has 45,839 C and header lines across its
  compiler modules. The December structured archive has 21,310.
- The October archive's reader restores syntax and lexical origins and
  recreates synthesis inputs. The active compiler adds the command to extract
  validated authored text. See the [source round-trip plan](2026-12-12-POINTER-SOURCE-ROUNDTRIP-PLAN.md).
- The 1,531-line `source_io.c` uses separate flows for collecting the export
  closure and restoring the saved inputs. Their shared format data consists of
  the two magic values and the environment tags.
- Fresh verification, 2026-12-13. The O2 prototype passes the existing source
  round-trip, Generic Sorted, source compatibility, execution, image origins,
  operation origins, handler origins and nesting, and prepared-module targets.
  The round-trip suite includes nominal origins, invalid source views and
  legacy image loading.
- With the same Generic Sorted source and provider, the baseline and the
  prototype both finish in 601,644 Solve steps and produce identical saved
  bytes within each save mode. Both builds load each other's files, agree on
  Solve steps for each save mode and recover the exact authored text. Six
  interleaved source checks give median wall times of 0.809 s for the baseline
  and 0.824 s for the prototype. Individual runs overlap.

### Assessment

- Agent decision. Start with the existing persistence boundary. The reader
  owns validation and restore order. The writer owns selection and encoding
  of the export closure. Keep format definitions private and use the same
  build input list for each consumer of the codec.
- The local prototype based on that revision has a 1,003-line writer, a
  535-line reader and a 15-line private format header. The compiler exposes
  the same codec API. This trial was a responsibility split.

### Plan

- [x] Inspect the largest components and identify a first owning module.
- [x] Implement the split in the prototype and check that the patch applies.
- [x] Qualify the split in a private build against proof, ordinary execution
  and source round-trip controls. Compare saved bytes to the baseline.
- Completion requires identical saved images for Generic Sorted in both
  save modes and successful reconstruction and execution regressions.

## P2. Give typed computation and source declaration processing clear owners

### Subjective (User)

- 2026-12-13, current chat, English paraphrase: help refactor the pointer
  compiler. Earlier implementation guidance asks for a shared computation
  model and for work to run on demand as its dependencies become available.
- 2026-12-13, follow-up in current chat, English paraphrase: the pointer
  compiler is large even compared with the IR rewrite. Determine whether its
  size can be reduced.
- 2026-12-13, latest clarification in current chat, English paraphrase:
  consolidate equivalent modules gradually and keep performance at least as
  good as the current compiler.

### Objective (Code)

- At the same revision, `evidence.c` has 5,903 lines and `synthesis.c` has
  5,129. Together they account for 24% of the compiler's C and header lines.
- `evidence.c` owns receipt allocation and premise retention alongside typed
  observation and reduction workers. The typed Fold worker around line 1520
  already requests operands through `pg_typed_query`. It looks up a handler's
  receipt and classifier, then rebuilds through the normal proof rules. The
  handler signature and the context receipt already have accessors.
- `synthesis.c` owns lexical declaration registration and module activation
  and contains the source Match work and its generalization. Definition and
  module work use the existing job lifecycle and saved lexical entries. The
  writer visits entries through `pg_synthesis_definition_entry` and records
  the cursor. The reader reconnects the entries through the corresponding
  `pg_synthesis_definition_resume` interface.

### Assessment

- Agent proposal. Examine typed Fold as a candidate for moving computation
  workers out of the receipt owner. Keep receipt admission centralized and
  use already checked rules through the existing typed query path.
- Agent proposal. Examine declaration and namespace lifecycle as a second
  boundary. Registration, activation and saved entries need a common owner.
  Preserve the current pending keys and dependency ordering during the move.

### Plan

- [ ] Trace the Fold worker's dependencies on receipt internals. Prototype the
  split if its interface can use existing typed inputs and proof rules.
- [ ] Trace registration, activation and restore callers together and choose
  a declaration owner with a reviewable interface.
- Completion requires a documented ownership boundary for each candidate and
  regression checks of any prototype against the original Generic Sorted
  theorem, execution and the source round trip.

## P3. Consolidate structural projection work

### Subjective (User)

- 2026-12-13, current chat, English paraphrase: consolidate modules that do
  the same work in small increments. Preserve or improve current performance.
- 2026-12-13, current chat, English paraphrase: authorize editing the active
  compiler for this refactor, stage, commit and push in small increments, and
  check GitHub CLI availability.

### Objective (Code)

- At `641673832d1452d421296a3448843cdaf3dddda9`, the pointer compiler has
  24,723 more C and header lines than the December IR rewrite archive.
  The `synthesis*`, `evidence*` and `typed_query*` modules alone contain
  22,436 C and header lines.
  The default `pointer-check` command links 36,661 of the 40,061 C lines.
  The other C files include optional witness validation and codecs exercised
  by the test targets. The archived `check-sorted-original` remains a separate
  gate for the original proof.
- `synthesis_function.c` and `synthesis_cbpv.c` each implement term and
  classifier jobs that read accepted occurrences or derive a description
  from pending inputs. The jobs duplicate result storage, comparison scratch
  cleanup and the accepted-occurrence path. A plain derivation's rule is
  immutable and the sets of rules handled by these two projections are disjoint.
- Fresh O2 verification, 2026-12-13. The prototype passes Generic Sorted,
  the generic QuickSort result theorem, local and strong Sorted, family-domain
  conversion, execution, source compatibility, handler origins and nesting,
  and source round-trip targets.
- The promoted compiler matches the verified prototype source byte for
  byte. The working-tree build passes layout, Generic Sorted, QuickSort
  result, execution, handler origins and nesting, and round-trip checks.
- Baseline and prototype from the same revision both check Generic Sorted
  in 601,644 Solve steps and the QuickSort result theorem in 1,034,882.
  Generic Sorted's `.a` bytes match in both save modes, and both builds
  extract the same source from the other build's image.
- Twelve interleaved pairs for each theorem ran on the same CPU core with
  the same source and provider. Median wall times for baseline and prototype
  were 1.8483 s and 1.8483 s for Generic Sorted, and 1.5688 s and 1.5674 s
  for the QuickSort result theorem. Median paired wall-time changes were
  +0.07% and -0.03%, respectively, within the observed variation.

### Assessment

- Agent decision. Prototype one owner for plain-derivation term and
  classifier projection. Keep rule-specific dependency requests and
  construction in the existing order. Use the existing work interner and
  retain the current distinction between descriptive terms and evidence.
- The [shared structural projection module](../src/compiler/synthesis_structure.c)
  reduces the compiler's C and header total by 57 lines. It shares the job
  classes and checked-result path while keeping the two rule implementations
  private to the owner. Its common allocation reserves space for the larger
  of the computation and function cursors.
- Keep proof admission, scheduling, object serialization and optional
  features out of this change. Use checks and paired timings from the same
  source and provider to decide qualification.

### Plan

- [x] Implement a prototype with one structural projection owner and count
  the net line change.
- [x] Run Generic Sorted, execution and round-trip checks. Compare Solve
  counts, saved bytes and time with an O2 baseline of the same revision.
- [x] Verify the promoted compiler build for publication on `main`.
- [x] Publish the structural projection change. The promoted revision is
  `643764e4` on `origin/main`.
- Completion requires a net reduction in compiler C and header lines, passing
  equivalence checks, and no repeatable slowdown in the paired measurements.

## P4. Share the advance path for an owned typed query

### Subjective (User)

- 2026-12-13, current chat, English paraphrase: consolidate equivalent work in
  small changes, preserve or improve performance, and commit and push each
  verified increment.

### Objective (Code)

- At `643764e4`, `pg_synthesis_await_query` and `pg_synthesis_wait_pending`
  check query ownership before calling `pg_synthesis_yield_query`. That
  function repeats the same live-entry lookup. Each call is synchronous and
  these paths execute no mutation between the checks.
- Fresh O2 verification on 2026-12-13, with the change in `synthesis_work.c`.
  Generic Sorted, QuickSort result, local and strong Sorted, execution,
  handler nesting and source round trip pass. The two proof benchmarks take
  the same 601,644 and 1,034,882 Solve steps as `643764e4`. Generic Sorted
  gives identical artifacts and recovered source for both save modes.
- The retained QuickSort regression and all four derived-LT provider and
  partition-order cases pass. The frozen case completed in the standard
  runner. The remaining cases ran in parallel copies of the test script
  with only its variant selection changed. The redundant serial run was
  stopped as it entered the already scheduled derived case.
- Eight paired checks per theorem on one CPU core give median paired
  wall-time changes of -0.25% for Generic Sorted and +0.24% for the
  QuickSort result theorem. Both are within the observed variation.

### Assessment

- Agent decision. Have the public entry points validate the live query once
  and share a private function that advances an owned pending query. Preserve
  the existing failure statuses and the single-step scheduling budget.

### Plan

- [x] Share the validated advance path and check the working-tree compiler.
- [x] Compare proof counts, artifact output and timing against `643764e4`.
- [x] Finish the four derived-LT cases and verify the change for publication.
- Completion requires both entry points to retain their existing failure
  handling, pass the regression tests and publish as a separate commit.

## P5. Remove requests that only retrieve available structure

### Subjective (User)

- 2026-12-13, current chat, English paraphrase: implement the removal of jobs
  that reconstruct structure already available from Core or a checked node.
  The preceding refactor guidance calls for small commits and pushes and for
  preserving or improving performance.
- 2026-12-13, follow-up in current chat, English paraphrase: use the design in
  which the process that first obtains Core exposes its pointer.

### Objective (Code)

- Baseline `7c5f4434`. The [size and request audit](2026-12-13-POINTER-VS-IR-REWRITE-SIZE-AUDIT.md#p3-identify-jobs-that-rebuild-structure-available-from-an-existing-term)
  verifies a direct application operand path in isolation. The caller's
  typed query can reuse a checked child without an occurrence-input request.
- The promoted direct path passes Generic Sorted, the QuickSort result
  theorem, execution, source round trip, Core and typed-structure tests.
- Consumer follow-up, relative to `59740584`. The function graph planner
  reads the checked input before requesting a typed query. The same suites
  pass. Generic Sorted finishes in 601,635 Solve steps on both builds and
  produces identical artifacts in both save modes. The wall medians in six
  paired O2 runs were 1.8372 s and 1.8354 s.
- Published Core follow-up, 2026-12-14, relative to `b1be5833`. A prepared
  source identifies its underlying producer. A term-structure reader borrows
  the producer's completed Core from its existing structural result or
  accepted occurrence. The synthesis regression covers both source and rule
  producers. It reads published Core before acceptance and asserts no increase
  in jobs, receipts or Solve steps. Generic Sorted stays at 601,635 steps with
  byte-identical completed images in both save modes. Both builds recover
  the exact source from the other build's images. The full O2 `make check`
  and the focused execution and Generic Sorted gates pass.
- In eight interleaved O2 pairs on one CPU, the final Generic Sorted median
  was 1.8388 s against 1.8396 s at `b1be5833`. The QuickSort result theorem
  took 1.5599 s against 1.5593 s and 1,034,882 steps in both builds. The paired
  timing changes were -0.24% and +0.19%, within the observed variation.
- The isolated `b1be5833` synthesis suite reproduced a prior size assertion
  failure caused by the consolidated projection cursor. The cursor and the
  result have disjoint lifetimes in handler term construction and now share
  their storage. The existing 64-byte bound on this build passes again.

### Assessment

- Agent decision. Promote the measured direct application path first. Then
  move direct selection to consumers that can use the existing checked
  result immediately, and read published Core from the prepared rule owner.
  Keep existing owners for actual checking, substitution and normalization.

### Plan

- [x] Promote and verify direct application operand selection.
- [x] Avoid creating a typed request for direct reads in the function graph
  planner.
- [x] Remove source forwarding work for already available Core, where the
  same structural result and acceptance boundary can be preserved.
- [x] Compare the original Generic Sorted theorem, QuickSort execution and
  result proof, image bytes, round trip, Core and typed structure suites, and
  interleaved O2 timings.
- Publish verified increments as separate commits.
