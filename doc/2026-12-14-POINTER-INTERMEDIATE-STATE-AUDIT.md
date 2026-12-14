# Pointer Compiler Intermediate State Audit

## Problem List

1. P1. Find intermediate data and requests that can share an existing owner.
2. P2. Establish behavior and performance checks for each candidate.

## P1. Find intermediate data and requests that can share an existing owner

### Subjective (User)

- 2026-12-14, current chat, English paraphrase: the compiler still has too
  many lines. Investigate removal of intermediate data structures and record
  verified findings in `doc/` before implementation. Preserve functionality
  and performance.
- 2026-12-13, preceding discussion, English paraphrase: the process that
  first obtains Core exposes its pointer to consumers.

### Objective (Code)

- Baseline `ccfd3a72c042090f57335a8ae011afffb80a6e89`. The compiler source
  and tests match that revision. The tracked compiler files contain 46,028
  lines, with 40,053 C lines and 5,975 header lines. The count includes
  comments and blanks and excludes tests, prototypes, archives and build
  files. The prior
  [size audit](2026-12-13-POINTER-VS-IR-REWRITE-SIZE-AUDIT.md) explains the
  difference from IR Rewrite. This audit follows intermediate ownership in
  the current Pointer compiler.

#### Finding 1. A checked classifier can still allocate a query

`pg_prove_classifier` always asks for `TYPED_CLASSIFIER`. Its step first
looks for `subject->type`, then tries the type's structural proof. Occurrence
interning already requires `type->context == subject->context` and
`type->core == subject->classifier` when `type` is present. If the type has
an owned receipt, the structural proof call returns that exact first receipt.
The synchronous caller can obtain it through the occurrence. Missing receipts,
universe formation, open declarations and mapped inputs have their own checking
or reconstruction paths. The request interface also serves callers that
suspend. [Classifier query](../src/compiler/evidence.c#L5770)
[Synchronous call](../src/compiler/evidence.c#L5825)
[Occurrence invariant](../src/compiler/typing.c#L224)

#### Finding 2. A structural request miss searches the same key twice

`pg_synthesis_structure_input` looks up `(role, checked, pending)` before
reading the producer result. This preserves the existing structural snapshot
when a producer later acquires checked evidence. When there is no snapshot,
checked result or published Core, the final `pg_synthesis_work_request`
looks up the same key a second time before creating the request. The current
interner can expose the outcome of the first lookup to a single creation
path. Both phases refer to the same request identity.
[Structural lookup](../src/compiler/synthesis.c#L1158)
[Work lookup and request](../src/compiler/synthesis_work.c#L237)

#### Finding 3. Status and result queries repeatedly follow a completed output

`pg_synthesis_pending_status` first follows `pg_pending_query`. For an
ordinary job, `job_query` probes the output chain for a typed query. When
the endpoint is another ordinary job, `pg_synthesis_status` follows the
output again and invokes `pg_synthesis_pending_status` on each suffix. The
result and wait paths also have separate forwarding loops or recursion. A
counted probe through completed ordinary aliases, with an ordinary `DONE`
job at the endpoint, produced the following output reads for one status call.

| Completed alias links | Output reads |
| ---: | ---: |
| 4 | 14 |
| 16 | 152 |
| 64 | 2,144 |
| 128 | 8,384 |

The measured shape is `n(n + 3) / 2`. The production proof probes reached
only three forwarding links in a single `job_query` walk. This establishes
a growth problem on long chains and supplies a regression case. The current
proofs provide a separate measure of how often links are visited.
[Typed-query probing](../src/compiler/synthesis_work.c#L20)
[Pending status and wait](../src/compiler/synthesis_work.c#L93)
[Job status and result](../src/compiler/synthesis_work.c#L459)

#### Finding 4. Two snapshot readers duplicate reference decoding

The scope-visit and scope-shadow readers each decode a nullable root ID
array and backward links, allocate a byte array to mark used IDs, and reject
unreferenced records. The downstream payload is different. Visits restore a
term and a shadow. Shadows restore a binder and a parent. These readers are
used by the identity/evaluator snapshot tests, outside the default
`pointer-check` link. [Visit reader](../src/compiler/identity_io.c#L229)
[Shadow reader](../src/compiler/identity_io.c#L329)
[Snapshot test build](../src/compiler/Makefile#L175)

#### Production-workload observations

The same completed sources and providers were checked using a scratch build
with counters. The counters observe current allocation, lookup and projection
paths. The timing reference uses an uninstrumented build of the same revision.

| Observed event | Generic Sorted | QuickSort result theorem |
| --- | ---: | ---: |
| Synchronous classifier calls | 15,578 | 6,593 |
| New typed queries from those calls | 1,394 | 1,052 |
| Calls with an existing type occurrence and owned receipt | 3,059 | 1,963 |
| New typed queries in that ready subset | 976 | 775 |
| Structural request pre-lookups | 68,376 | 75,599 |
| Existing structural requests found | 49,082 | 66,962 |
| Shape misses followed by a second exact-key lookup in the factory | 8,469 | 5,405 |
| Output links traversed in typed-query probing | 48,259 | 31,688 |
| Occurrences with a retained `type` edge | 9,254 / 422,780 | 6,379 / 119,035 |

The ready-subset query count bounds the immediate opportunities in the
observed runs. A later asynchronous consumer may still request a handle for
the same formation. The output-link count includes necessary traversals.

### Assessment

- Agent proposal. Start with findings 1 and 2. In finding 1, share one
  ready-receipt check with the existing classifier step and give a synchronous
  reader the existing receipt before allocating a query. In finding 2, make
  the existing work interner perform the lookup and reuse its key hash on the
  creation path. Preserve snapshot priority and the resolved alias index.
  Count net C and header lines as well as allocations; a per-caller fast path
  adds maintenance cost if several callers reimplement the same check.
- Agent proposal. For finding 3, collapse completed forwarding links once
  per operation using the existing checked-or-pending input. Share the
  terminal selection among status, wait and result, with each caller's error
  and budget behavior. A completed source owner still carries its lexical
  identity and archive role. Reduction in forwarding code depends on
  preserving that owner while removing repeated resolution.
- Agent proposal. Finding 4 is a bounded code-size change. Share the ID and
  backward-link checks and write into the existing typed arrays as records
  are read. The two wire headers and payload checks retain their roles. The
  local duplicate loops give scope for a small change. The whole codec is
  part of the supported snapshot behavior.
- Defer merging `Occurrence` with `Evidence`, or removing the occurrence's
  raw `classifier` field. The receipt is the authority for checking. Most
  occurrences in both measured runs lack a retained `type` edge, so a field
  removal would require a second representation or more lookups on a hot
  path. Similarly the 16-byte structural view simply returns a borrowed
  pointer or work handle by value. The measured repeated lookups and durable
  query allocations are the relevant costs.

### Plan

- [x] Identify exact producers, consumers, lifetimes and representation costs.
- Record implementation increments and their comparisons in the
  [intermediate-state refactor plan](2026-12-14-POINTER-INTERMEDIATE-STATE-REFACTOR-PLAN.md).

## P2. Establish behavior and performance checks for each candidate

### Subjective (User)

- 2026-12-14, current chat, English paraphrase: verify the proposed directions
  against current behavior and performance before changing the compiler.

### Objective (Code)

- Fresh strict O2 builds of the baseline pass `check-source-roundtrip`,
  `check-generic-sorted`, `check-quick-result`, `check-execution` and
  `synthesis_test`. The counted alias probe also completed the existing
  synthesis suite. Generic Sorted completes in 601,635 Solve steps and the
  QuickSort result theorem in 1,034,882. These are baseline results.
- The measurement copies use a Git archive of `ccfd3a72` under
  `build/analysis/intermediate-state/`. The proof fixtures and providers match
  the Makefile gates. Structural counters are placed at the first lookup
  and the fallback factory. The classifier counters measure typed-query
  table growth around the synchronous request and inspect its retained type
  receipt. The alias-depth probe uses the normal work factory and a counted
  output callback. Those counts and the host layout sizes are independent
  of the uninstrumented wall, CPU and peak RSS samples.
- Six uninstrumented O2 process runs per theorem followed a warmup on CPU
  21. Wall time was measured around each child process. CPU time and peak
  RSS came from `wait4` for that child.

| Current workload | Median wall | Wall range | Median child CPU | Median peak RSS |
| --- | ---: | ---: | ---: | ---: |
| Generic Sorted | 1.847 s | 1.840–1.856 s | 1.846 s | 197,722 KiB |
| QuickSort result theorem | 1.566 s | 1.557–1.571 s | 1.565 s | 156,786 KiB |

- Instrumented and uninstrumented Generic Sorted runs produced identical
  images in both modes. The uninstrumented reader extracted the original
  source and successfully checked each image. The table reports one smoke
  run per operation. Collect paired samples as part of a codec or scheduler
  change.

| Save profile | Bytes | Check and save wall | Load and check wall | Load steps |
| --- | ---: | ---: | ---: | ---: |
| `--save-inputs` | 1,404,236 | 1.854 s | 1.863 s | 601,702 |
| `--save-materialized` | 14,809,344 | 2.240 s | 2.022 s | 602,386 |

### Assessment

- Compare the same revision, build flags, provider, CPU and fixtures for each
  increment. Run both variants in alternating order, measure wall time,
  child CPU time and peak RSS, and report the run spread. Include ordinary
  source checking, both save modes, restore, and QuickSort proof and runtime
  outcomes. A consistent regression or new allocation on the targeted ready
  path is a reason to revise the change. A smaller scheduler step count can
  follow from removing a dispatch. The accepted theorem and generated output
  provide independent checks.
- A behavior-preserving change keeps byte equality for completed `.a` files,
  recovers identical `.p`, consumes existing images and round-trips new images.
  Verify rejection and unsupported results as well as success, including
  distinct nominal declarations, selected universe bounds, and unfinished
  imports. When dispatch counts change, compare pending images at the same
  logical frontier and verify that both resume correctly. Test budget zero
  and small chunks separately.

### Plan

- [x] Recheck the current baseline and specify acceptance criteria for each
  proposed deletion.

| Candidate | Required focused control in addition to the shared baseline |
| --- | --- |
| Ready classifier receipt | No typed-query growth for synchronous reads of the exact admitted type. Preserve rejection on a foreign or wrong context and formation for mapped, selected and imported occurrences. Use Core and typed-structure tests. |
| Single shape-key lookup | One lookup on a creation miss, stable repeated pending handles, and immutable earlier snapshots after acceptance. Use `synthesis_test` cases for symbolic effects and the 1,024 transparent aliases. |
| Completed output resolution | Linear reads across the tested depths and the same terminal status, receipt and wake order for ordinary and typed endpoints, including failed and pending endpoints. Use owner, module, prepared-module and image/resume controls. |
| Shared snapshot ID decoding | Exact checkpoint bytes and identical limits, truncation, reachability and forward-link rejection. Run `check-identity-io` and `check-head-delivery`. Those codecs have their own timed save/load workload. |
