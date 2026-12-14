# Pointer Compiler Intermediate State Refactor Plan

## Problem List

1. Serve synchronous classifier proofs from the checked occurrence.
2. Intern structural requests with one key lookup per creation path.
3. Resolve completed output forwarding in one pass.
4. Consolidate duplicated scope snapshot reference decoding.
5. Verify behavior, performance and source size after each increment.

Baseline `ccfd3a72c042090f57335a8ae011afffb80a6e89`.
The [intermediate-state audit](2026-12-14-POINTER-INTERMEDIATE-STATE-AUDIT.md)
contains measured evidence. This plan owns the implementation work list for
those findings and follows the [published Core work](2026-12-13-POINTER-COMPILER-REFACTOR-PLAN.md#p5-remove-requests-that-only-retrieve-available-structure).

## 1. Serve synchronous classifier proofs from the checked occurrence

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Write a Markdown implementation
  plan for the audited reductions. Reduce intermediate structures while
  preserving functionality and performance.
- 2026-12-14, active goal, English paraphrase. Implement this plan. Fit the
  theory to A Program and use the same structures and algorithms for the
  same concepts. Compile-time checking and runtime execution are computations
  at different stages. Keep this model coherent even if it calls for a larger
  change. Write and run the verification code, then push verified work to
  `main`.
- 2026-12-13, preceding discussion, English paraphrase. The process that
  first obtains Core exposes its pointer to consumers.

### Objective (Code)

- At the baseline, `pg_prove_classifier` obtains a typed query before
  `typed_classifier_step` can return the receipt of the retained type occurrence.
  Occurrence interning checks the retained type's context and Core.
  [Proof path](../src/compiler/evidence.c#L5770)
  [Occurrence invariant](../src/compiler/typing.c#L224)
- The audit counted 976 new ready-subset queries for Generic Sorted and 775
  for the QuickSort result theorem. A later asynchronous request can still
  create a query for the same input.
- Fresh counters in a separate O2 build of `559cefb4` recorded 3,059 ready
  reads for Generic Sorted and 1,963 for the result theorem. Total typed
  queries fell from 64,665 to 63,751 and from 33,189 to 32,478 respectively.

### Assessment

- Agent proposal. The existing receipt is the authority for a ready, checked
  occurrence. Share the check with the typed step. Retain the existing
  request path for formation, deferred evidence and callers that store or
  wait on a handle. Retain distinct `Occurrence` and `Evidence` owners and
  the raw classifier field. Most measured occurrences lack a type edge.
- Agent decision in `7122a573`. Both entry points use the same admission
  checks. Interning establishes that the retained type has the requested
  context and Core. The evidence index supplies the exact first checked
  receipt. The synchronous read leaves an existing asynchronous request's
  progress with that request's owner.

### Plan

- [x] Share `pg_classifier_request`'s context, ownership and judgment
  admission checks in `evidence.c`. After admission, read the retained type's
  existing structural receipt. Reuse the step's result checks or establish
  that the exact interned Core and context imply them. Confirm the same
  result with a query already pending, completed or failed. Leave formation
  and advancement on the typed-query path when there is no usable receipt.
- [x] Check pointer equality with the first owned receipt, zero new typed
  queries for synchronous ready inputs, and stable handles for asynchronous
  requests. Cover foreign and wrong-context inputs, mapped inputs, selected
  universe bounds and imports using the existing evidence and structure tests.
- [x] Run the common gate in problem 5. Report query counts for both proofs
  and the net source change before advancing.

## 2. Intern structural requests with one key lookup per creation path

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Plan reductions in intermediate
  processing while preserving functionality and performance.

### Objective (Code)

- At the baseline, `pg_synthesis_structure_input` checks the structural
  request table before inspecting a producer's result. A miss can call
  `pg_synthesis_work_request` with the same key after inspecting the result.
  The audit counted 8,469 such creation paths for Generic Sorted and 5,405
  for the QuickSort result theorem.
  [Structure entry point](../src/compiler/synthesis.c#L1158)
  [Work interner](../src/compiler/synthesis_work.c#L237)
- Fresh counters at `559cefb4` observed exactly one lookup of the creation
  key in each of 8,469 Generic Sorted insertions and 5,402 result-theorem
  insertions. Separate lookups of another producer's snapshot remain valid.

### Assessment

- Agent proposal. Give the existing work interner responsibility for the
  lookup and any subsequent insertion. Its exact key and resolved alias
  index serve distinct lookups. Snapshot priority must remain observable
  when the producer later accepts construction evidence.
- Agent decision in `3fb60243`. Share insertion with the ordinary work
  factory. Between the exact miss and insertion, the structure reader only
  inspects the producer and published results. The stack holds the hash and
  the original key until the owner's interner copies the pointers.

### Plan

- [x] In `synthesis_work.c`, reuse the work interner's first lookup and key
  hash when the caller needs insertion after a miss. In `synthesis.c`, keep
  the priority of an existing request, a checked result, and published Core
  before creating work. Verify the intervening reads cannot publish a matching
  request. Keep lookup state independent of bucket addresses and call the
  existing start or enqueue path after insertion.
- [x] Count one exact lookup per creation miss. Verify repeated handle
  identity, unchanged published Core pointers, snapshot priority before and
  after producer completion, and resolution through transparent aliases.
  Exercise the symbolic-effect and 1,024-alias synthesis cases.
- [x] Run the common gate in problem 5 and record lookup counts and the net
  source change.

## 3. Resolve completed output forwarding in one pass

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Plan reductions that preserve
  computation behavior and performance. The preceding discussion also calls
  for demand-driven work and reuse of Core from its first owner.

### Objective (Code)

- At the baseline, one status call on a completed ordinary forwarding chain
  rereads suffixes after the typed-query probe. The audit counted 8,384 output
  reads over 128 links. The production proof probes observed a maximum of
  three links per typed-query walk.
  [Pending probe and wait](../src/compiler/synthesis_work.c#L20)
  [Job status and result](../src/compiler/synthesis_work.c#L459)

### Assessment

- Agent proposal. After problems 1 and 2, share terminal selection among
  status, result and wait wherever their eligibility rules match. Use the
  current checked-or-pending representation. The source owner still carries
  lexical identity and archive references. Terminal selection can be shared
  while each operation retains its budget, error and scheduling semantics.
- Agent decision in `ff95cb8a`. The existing work class carries a kind so
  the shared walker can inspect either owner directly. It follows completed
  outputs without allocating an adapter or changing the original handle.
  Observation reads published state. Await and budgeted advance perform
  computation only when the caller asks for it. This preserves the demand-driven
  model for checking ahead of execution and for runtime computation.
  [Pending owner resolution](../src/compiler/pending.c#L14)

### Plan

- [x] Replace repeated traversal across `pg_synthesis_pending_status`,
  `pg_synthesis_status` and the result/wait paths in `synthesis_work.c` with
  a shared walk where their rules permit. Keep each hop's forwarding and
  ownership checks, the distinction between job failure and typed-query
  unsupported status, and the prepared-module behavior. During wait, establish
  the same subscription or advance the same query as before. Status
  observation performs no work execution or source-owner mutation.
- [x] Compare terminal status and receipt identity at depths 0, 4, 16, 64 and
  128 with ordinary and typed endpoints. Require one output read per link in
  the counted chain. The deepest case also checks ordinary-waiter wake order
  and a one-step typed advance. Verify zero budget, chunked Solve, effect
  interruption, and interrupted image save and resume.
- [x] Run the common gate in problem 5. Record forwarding counts and code-size
  change. Retain the consolidation only if the shared walk keeps endpoint
  rules clear and removes forwarding code.

## 4. Consolidate duplicated scope snapshot reference decoding

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Plan code-size reductions
  that preserve functionality and performance.

### Objective (Code)

- The scope-visit and scope-shadow readers both decode nullable roots and
  backward links and check record usage. Their record payloads have separate
  semantics. These readers are outside the default `pointer-check` link.
  [Visit reader](../src/compiler/identity_io.c#L229)
  [Shadow reader](../src/compiler/identity_io.c#L329)
- Fresh isolated baseline and candidate codec builds saved the same 1,310,898
  bytes for a 32,768-record visit chain and the matching shadow chain. Both
  builds read the other's checkpoint and verified shared roots and links.
- Fresh paired runs with `d01a58f0`, 72 per variant on CPU 21, measured an
  11.15% reduction in median paired load wall time and an 11.63% reduction in
  child CPU time. Baseline and candidate wall medians were 6.56 ms and
  5.83 ms. Save time moved by +0.20% against +0.63% in the repeated baseline
  comparison. Median peak RSS was 12,576 KiB for both variants.

### Assessment

- Agent proposal. Treat this as an independent, lower-priority size change.
  Share the wire ID validation and keep payload decoding with each reader.
- Agent decision in `559cefb4`. Use one header reader and link check for both
  record types. Share writing of nullable link IDs. The readers keep their
  typed arrays and distinct payload checks.
- The first implementation's scope checkpoint reads regressed by 1.38% in
  a 144-pair comparison. In `d01a58f0`, the smaller shared check leaves usage
  marking with the typed arrays. Decoding each little-endian wire integer in
  one expression lets the compiler eliminate the byte loop. The same wire
  API and truncation behavior apply to all checkpoint readers.

### Plan

- [x] Consolidate the common nullable-root, backward-link and usage checks
  into the existing codec. Read into the existing typed arrays and retain
  checkpoint record order, limits and cleanup on partial failure.
- [x] Compare exact checkpoint bytes and compatibility in both directions.
  Check truncation, bounds, forward references and unreferenced records.
  Run `check-identity-io`, `check-eval-io`, `check-head-delivery` and paired
  snapshot save/load measurements. Record the net C and header reduction.

## 5. Verify behavior, performance and source size after each increment

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Preserve functionality and
  performance completely while reducing code. The current request is for the
  implementation plan.
- 2026-12-13, preceding refactor discussion, English paraphrase. Stage, commit
  and push verified compiler changes in small increments.

### Objective (Code)

- The audit's O2 baseline passed the source round-trip, Generic Sorted,
  QuickSort result, execution and synthesis gates. Tracked C and headers
  total 46,028 lines. The two proof wall-time medians are 1.847 s and 1.566 s.
  The corresponding Solve counts are 601,635 and 1,034,882. These timings
  are a reference from one machine.
- Fresh strict O2 `make check`, `check-generic-sorted`, `check-execution`,
  `check-head-delivery`, `check-local-strong-sorted`, handler, prepared-module
  and image-origin gates pass for `d01a58f0`. Both proofs give byte-identical
  completed images in both save modes. Each build reloads the other's images
  and extracts identical source. Images stopped at budgets 0 and 100 match
  and resume successfully.
- The final proofs complete in 601,643 and 1,034,894 Solve steps. Synchronous
  reads leave typed requests untouched. A later asynchronous demand can
  consume one dispatch to complete its own request.
- Tests add separate controls for borrowing, bounded observation, scheduling
  order, invalid checkpoint references and truncated wire integers.
- The final implementation adds 246 C lines and removes 251. Headers add
  19 lines and remove 22. The combined count is 46,020, down eight from the
  audited baseline. Test sources add 188 lines and remove 67.
- Fresh timings compare `d01a58f0` with `ccfd3a72` using uninstrumented O2
  builds, one CPU per workload, warmup and alternating fresh processes. The
  two proofs and main image operations use eight pairs. The execution suite
  uses 36 pairs after a shorter run showed a possible increase. Peak RSS is
  in KiB. Wall and CPU percentages are medians of paired changes.

| Workload | Baseline wall range | Candidate wall range | Wall change | CPU change | Median peak RSS before / after |
| --- | ---: | ---: | ---: | ---: | ---: |
| Generic Sorted | 1.319–1.459 s | 1.304–1.475 s | -0.85% | -0.85% | 197,724 / 197,606 |
| QuickSort result theorem | 1.090–1.215 s | 1.090–1.161 s | +0.19% | +0.19% | 156,720 / 156,300 |
| Execution suite | 47.3–66.5 ms | 47.5–64.5 ms | +1.13% | +1.95% | 12,944 / 12,944 |
| Save inputs | 1.924–2.040 s | 1.849–2.058 s | +0.99% | +0.96% | 198,762 / 198,630 |
| Load inputs | 1.259–1.324 s | 1.248–1.326 s | -1.80% | -1.80% | 198,308 / 198,336 |
| Save materialized | 2.242–2.301 s | 2.231–2.301 s | -1.00% | -0.77% | 224,038 / 223,868 |
| Load materialized | 2.017–2.075 s | 1.994–2.060 s | -0.48% | -0.47% | 237,572 / 237,478 |

- The repeated execution test was slower in 19 of 36 pairs, with strongly
  overlapping ranges. The repeated baseline comparison was slower in 18 of
  36 pairs. Positive shifts in the main table remain within the observed
  run variation. Scope checkpoint load improved in the focused test above.
- An exploratory `check-acceptance` run on the superseded callback version
  was stopped during its derived-provider cases. The final revision ran the
  combined and focused gates listed above.

| Verified increment | Revision | C added / removed | Headers added / removed |
| --- | --- | ---: | ---: |
| Direct classifier read | `7122a573` | 23 / 6 | 0 / 0 |
| Structural request lookup | `3fb60243` | 35 / 22 | 6 / 2 |
| Completed output resolution | `ff95cb8a` | 148 / 190 | 13 / 20 |
| Scope checkpoint validation | `559cefb4` | 38 / 35 | 0 / 0 |
| Checkpoint read throughput | `d01a58f0` | 14 / 10 | 0 / 0 |

### Assessment

- Agent proposal. Start with 1 and 2 in separate increments. Use outcome,
  artifact and performance gates before retaining a change. Record work and
  dispatch counts to explain changes in cost. Use code removed as the size
  metric and record any local increase alongside its effect on duplication.

### Plan

- [x] For each scheduler change, run the `check-source-roundtrip`,
  `check-generic-sorted`, `check-quick-result` and `check-execution` Make
  targets and the full `synthesis_test` from `make check`. Compare theorem
  acceptance, runtime output, rejection and unsupported cases, including
  nominal declaration identity. Compare completed images with `cmp` in both
  `--save-inputs` and `--save-materialized` modes and check exact `--source`
  output and cross-version `--load`. Use small `--steps` budgets to verify
  interruption and resumption. Compare pending images at the same published
  definition and module frontier if a dispatch count changes.
- [x] Measure clean, uninstrumented parent and candidate builds with the same
  flags, providers, fixtures and CPU. Warm each first and alternate at least
  six paired fresh process runs per workload. Record wall and child CPU time,
  peak RSS, and spread for both proofs, execution, save and load. Measure
  counters in separate builds. Use repeated baseline pairs to establish local
  variance. Investigate any repeatable increase and rerun inconclusive pairs.
  Reuse the fixtures and provider assembly from the existing gates.
  [Generic Sorted](../tests/generic_sorted.sh)
  [QuickSort result](../tests/quick_result.sh)
  [Source round trip](../tests/source_roundtrip.py)
- [x] Record each commit tested, verification outcomes, C and header lines
  added and deleted, and disposition in this plan. Keep each verified
  increment in a separate commit. Run the combined `make check` and focused gates
  against `ccfd3a72` after the individual increments. Completion requires
  a net reduction in the retained implementation, matching behavior and
  artifacts, and no reproducible performance regression in the paired runs.
- Publish the verified commit sequence on `main` and verify the remote ref.
