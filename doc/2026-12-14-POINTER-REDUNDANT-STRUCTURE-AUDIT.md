# Pointer Compiler Redundant Structure Audit

## Problem List

1. Eliminate the second syntax dependency graph during source-image loading.
2. Share the traversal link and completed-order link in the generic DAG collector.
3. Measure evaluator state on already-completed normalization entries.

Baseline `a287a05b492ace4cb59377468015014535f54920`. The tracked compiler and
tests match that revision. The compiler has 46,020 C and header lines. The
[preceding implementation](2026-12-14-POINTER-INTERMEDIATE-STATE-REFACTOR-PLAN.md)
provides the behavioral and performance starting point. The first two
candidates were tested as independent O2 scratch variants.

## 1. Eliminate the second syntax dependency graph during source-image loading

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Look for further unnecessary
  data structures and redundant code in the Pointer compiler. Verify the
  opportunities before removing them to make the code easier to maintain.
- 2026-12-14, preceding refactor, English paraphrase. Preserve functionality
  and performance and reuse the state owned by the computation that produces it.
- 2026-12-15, current chat, English paraphrase. Write an implementation plan
  for removing the syntax validation DAG.

### Objective (Code)

- `pg_syntax_read` resolves every reference against earlier wire rows. This
  establishes an acyclic construction order. The `.a` reader then calls
  `pg_syntax_validate`, which builds a temporary pointer-keyed graph of the
  selected syntax before checking its local shape. Shape validation still
  matters, including selector syntax and required annotation structure.
  [Syntax decoding](../src/compiler/syntax_io.c#L205)
  [Standalone validation](../src/compiler/syntax_io.c#L131)
  [Source loading](../src/compiler/source_io.c#L1107)
- Both Generic Sorted images contain 12,177 selected syntax rows and both
  QuickSort result images contain 8,090. The current collector allocates one
  64-byte record per reachable node on this host. The source image writer
  selects all these rows. The additional syntax-validation graph therefore
  accounts for 779,328 and 517,760 bytes of record storage respectively,
  plus its hash buckets and arena bookkeeping. These totals describe a
  temporary allocation, separate from process peak RSS.
- A scratch checked decoder reused the existing row table. A row with an
  invalid shape or invalid child stayed unavailable to later rows. An invalid
  row rejected an image if it was selected or reached from a selected row.
  The baseline and variant agreed on hand-built bad atoms, bad child and
  annotation references, unreachable invalid rows, and forward references.
  The source and syntax suites passed. The independent candidate added 19
  C and header lines while preserving the raw decode and in-memory validation
  entry points.
- The syntax-heavy fixture with 10,000 assignments loaded at budget zero
  in a median 7.72 ms versus 9.54 ms. The median paired improvement was 19.09%.
  The materialized Generic Sorted image loaded at budget zero in 168.25 ms
  versus 170.47 ms, a 1.25% median paired improvement. This measures reading
  and restoring the image before advancing Solve.

### Assessment

- Agent proposal. Use the checked decoder at the `.a` boundary. Preserve the
  rule that selected syntax and its dependencies must have valid shape.
  Checking every wire row as a root would change the current acceptance of
  unused invalid rows. Preserve the standalone validator for pointer graphs
  constructed outside the checked decoder. The candidate eliminates an entire
  temporary collector and a second pointer traversal on the source-load path.

### Plan

- [x] Qualify reachable and unreachable malformed syntax and check source
  extraction, image reload and resave in isolation.
- The [implementation plan](2026-12-15-SYNTAX-VALIDATION-DAG-REMOVAL-PLAN.md)
  tracks production adoption and its verification gates.

## 2. Share the traversal link and completed-order link in the generic DAG collector

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Verify removable intermediate
  state and keep compilation behavior and speed.
- 2026-12-16, current chat, English paraphrase. Write the implementation plan
  for the next refactor.

### Objective (Code)

- The collector's private record stores an active flag and a parent link for
  the DFS. A completed record needs its postorder link, its ID and the original
  key. Before completion the postorder link is unused. While traversal is
  live, an existing record without an ID is already on the current path.
  The checked uses of the exposed `next` link iterate the completed list.
  [Collector](../src/compiler/dag.c#L5)
  [Budget and lookup contract](../src/compiler/dag.h#L33)
- A scratch collector used the same link for the parent while pending and
  the next published record after completion. It used the existing ID and
  prior index membership to detect back edges. Record size fell from 64 to
  48 bytes with 16-byte arena alignment. The 200,000-node chain retained
  exactly the same postorder and saved 3,200,000 bytes of record space. The
  scratch change added two lines in `dag.c`.
- The chain probe included construction and a complete traversal with a
  repeated child at each internal node. Its median wall time fell from
  76.19 ms to 69.26 ms, and peak RSS from 17,274 to 14,256 KiB. The median
  paired wall and CPU changes were -8.99% and -9.01%. The large Generic
  Sorted image's load time remained within its run spread.
- The Core tests and a dedicated chain probe passed repeated roots, shared
  children, split and zero budgets, postorder IDs, and resumed cycle rejection.

### Assessment

- Agent proposal. Treat this as an independent collector change. The link
  invariant concerns a record's private pending phase and its completed-list
  phase. Clarify which phase allows consumers to follow the public link
  before adoption. Preserve the original root identity while a traversal
  is suspended and keep pointer aliases within the existing projection rules.

### Plan

- [x] Verify that the two fields can be removed and measure the record size.
- The [implementation plan](2026-12-16-DAG-TRAVERSAL-STATE-REFACTOR-PLAN.md)
  tracks production adoption and its verification gates.

## 3. Measure evaluator state on already-completed normalization entries

### Subjective (User)

- 2026-12-14, current chat, English paraphrase. Verify further opportunities
  to remove duplicate state while retaining performance and features.

### Objective (Code)

- Materializing a WHNF can publish a separate zero-step result for the target
  under the exact same policy. On a missing target key, the regular factory
  allocates and initializes a full `pg_whnf_job`. The publisher immediately
  destroys its evaluation and materialization state and installs the
  reflexive receipt. The record still includes the embedded fields. A
  preexisting target request may have live work and already charged steps.
  [Request and publication](../src/compiler/eval.c#L792)
  [Job layout](../src/compiler/eval_internal.h#L85)
- Fresh counters at the baseline measured 567 such creations out of 4,279
  WHNF records for Generic Sorted and 647 out of 3,744 for the QuickSort
  result theorem. In these runs, every promoted target was newly created by
  publication. A record is 336 bytes on this host, including 136 bytes of
  evaluator fields and 136 bytes of materialization fields. The immediately
  unused embedded fields alone amount to 154,224 and 175,984 bytes in the
  two runs. Those are layout totals before a replacement design, separate
  from possible RSS savings. Both proof runs made zero NF requests.

### Assessment

- Agent proposal. Preserve the exact `(input, policy)` key and the reflexive
  receipt. Separate the persistent answer and identity from in-flight work
  before shrinking the completed representation. Start with
  targets whose first request comes from publication. Existing pending
  targets need their original handle, charged steps and cleanup. A separate
  progress allocation for every demanded job may offset the savings.
  [Existing WHNF controls](../tests/core.c#L5117)
  [Pending checkpoint controls](../tests/identity_io.c#L2260)

### Plan

- [x] Verify the allocation path, frequency and size on both proofs.
- [ ] Prototype the smaller lifetime boundary. Verify pointer stability,
  zero-step reuse of already-published targets, pending transport, policy
  isolation, error and cancellation cleanup. Measure fresh job creation,
  arena bytes, peak RSS and both proof runtimes before any promotion.

## Shared verification

- Both independent candidates completed Generic Sorted in 601,643 Solve
  steps and the QuickSort result theorem in 1,034,894, matching the baseline.
  Each produced byte-identical images in `--save-inputs` and
  `--save-materialized` modes. Each extracted the exact original source and
  cross-loaded with the baseline. The source round-trip regression also
  covered multiple roots, nominal origins, tampered source views and legacy
  images. The wide synthetic image's zero-budget resave was byte-identical.
- Benchmarks used GCC with C11, `-Wall -Wextra -Werror -O2`, sequential child
  processes pinned to CPU 21, one warmup per variant and rotating execution
  order. There were 14 paired runs for the chain and wide image, 12 for the
  Generic Sorted image, and eight per full theorem. Full theorem wall time
  changed by -0.37% and +0.85% in the syntax variant and by -0.44% and
  +0.31% in the DAG variant. These small differences overlapped the baseline
  run ranges. The two changes were measured separately, so their deltas
  describe each candidate in isolation.
- The checked syntax reader is the first candidate by scope and verified
  removal of an entire scratch graph. The generic DAG change is smaller in
  code and affects more consumers. The normalization owner is a measured
  allocation opportunity with a design and performance test still open.
