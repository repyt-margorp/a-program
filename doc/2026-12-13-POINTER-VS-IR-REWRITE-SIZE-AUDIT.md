# Pointer Compiler and IR Rewrite Size Audit

## Problem List

1. P1. Account for the compiler size difference by responsibility.
2. P2. Distinguish implemented capabilities, representation costs and duplicated work.
3. P3. Identify jobs that rebuild structure available from an existing term.

## P1. Account for the compiler size difference by responsibility

### Subjective (User)

- 2026-12-13, current chat, English paraphrase: investigate why the Pointer
  compiler remains much larger than IR Rewrite and record the analysis under
  `doc/`.
- 2026-12-13, follow-up in current chat, English paraphrase: IR Rewrite was
  too slow for practical use, and the Pointer compiler is difficult to
  maintain at its current size.

### Objective (Code)

- Measured at `7c5f4434fb946fe2f01f5942bb35943494b4a7f0`. Pointer is
  `src/compiler/`. IR Rewrite is the [December 12 archive](../archive/2026-12-12-before-pointer-roundtrip/ARCHIVE.md)
  recorded by `64167383`. Both source trees match that audit revision.
- The count includes physical lines in tracked `.c` and `.h` files, including
  comments and blanks. It excludes nested tests, `.p` files, build files and
  prototypes. Pointer has **45,979 lines** in 121 files, and IR Rewrite has
  **21,310 lines** in 143 files. The gap is **24,669 lines** (2.16× total size).
  Pointer has 40,010 C lines and 5,969 header lines. IR Rewrite has 18,912 C
  lines and 2,398 header lines.

| Responsibility | Pointer | IR Rewrite | Difference | Share of the gap |
| --- | ---: | ---: | ---: | ---: |
| Elaboration and source Solve | 14,631 | 8,589 | +6,042 | 24.5% |
| Typed checking and proof | 13,111 | 3,325 | +9,786 | 39.7% |
| Core and semantic execution | 8,000 | 5,850 | +2,150 | 8.7% |
| Persistence and source recovery | 8,466 | 2,747 | +5,719 | 23.2% |
| Reader and command programs | 1,771 | 799 | +972 | 3.9% |
| **Total** | **45,979** | **21,310** | **+24,669** | **100.0%** |

- The table assigns each file to its primary responsibility. For example,
  Pointer's typed group includes `function_graph*`. IR Rewrite's
  `elaboration_graph*` belongs to elaboration. Read the two checking rows
  together when comparing this functionality. The grouping rules are below.
- The default Makefile commands link 58 distinct C files totaling 36,610
  lines into `pointer-check`, and 80 totaling 18,912 into the four archived
  commands taken together. This C-only count comes from the union of source
  operands in `make -nB` for each implementation. The default build still has
  a 17,698-line C gap.
- The October Pointer archive already had 45,839 lines on the same basis.
  The restored compiler at `64167383` had 46,033. The two subsequent refactors
  reduced that by 54 lines. The current tree is 140 lines larger than the old
  Pointer compiler. Most of the difference was already present before the
  source round-trip work. [Restoration record](2026-12-12-POINTER-SOURCE-ROUNDTRIP-PLAN.md)

### Assessment

- **Checking accounts for 64.2% of the gap.** The two implementations both
  intern a Lambda/Application/Reference Core addressed by pointers. The large
  divergence is above Core, in the representation of checked terms, retained
  proof premises, and unfinished checking requests. In Pointer, `evidence.c`
  and `synthesis.c` alone hold 11,020 C lines, about 24% of all C and header
  lines. Each combines responsibilities that change for different reasons.
  [Pointer constructors](../src/compiler/graph.c#L444),
  [IR Rewrite constructors](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/core.c#L235)
- **Persistence accounts for 23.2% of the gap.** Of its 5,719 additional
  lines, 3,310 are the five evaluator, computation and identity snapshot
  modules and their headers. Those implementations are exercised by codec
  and replay tests outside default `pointer-check`. Pointer's default-build
  persistence group still has 5,156 lines, 2,409 above the entire IR Rewrite
  persistence group. The snapshot and ordinary source paths both contribute
  to maintenance cost.

### Plan

- [x] Count both implementations on the same basis and account for the full
  difference by responsibility.

## P2. Distinguish implemented capabilities, representation costs and duplicated work

### Subjective (User)

- 2026-12-13, current chat and preceding refactor discussion, English
  paraphrase: explain the concrete reasons for the size difference. Consolidate
  equivalent components incrementally while preserving performance.
- 2026-12-13, follow-up in current chat, English paraphrase: keep the practical
  Pointer compiler as the basis for maintainability work.

### Objective (Code)

#### A type rule passes through more representations in Pointer

1. **Pointer** keeps a source producer keyed by its exact inputs, a typed
   occurrence with its context, classifier, operands and origin or scope
   map, and a checked `pg_evidence` receipt. A receipt can borrow premises
   through the occurrence and retain an explicit selection when a different
   receipt is required. Typed queries demand individual inputs, bodies and
   classifier formations and keep their pending traversal. All of these
   use the interned Core terms. They carry different information about the
   same construction. [Occurrences](../src/compiler/typing.h#L38),
   [Receipt admission](../src/compiler/evidence.c#L425),
   [Typed query owner](../src/compiler/typed_query.c#L59)
2. **IR Rewrite** builds a proposed sequent and a certificate as Core
   terms. Its Native verifier prepares the certificate's premise graph and
   applies registered checking rules to an indexed list of results. Rules can
   return a sequent immediately or request further computation as a term.
   The common Compute driver traverses and reconstructs an enclosing term
   around each contraction. [Compiler request](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/compile.c#L215),
   [Rule contract](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/verify.h#L26),
   [Premise preparation](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/verify.c#L416),
   [Compute step](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/compute.c#L64)
3. **Example, application.** In Pointer, synthesis selects context and
   argument producers. The structural query can inspect the pending
   application and its codomain to drive effect equations. The ordinary rule
   then constructs a typed occurrence and admits evidence. Reading a retained
   occurrence checks it through the same application rule with the expected
   allocation. In IR Rewrite, the Pi verifier receives the two checked
   premises, substitutes into the codomain and returns a sequent plus a
   conversion computation. The two systems both elaborate and check
   application. Pointer has additional live interfaces between the same
   stages. [Pointer synthesis](../src/compiler/synthesis_function.c#L573),
   [Pointer projection](../src/compiler/synthesis_structure.c#L168),
   [Pointer application rule](../src/compiler/evidence.c#L4483),
   [IR Rewrite application rule](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/pi_verify.c#L74)

#### Demand, language coverage and persistence each have a separate cost

- Source Solve uses a ready queue, subscription edges, and interned requests
  keyed by role and arguments. Typed queries intern their own requests and
  retain a stack of unfinished dependencies. This introduces two owners for
  request allocation and lookup and an adapter for waiting on typed work.
  It also gives callers stable request identity and avoids re-entering an
  already selected dependency from its source root. [Source requests](../src/compiler/synthesis_work.c#L188),
  [Source dispatch](../src/compiler/synthesis_work.c#L444),
  [Typed dispatch](../src/compiler/typed_query.c#L114)
- Three exact subtotals help size these interfaces. The scheduler and typed
  query modules (`synthesis_work`, `typed_query`, `pending`, `subscription`)
  occupy 956 lines. The typed occurrence and receipt owner modules (`typing`
  and `evidence*`) occupy 9,043 lines including rule implementations.
  The derivation bridges (`derivation`, `synthesis_derivation`, `derivation_io`)
  occupy 1,663 lines. These subsets are already counted in the main table.
- In `synthesis.c`, the region from `case_field_scope` through `match_step`
  spans 1,715 lines. It handles constructor field bindings, inferred and
  explicit motives, effect contributions, index refinement and induction
  branches. IR Rewrite also has Match, indexed refinement, induction and
  function graphs. The extra Pointer code includes the suspended requests
  and their adapters for typed contexts. The module sizes account for the
  implementation cost of each snapshot. Feature parity would require checking
  the supported cases individually.
  [Pointer Match region](../src/compiler/synthesis.c#L2933),
  [IR Rewrite Match](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/elaboration_match.c#L114)
- Pointer's default CLI has a checked `--run` entry for effectful programs
  with host I/O. It uses the existing computation evaluator and explicit
  continuations. IR Rewrite has a shared reduction engine and exercises
  QuickSort execution in its tests. Its archived four commands expose
  compile, Solve, certificate checking and module transport. The runtime row
  includes real capability and implementation differences. [Pointer execution](../src/compiler/execution.c#L48),
  [Archived commands](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/Makefile#L24)
- Pointer's ordinary `.a` writer exports a selected closure of source
  producers, syntax, lexical bindings and nominal declarations. Its reader
  restores those inputs through the usual factories, supports both save
  profiles and keeps materialized occurrences separate from checked evidence.
  The source projection added on restoration verifies the retained text
  against the saved syntax. The archive serializes a smaller set of module
  rows, Core terms, objects and source views, and has its own contraction
  checkpoint path. The 8,466 Pointer persistence lines include 2,412 for the
  source, artifact, retained-image and syntax modules, 2,744 for shared typed
  and Core payload codecs, and 3,310 for the evaluator-state codecs above.
  [Pointer writer](../src/compiler/source_io.c#L912),
  [Pointer restore](../src/compiler/source_io.c#L1036),
  [IR Rewrite artifact](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/artifact.c),
  [IR Rewrite checkpoint](../archive/2026-12-12-before-pointer-roundtrip/src/compiler/checkpoint.c)
- Historical performance evidence gives the reason to retain the current
  engine. The old Pointer compiler completed the original `quick_sorted`
  source in 1.95 s median over six O2 runs and 601,644 Solve steps. The
  December IR Rewrite snapshot independently verified the stored definition
  and its prerequisites, and the authored source assertion was still pending
  at the switch, with a 96-million-transition source checkpoint recorded.
  One historical Native admission interval spent 109.68 of 142.81 seconds
  comparing exact root pairs that it had already seen. The investigation
  also identified repeated demand-path discovery across Core contractions.
  The numbers refer to different phases and counters. This audit uses those
  existing measurements and adds a fresh size and code-path comparison.
  [Historical comparison](2026-12-11-QUICK-SORTED-CERTIFICATE-COMPLETION-PLAN.md),
  [Snapshot status](../archive/2026-12-12-before-pointer-roundtrip/ARCHIVE.md)

### Assessment

- **An expensive place to change a rule is the boundary between layers.**
  Application already has one admission implementation behind both
  `pg_prove_application` and `pg_check_application`. The remaining complexity
  is in how the source, structural query, receipt and artifact select inputs
  around that rule. Preserve context identity, the separation of proposed and
  checked work, and the demand keys. Look for two paths that derive the same
  ordinal, shape or wait condition and give that choice one owner, as the
  structural projection refactor did for function and CBPV queries.
- **Start with observed duplication in cold and narrow code.** Source work
  and typed work both hash the request role and exact operands, compare an
  interned key and align and allocate the owner-private cursor on a miss.
  Isolate the shared allocation or key operation if it can preserve layout
  and avoid extra hot-path callbacks. The queue and typed dependency stack
  implement different scheduling contracts. In the cold identity snapshot
  readers, scope visits and shadows repeat the nullable root ID and backward
  link decode, bounds and reachability checks. These are concrete candidates
  for shared code with unchanged image bytes. [Source interner](../src/compiler/synthesis_work.c#L188),
  [Typed interner](../src/compiler/typed_query.c#L59),
  [Visit reader](../src/compiler/identity_io.c#L229),
  [Shadow reader](../src/compiler/identity_io.c#L329)
- **Measure two outcomes separately.** Extracting a responsibility from
  `synthesis.c` or `evidence.c` can shrink the amount of code a maintainer
  has to read for a change. The source reader/writer trial illustrates this
  outcome. A decrease in total source lines needs shared behavior or a
  deliberately retired capability. The two already published refactors
  reduced 54 lines and held the reference steps and `.a` bytes. They are a
  model for qualifying an increment, with no basis for predicting the same
  24,669-line reduction as the archived compiler's footprint.
  [Refactor verification](2026-12-13-POINTER-COMPILER-REFACTOR-PLAN.md)

### Plan

- [x] Trace corresponding compiler paths and locate concrete overlap. Record
  which reductions can be evaluated without changing the compiler's behavior.
- Use the [active refactor plan](2026-12-13-POINTER-COMPILER-REFACTOR-PLAN.md)
  for implementation work. An individual consolidation should preserve
  Generic Sorted and QuickSort results, Solve step counts, image compatibility
  and paired checking time. Codec changes also need their existing replay and
  invalid-input checks.

## P3. Identify jobs that rebuild structure available from an existing term

### Subjective (User)

- 2026-12-13, follow-up in current chat, English paraphrase: investigate the
  jobs that appear to reconstruct structure already present in Core terms.
  Determine whether those jobs can be removed and give a concrete solution.
- 2026-12-13, follow-up in current chat, English paraphrase: implement the
  removal identified in this audit. Implementation progress is tracked in
  the [active refactor plan](2026-12-13-POINTER-COMPILER-REFACTOR-PLAN.md#p5-remove-requests-that-only-retrieve-available-structure).
- 2026-12-13, follow-up in current chat, English paraphrase: the process that
  first obtains Core should expose its pointer to consumers.

### Objective (Code)

- At `7c5f4434`, the raw `PG_APPLICATION` node contains the function and
  argument pointers and `PG_LAMBDA` contains the binder and body pointers.
  Reading these fields needs no request. The construction functions intern
  exact pointer keys, so revisiting a known construction can repeat a lookup
  while returning the same Core node. [Core fields](../src/compiler/graph.h#L51),
  [Core interner](../src/compiler/graph.c#L411)
- `term_structure_step` in `synthesis.c` waits for a source producer's
  preparation or result and copies the available pointer. In
  `synthesis_structure.c`, the pending application and lambda recipes can
  instead call `pg_application` or `pg_lambda` on their selected inputs.
  The ordinary proof rule later calls the constructor again. The temporary
  recipe is relevant before a Core result exists. Once a producer owns that
  Core, a consumer can read it directly.
  [Source forwarding](../src/compiler/synthesis.c#L4828),
  [Pending lambda and application](../src/compiler/synthesis_structure.c#L104),
  [Ordinary application](../src/compiler/evidence.c#L4483)
- The checked path has a smaller, directly removable case. An ordinary
  application occurrence already stores its two typed operands in the same
  context. Still, `pg_typed_input_request` creates a typed request and
  `typed_input_step` creates an occurrence-input request. For the plain
  case, the inner request selects `operands[index]` and takes a second
  transition to report readiness. `pg_prove_structural_subject` then returns
  the child's existing first receipt. [Typed request](../src/compiler/evidence.c#L1173),
  [Nested work](../src/compiler/evidence.c#L4208),
  [Occurrence input](../src/compiler/typing.c#L989),
  [Receipt lookup](../src/compiler/evidence.c#L651)
- For reindexed and normalized occurrences, selection can involve an
  origin, a scope map, an aligned binder or a typed reduction. A pending
  application classifier can also require substitution of its argument
  into the dependent codomain, and effect inference can need a symbolic
  row before the check has issued evidence. The raw term's children alone
  supply the executable shape. These requests supply the typed meaning of a
  child or an as-yet unavailable classifier.
- Fresh O2 verification in isolated builds of `7c5f4434` and the
  direct-operand trial, now represented by the [direct input branch](../src/compiler/evidence.c#L4231).
  Generic Sorted checks successfully with 10,624 occurrence-input requests
  instead of 10,692. The outer typed query count stays at 64,673. Core terms
  (562,697), typed occurrences (422,780), proof receipts (204,962) and source
  jobs (67,022) agree. The Solve counter changes from 601,644 to 601,635.
  Both save modes produce byte-identical completed `.a` files and recover
  the same source across the two builds. Counts were read from the live
  interners at CLI exit with the same instrumentation in both builds.
- The narrowed trial passes the Core and typed-structure suites, execution,
  Generic Sorted, the QuickSort result theorem and the source round trip.
  Eight interleaved O2 pairs of Generic Sorted on one CPU core give wall
  medians of 1.8417 s for the baseline and 1.8412 s for the trial.

### Assessment

- Agent proposal. Let code needing raw shape read Core at the point of
  use. Let code needing an already checked child read the exact occurrence
  edge and its existing receipt. Start a job when the desired fact still
  needs preparation, substitution, checking or reduction. Existing typed
  edges supply the child identity even when different contexts or
  declarations share executable shape.
- For source synthesis, make the first producer that has the executable
  Core expose that pointer. A forwarding request can then be replaced by
  reading the producer or subscribing to it while it is preparing. Checked
  rules can retain that same Core allocation after validating their inputs.
  A symbolic classifier, its checked formation and proof status still have
  distinct requirements. Check the lifetime of a previously published
  structural snapshot, since current callers can observe it after the
  producer later accepts evidence.
- The direct-application prototype bypasses the inner occurrence request
  when the two typed operands point to the application's two raw children,
  the requested child has exactly the parent's context and the first
  receipt is already present. It keeps the outer public typed query for
  callers that hold a request handle. The first trial applied the bypass
  more broadly and failed a Core test that checks prepared occurrence
  inputs after normalization. The narrower trial keeps that path on the
  existing implementation.
- This increment removes allocations and transitions on the direct path.
  The positive result quantifies 68 fewer inner requests on this proof.
  A reduction in the implementation size needs follow-on consolidation of
  the callers and the forwarding roles. Prefer returning a checked child to
  the caller before it requests a typed query, using the existing exact edge
  and receipt lookup when the caller can consume them immediately. Preserve
  the query path for callers that need a stable pending handle.

### Plan

- [x] Trace the raw and typed structure request paths and identify exactly
  what each path can read from an existing term or occurrence.
- [x] Check a representative case and specify the deletion boundary and
  regression criteria.

## File grouping for the line counts

Use the paths from `git ls-tree -r --name-only <revision> -- <compiler-root>`
at the pinned revision, remove paths under `tests/`, and sum the physical
lines of the `.c` and `.h` blobs. Match paths relative to the compiler root
after stripping the extension. The datatype verifier files match the proof
row before the Core row. This accounts for every counted file once.

| Responsibility | Pointer stems | IR Rewrite stems |
| --- | --- | --- |
| Elaboration and source Solve | `synthesis*`, `pending`, `subscription` | `compile`, `elaboration*`, `elaborator`, `pattern` |
| Typed checking and proof | `evidence*`, `typed_query`, `typing`, `derivation`, `classifier`, `conversion`, `scope`, `effect_inference`, `function_graph*`, `function_witness` | `verify`, `*_verify`, `context_map`, `conversion`, `inferred`, `rewrite`, `generate`, `freshness` |
| Core and semantic execution | `graph`, `graph_internal`, `dag`, `eval`, `eval_internal`, `action`, `identity`, `identity_internal`, `symmetry`, `symmetry_internal`, `dimension`, `iadt`, `computation`, `computation_internal`, `host`, `prelude`, `execution` | `core`, `store`, `memory`, `compute`, `cbpv`, `cbpv_hott`, `hott`, `hott_boundary`, `datatype`, `datatype_*`, `pi`, `pi_family`, `scalar`, `natural`, `runtime`, `dimension`, `stage_symbols` |
| Persistence and source recovery | `*_io`, `artifact/file`, `wire`, `context_payload` | `artifact`, `checkpoint`, `module`, `module_graph`, `module_records`, `source_view`, `source_result`, `file`, `text` |
| Reader and command programs | `main`, `program`, `reader`, `syntax`, `seed` | `main`, `*_main`, `module_cli`, `language`, `declaration` |

The 3,310-line evaluator-state subtotal is `comparison_io`, `computation_io`,
`eval_io`, `identity_io` and `machine_io`, including their matching headers.
The remaining C files outside default `pointer-check` are `function_witness.c`
and `seed.c`, for 3,400 C lines outside the default build in total.
