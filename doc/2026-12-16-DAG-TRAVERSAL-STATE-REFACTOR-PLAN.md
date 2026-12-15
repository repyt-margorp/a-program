# Reuse the Generic DAG Traversal Link

## Problem List

1. Remove the per-record active flag and separate traversal-parent pointer.
2. Verify traversal behavior, artifact order, and performance before adoption.

Planned on 2026-12-16 against `6ba17f7a0d5d4533875326e6d7f3afca407b5734`.
This plan follows the published [syntax validation change](2026-12-15-SYNTAX-VALIDATION-DAG-REMOVAL-PLAN.md)
and owns the second finding in the [redundant structure audit](2026-12-14-POINTER-REDUNDANT-STRUCTURE-AUDIT.md#2-share-the-traversal-link-and-completed-order-link-in-the-generic-dag-collector).

## 1. Remove the per-record active flag and separate traversal-parent pointer

### Subjective (User)

- 2026-12-16, current chat, English paraphrase. Write the implementation
  plan for the next refactor.
- 2026-12-14, preceding discussion, English paraphrase. Reduce redundant
  structures while preserving functionality and performance.
- 2026-12-16, active goal, English paraphrase. Implement this plan, write and
  run appropriate verification code, and push the verified change to
  `main`. Treat checking and execution as computation at different stages.
  Use the same data structures and algorithms for the same concepts and
  preserve the design's coherence.

### Objective (Code)

- The current record stores a child cursor, an active flag and a traversal
  parent alongside the indexed node. Completed nodes use a positive ID and a
  successor link in the published postorder list.
  [Collector](../src/compiler/dag.c#L5)
  [Node and budget contract](../src/compiler/dag.h#L9)
- One effect-contribution caller advances the collector a transition at a
  time. Artifact writers iterate from the completed list or look up
  completed IDs. Indexed lookup can also expose an unfinished node with
  ID zero.
  [Effect contribution](../src/compiler/synthesis_effect.c#L168)
  [Reduction image order](../src/compiler/reduction_io.c#L102)
  [Identity image order](../src/compiler/identity_io.c#L228)
- The earlier independent prototype reduced the record from 64 to 48 bytes
  with the same 16-byte arena alignment. It added two C lines. This evidence
  predates the source image syntax validation change.

### Assessment

- Agent selection. Continue with the generic DAG collector, the next
  verified opportunity in the audit. The WHNF allocation finding needs a
  separate lifetime design and benchmark.
- Agent proposal. Use the existing `pg_dag_node.next` slot for the parent
  during traversal and for the successor after completion. Distinguish
  insertion from an index hit. Every already-indexed node with ID zero is
  on the current traversal path while the collector is healthy, so an edge
  to it detects a cycle. A positive ID identifies a completed child that
  can be reused. Both phases use the same record and the same index.
- Implementation decision in `be16a125`. The lookup-and-insert routine
  rejects an index hit with ID zero directly. It returns either a new record
  or an already published one. Each frame saves its parent before reusing
  the link at publication. This removes both fields and needs one index
  lookup per child.

### Plan

- [x] In `dag.c`, reject an unfinished hit in the existing lookup and
  insertion path. Remove the active flag and
  separate traversal-parent pointer. Save the parent locally before
  publishing each completed node, then link it into the existing postorder
  list. Preserve the cursor and the original root pointer across budget
  boundaries. Keep one index lookup per child and preserve the projection
  callback for indexed identity.
- [x] Check consumers of `pg_dag_find`, `pg_dag_node.next` and the completed
  list. Document in `dag.h` that order links are available for nodes with a
  positive ID. Preserve the lookup visibility of unfinished nodes and the
  existing zero-budget and sticky-failure behavior.
- Completion requires both stored fields to be removed and every supported
  caller to observe the same lookup, scheduling and publication behavior.

## 2. Verify traversal behavior, artifact order, and performance before adoption

### Subjective (User)

- 2026-12-14, preceding discussion, English paraphrase. Preserve current
  behavior and performance while simplifying the compiler.

### Objective (Code)

- The audit's 200,000-node chain saved 3,200,000 bytes of record space and
  retained the same postorder. Median wall time went from 76.19 to 69.26 ms.
  The earlier prototype also passed the Core tests with shared and repeated
  roots, split budgets and cycle rejection.
- The published syntax validation change supplies the newer baseline for
  source, image and proof workloads. The chain benchmark isolates the
  generic collector.
- Fresh checks of `be16a125` pass `make check`, `check-generic-sorted`,
  `check-quick-result`, `check-execution`, `check-head-delivery`,
  `check-image-origins`, and `check-prepared-modules`. The new Core tests
  also pass when built against the baseline collector.
- The fresh 200,000-node chain produced the same 599,998 callbacks, IDs and
  postorder. Each record occupies 48 bytes instead of 64, with 16-byte
  alignment. The arena used 9,600,000 instead of 12,800,000 bytes, and
  reserved 9,636,192 instead of 12,837,312 bytes including block headers.
- Fresh Generic Sorted and QuickSort result proofs used 601,643 and
  1,034,894 source Solve steps on both builds. Both save profiles matched
  byte for byte. They cross-loaded with identical final statuses and Solve
  counts, and the candidate rebuilt identical images from the extracted
  source. Images interrupted at budgets zero and 100 matched and resumed
  on both builds.
- The implementation removes one net C line and adds two header comment
  lines. The Core regression tests add 83 lines.
- Fresh O2 timings compare `6ba17f7a` with `be16a125` on one pinned CPU
  per workload. Each round rotated fresh processes for the baseline, a
  second copy of the same baseline, and the candidate after warm-up. The
  table reports median wall time and peak RSS, and the median of paired
  changes in wall and CPU time.

| Workload | Rounds | Wall ms, baseline → candidate | Paired wall | Paired CPU | Peak RSS KiB, baseline → candidate |
| --- | ---: | ---: | ---: | ---: | ---: |
| 200,000-node chain | 18 | 80.95 → 75.06 | −7.35% | −7.36% | 17,566 → 14,488 |
| Generic Sorted source | 8 | 1,257 → 1,276 | +0.83% | +0.83% | 197,620 → 197,720 |
| Generic Sorted source repeat | 16 | 1,275 → 1,272 | −0.71% | −0.71% | 197,652 → 197,640 |
| QuickSort result source | 8 | 1,101 → 1,083 | −2.04% | −2.03% | 156,366 → 156,280 |
| Generic Sorted materialized save | 8 | 2,523 → 2,473 | −1.09% | −1.11% | 223,826 → 220,304 |
| QuickSort result materialized save | 8 | 2,085 → 2,064 | −1.17% | −1.06% | 187,032 → 181,436 |
| Generic Sorted materialized load and recheck | 8 | 2,235 → 2,222 | −0.60% | −0.60% | 237,400 → 237,496 |
| QuickSort result materialized load and recheck | 8 | 1,899 → 1,876 | −0.65% | −0.69% | 178,780 → 178,762 |

- The second baseline's paired wall change was +0.72% for the initial
  Generic Sorted source run and +0.29% in the repeat on a different CPU.
  The candidate finished the chain faster than both baseline processes
  in every round.

### Assessment

- Agent proposal. Verify aligned arena allocation and qualify the shared
  collector through effect contributions, structural checking and artifact
  transport. Exact postorder is part of compatibility because the writers
  serialize the collector's IDs in that order.
- Agent assessment. The storage reduction and exact artifact checks meet
  the acceptance criteria. The apparent Generic Sorted source regression
  was close to the control's variation and did not reproduce. The chain
  gains apply to the collector in isolation.

### Plan

- [x] Extend the Core DAG tests with a shared chain under split budgets,
  sparse child slots, a back edge through a projected alias and a repeated
  completed root. Match callback counts, IDs and list order from bulk and
  incremental traversal. Verify zero-budget polling and the error on a
  different original root, including a projected alias, when resuming with
  positive budget. Verify that the collector stays failed after a rejected
  edge.
  [Core DAG fixtures](../tests/core.c#L52)
- [x] Run `make check`, `check-generic-sorted`, `check-quick-result`,
  `check-execution`, `check-head-delivery`, `check-image-origins` and
  `check-prepared-modules`. Cover effect contributions, reduction and
  identity checkpoints, and the Generic Sorted and QuickSort result
  theorems. Compare completed `.a` bytes in both save modes, cross-load
  both ways, and check pending save/resume and exact source extraction.
  The round-trip gate covers `.a -> .p -> .a`.
- [x] Compare clean `6ba17f7a` and candidate O2 builds using warmed,
  interleaved fresh processes on the same CPU per workload. Report
  per-record size, aligned arena bytes, wall and CPU time, and peak RSS.
  Use the 200,000-node chain plus normal proof checking and image save and
  load. Repeat apparent regressions with a repeated-baseline control.
  Record C and header line changes separately from storage changes.
- [x] Push the implementation and verification to `origin/main` and
  verify the published revision. On 2026-12-16 the remote reported
  `7ce0ff7bb1ad538faa9d4532734a01557e2e1bbe`, which includes `be16a125`.
- Completion requires smaller per-node allocation, equivalent traversal
  and artifact behavior, and no reproducible performance regression in
  the measured workloads.
