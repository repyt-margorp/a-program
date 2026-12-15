# Remove the Source Image Syntax Validation DAG

## Problem List

1. Validate source-image syntax in wire order using the existing row table.
2. Verify compatibility, resource use, and performance before adoption.

Planned on 2026-12-15 against `a287a05b492ace4cb59377468015014535f54920`.
The [redundant structure audit](2026-12-14-POINTER-REDUNDANT-STRUCTURE-AUDIT.md#1-eliminate-the-second-syntax-dependency-graph-during-source-image-loading)
records the scratch experiment. This plan owns the implementation work for
its first finding.

Implementation `75ed0a78` is verified and published on `origin/main`.

## 1. Validate source-image syntax in wire order using the existing row table

### Subjective (User)

- 2026-12-15, current chat, English paraphrase. Write a Markdown implementation
  plan for removing the syntax validation DAG identified in the audit.
- 2026-12-14, preceding discussion, English paraphrase. Reduce redundant
  structures while preserving functionality and performance.
- 2026-12-15, active goal, English paraphrase. Implement this plan, write
  and run verification code, and push the verified changes to `main`.
  Compile-time checking and runtime execution are computations at different
  stages. Fit the design to A Program and use shared data structures and
  algorithms for the same concepts, even when coherent implementation
  requires more work.

### Objective (Code)

- The `.a` reader calls `pg_syntax_read` and then `pg_syntax_validate` on
  the selected syntax roots. `read_ref` already requires each nonzero child
  ID to refer to an earlier row. The validator builds a second, pointer-keyed
  `pg_dag` and checks the shape of every reachable node. Unused rows still
  undergo wire decoding and bounds checks. Their local shapes are outside
  validation unless a selected root reaches them.
  [Source reader](../src/compiler/source_io.c#L1107)
  [Wire reader](../src/compiler/syntax_io.c#L205)
  [Shape validation](../src/compiler/syntax_io.c#L131)
- The audit tested a checked reader that reused the wire row table. It matched
  the existing loader on valid, reachable malformed and unreachable malformed
  syntax, including invalid annotations and forward references. The scratch
  version added 19 C and header lines. The active compiler still uses the
  two-stage reader at the stated revision.

### Assessment

- Agent proposal. Keep one wire decoder and reuse the existing local `shape`
  check. Give the source-image loader a checked entry point. Keep the raw
  `pg_syntax_read` contract and the standalone validator for general in-memory
  pointer graphs. The image's backward-ID rule supplies the ordering for the
  checked entry point. Every dependency's validity is known when its parent
  is decoded, so no traversal state or second graph is needed.
- Agent implementation decision in `75ed0a78`. A populated row slot represents
  syntax whose local shape and earlier dependencies have passed. Induction on
  the wire ID establishes this invariant for every published root. Ordinary
  Solve checks the restored program's typing obligations on demand.
- Each row is structurally valid if its own shape is valid and all its nonzero
  references resolve to valid earlier rows. Use an empty slot in the existing
  table to represent an invalid decoded row. Wire ID zero still means an
  absent optional reference. A nonzero ID pointing at an empty slot marks the
  parent invalid. Reject an invalid selected root. This preserves acceptance
  of wire-valid unused rows with invalid shape while still rejecting malformed
  wire data anywhere in the image.

### Plan

- [x] In `syntax_io.c`, add checked decoding to the existing reader. In checked
  mode, propagate invalidity through `left`, `right`, item expressions and
  item annotations. Use the existing row table for this state. Keep token,
  count, allocation and reference bounds checks in the shared decoder.
- [x] Expose the checked entry point in `syntax_io.h` and route source-image
  loading through it in `source_io.c`. Publish selected roots only after
  validating the root table. Preserve successful root order, sharing, and
  exact token bytes and locations. Keep source restoration and its failure
  cleanup at the same boundary.
- [x] In `tests/syntax_io.c` and the existing image tests, cover a malformed
  selected row and one reached through a child, item expression or annotation.
  Cover a wire-valid unused bad row, optional zero IDs, zero or out-of-range
  root IDs, self and forward references, and truncated or oversized input.
  Verify that invalid wire data fails even in an unused row. Include an image
  test through the normal source loader and preserve raw reader controls.
- Completion requires equivalent acceptance and rejection at the source-image
  boundary and removal of its second syntax traversal and DAG allocation.

## 2. Verify compatibility, resource use, and performance before adoption

### Subjective (User)

- 2026-12-14, preceding discussion, English paraphrase. Preserve existing
  functionality and performance while making the compiler easier to maintain.
  The current request selects the syntax validation DAG for planning.

### Objective (Code)

- The audit's scratch build preserved Solve counts and both completed `.a`
  save modes for Generic Sorted and the QuickSort result theorem. The
  Generic Sorted fixtures contain 12,177 syntax rows, corresponding to
  779,328 bytes of temporary DAG records on the audit host before index and
  arena overhead. This is a record-space calculation. The audit measured no
  corresponding reduction in process peak RSS for that workload.
- In the audit's zero-budget load, the baseline and scratch medians were
  9.54 and 7.72 ms for the 10,000-assignment fixture and 170.47 and 168.25 ms
  for the materialized Generic Sorted image. The production change requires
  a fresh comparison.
- Fresh verification of `75ed0a78` passed `make check`, `check-generic-sorted`,
  `check-execution`, `check-image-origins` and `check-prepared-modules`.
  Both completed proofs kept their baseline source-check step counts of
  601,643 and 1,034,894. Both save modes matched the baseline byte for byte,
  including after cross-version loading and `.a -> .p -> .a` reconstruction.
  Saves at budgets zero and 100 matched and resumed to the same result and
  step count. The existing suite covers malformed views and legacy input.
- Counted zero-budget loads of the materialized image exercised the real
  CLI entry point. Baseline syntax validation completed 12,177 DAG records
  for Generic Sorted and 8,090 for the QuickSort result theorem. The candidate
  checked the same root counts during decoding and completed zero syntax
  validation DAG records in either load. The eliminated record space is
  779,328 and 517,760 bytes on this host. Peak RSS includes the entire load.
- Fresh O2 comparisons used rotating sequential fresh processes on the same
  CPU per workload, a warmup, and repeated baseline runs. The wide fixture
  used 24 pairs, the materialized zero-budget load used 14, and each full
  check used eight. Changes are medians of paired ratios. Peak RSS is KiB.

| Workload | Wall median before / after | Wall change | CPU change | Median peak RSS before / after |
| --- | ---: | ---: | ---: | ---: |
| 10,000 assignments, zero-budget load | 9.70 / 7.80 ms | -19.08% | -19.81% | 13,136 / 13,136 |
| Generic Sorted, materialized zero-budget load | 185.76 / 183.77 ms | -0.95% | -0.96% | 63,380 / 63,488 |
| Generic Sorted, source check | 1.252 / 1.240 s | +0.13% | +0.17% | 197,676 / 197,598 |
| QuickSort result theorem, source check | 1.104 / 1.083 s | -1.00% | -0.99% | 156,304 / 156,304 |
| Generic Sorted, load and recheck | 2.009 / 1.987 s | -0.81% | -0.82% | 237,406 / 237,456 |
| QuickSort result theorem, load and recheck | 1.713 / 1.713 s | -0.08% | -0.09% | 178,726 / 178,744 |

- The wide load ranges were 9.44–10.14 ms and 7.66–8.26 ms. Materialized
  zero-budget load ranged from 183.18 to 189.80 ms on the baseline and
  180.91 to 188.29 ms on the candidate. Full check and recheck ranges overlap
  their baseline ranges, and the repeated baseline comparisons account for
  the small signed differences. No reproducible slowdown appeared in these
  probes.
- The committed compiler diff adds 30 C and header lines and removes nine.
  Tests add 127 lines and remove two.

### Assessment

- Agent proposal. Judge the change by elimination of the full second graph,
  preserved image behavior and the cost of the regular load path. Keep one
  shape checker and report the production C and header line change alongside
  scratch bytes. The separate audit findings on the generic DAG collector
  and WHNF entries have independent verification criteria.

### Plan

- [x] Run `make check` and the focused `check-generic-sorted`,
  `check-execution`, `check-image-origins`, and `check-prepared-modules`
  targets. Check both named theorems and their negative cases. Record the
  tested revision and match the baseline Solve outcomes and step counts.
- [x] Save both proofs with `--save-inputs` and `--save-materialized` and
  compare bytes against the baseline. Cross-load in both directions. Run
  `.a -> .p -> .a` and compare exact `--source` output. Exercise legacy
  images, multiple roots, nominal origins, and budget-zero and interrupted
  saves that can resume through completion.
- [x] Confirm by code inspection and a scratch counter that checked source
  loading creates zero syntax-validation DAG records, including on the
  12,177-row fixture. Compare clean O2 builds on the same CPU with warmed,
  interleaved fresh processes. Measure zero-budget load for the synthetic
  syntax-heavy and real materialized images, complete load and recheck, and
  source checking of both proofs. Reuse the sources and providers from the
  proof gates. Record wall time, child CPU time, peak RSS and sample spread.
  Repeat inconclusive or slower comparisons with a repeated-baseline control
  and resolve any reproducible regression.
  [Generic Sorted gate](../tests/generic_sorted.sh)
  [QuickSort result gate](../tests/quick_result.sh)
- Completion requires matching observable image behavior, elimination of the
  measured allocation, and no reproducible performance regression in the
  measured workloads. Record the final code and test changes in this plan.
- [x] Push the verified commits to `origin/main` and verify its remote ref.
- 2026-12-15. `git push origin main` failed to connect to GitHub on port 443
  in the network-disabled execution environment.
- 2026-12-15. The retry pushed the three verified commits. A remote ref query
  confirmed `origin/main` at `2da5d9ee`.
