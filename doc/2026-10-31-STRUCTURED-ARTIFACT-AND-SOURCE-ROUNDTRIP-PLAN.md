# Structured Artifact and Source Round-Trip Plan

## Problem List

1. P1: Preserve the working implementation and identify the verified baseline.
2. P2: Make `.a` the machine graph boundary, independently of human `.p` syntax.
3. P3: Recover names and `::` with a precise source round-trip guarantee.
4. P4: Preserve checked computation and equality without trusting stored claims.
5. P5: Adapt shared owners incrementally, without another evaluator or restart.
6. P6: Preserve Acc/QuickSort/Sorted and finish distinct graph/content work.
7. P7: Define executable delivery gates and an honest review handover.

Date: 2026-10-31. Last design review: 2026-11-23.
The active implementation switched to the [pointer source round-trip plan](2026-12-12-POINTER-SOURCE-ROUNDTRIP-PLAN.md)
on 2026-12-12. This plan records the structured-artifact snapshot.
Code baseline: `main`, `35638830ec6d51fe80b7708349afc3b652f538f8`, plus substantial
local implementation changes. HEAD alone does not identify the tested code.
Status: E0-E4 remain implemented at their recorded qualification pins.
Native81/source113 is integrated; the [current395 input pins](evidence/2026-11-07-recursive-function-graphs/source113-current-verification.json)
describe the baseline before the approved module records refactor in P5
and the directory move in P1. The historical full default O2 process
terminated successfully across
112 targets; [the recovered terminal result](evidence/2026-11-07-recursive-function-graphs/source113-default-o2-qualification.json)
does not claim the explicit full Sorted/content stages or final SAN coverage.
The earlier root/scoped O2/SAN and independent Native81 checks remain historical
qualified results. Paired executable/typed observations, uniform match parameters
and returned-premise-first descriptive lookup remain integrated, with native
guards and schemas/witnesses mandatory.

The exact original prefix through `partition_ordered` is freshly compiled and
independently admitted at source113 in a durable workspace. Its58 names and25
expectations project back with identical normalized source tokens. The old
temporary suffix artifacts remain unavailable; they confer no current progress.
The durable suffix is terminal pending at27M total source work. An unaccepted
source116 prototype compiles the original content helpers through
`quick_partition_content`, including the authored `partition_content` constraint,
and independently admits the resulting Native81 obligations. Its ordinary
public re-exports also compile/admit. The full original ordinary-call
`quick_content_result` theorem independently admits, and concrete consumers
with missing/changed/multiplicity negatives pass O2/SAN. The original
ordinary-result modules also compile under SAN with identical O2 artifacts;
three source/native cycles preserve the ordinary-result source and native graph.
The legacy graph-content tail rejects in branch adaptation. Its explicit
current-schema consumer update reaches native admission but still rejects.
The updated source116 Sorted run is terminal pending at64M, in `quick_sorted`;
its prefix through `quick_all` independently admits. The standalone original
QuickSortAcc graph also compiles and independently admits. Source120 stages
compiled imports outside source normalization; O2/SAN focused controls pass and
fresh graph-content/Sorted proof runs are running. An unaccepted reconstruction
trial also qualifies source-free legacy imported task restart, replay and source
cycles in O2/SAN. Source116 focused/context and changed-builder fault scopes pass
O2/SAN.
See [suffix state](evidence/2026-11-07-recursive-function-graphs/remaining-sorted-progress.json)
and [prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).
Original `quick_sorted`, `quick_correct`, full graph content/permutation,
general captured/computed refinement and archive compatibility remain open.
The minimal native-C prototype has freshly reproduced source116 execution
qualification and a durable standalone QuickSort executable; it remains outside
accepted/default delivery.
Completion still requires E5/E6; no commit/push has occurred.

This is the single active work list. It supersedes the public-IR persistence
architecture of the [IR Delivery Plan](2026-10-30-IR-DELIVERY-IMPLEMENTATION-PLAN.md).
The [pre-review version of this plan](../archive/2026-11-06-current-compiler-before-artifact-replanning/doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md)
preserves dated requirements, decisions and detailed qualification history.
This revision condenses that history; it does not undo completed implementation
or attribute agent design choices to the user.

The preceding review delivered the Markdown plan and preservation copy without
changing compiler source or publishing it. The renewed implementation instruction
recorded under P5 now supersedes its review-only next action. E5b implementation
and verification are separately pinned below; no commit/push has occurred.
Documentation is English per repository policy; the user-facing report is Japanese.

## Delivery Epochs

The P1-P7 checkboxes are the only active work list. This table orders their
milestones; it does not create a second task list.

| Epoch | Owner | Deliverable and exit gate | Current boundary |
| --- | --- | --- | --- |
| E0 | P1 | Dated, hash-checked copy including local edits; archive-only smoke build. | Original and current copies preserved; fresh three-target smoke passes. |
| E1 | P2/P3 | Graph/source contracts, nominal invariants, fixed profile/dependencies and round-trip fixtures. | Implemented contract; clarified in this review. |
| E2 | P3 | Capture scoped presentation before resolution; print ordinary `.p` with original names and expectations. | Qualified within retained source support. |
| E3 | P2/P4 | Shared container, relocation, compiled result associations and three compiled source cycles. | Qualified; no public graph directives required. |
| E4 | P4/P5/P6 | Default structured compiler/Solve/import path; checked source-result updates; practical baseline preserved. | Qualified at the recorded pins. |
| E5 | P6 | Generalized function graphs, then original graph Sorted/content proofs through native rules. | Dependent/indexed cases, named/opaque calls, canonical partials and pending expression contexts have scoped qualification; captured/computed refinements, recursive graphs and original proofs remain open. |
| E6 | P7 | Same-final-source full qualification and independent downstream/C realization. | Open; final audit and scoped publication remain later gates. |

Architecture migration E1-E4 is already implemented in the active compiler.
E5 restores language and proof capabilities on top of structured `.a` support.

## P1. Preservation and the Actual Baseline

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: archive a runnable snapshot
  of the current compiler. Restore the earlier two-second compiler by copying
  it into active development. The original archive must remain untouched.

- 2026-12-11, current chat, English paraphrase: the current system may have
  moved beyond the IR rewrite architecture. Clarify how its current structure
  relates to that earlier design.
- 2026-12-11, current chat, English paraphrase: rename the active source
  directory to reflect the current architecture. This supersedes the earlier
  decision to retain the historical directory name.
- 2026-12-11, current chat, English paraphrase of the follow-up to the
  directory move: update compatibility for the existing build and CLI
  commands as part of the rename.
- 2026-11-06, current chat, English paraphrase: copy the IR Rewrite code into
  Archive, retain it, and adapt the current implementation rather than start
  again. Prepare a careful Markdown implementation plan.
- The same preservation/adaptation direction was recorded on 2026-10-31 and
  2026-11-04. Those requirements and their original records remain in the
  linked pre-review plan; later copies do not replace earlier snapshots.

### Objective (Code)

- 2026-12-11 fresh inspection at HEAD `35638830` plus local sources:
  `compile.c` builds a verification task from parsed module statements and
  publishes the checked result. `artifact.c` encodes object, term, module,
  and source correspondence records. `source_main.c` saves resumable
  computation as a graph checkpoint when needed. `compute.c` applies local
  reduction rules to terms in memory.

- Before the directory move, the root `Makefile` included `src/Makefile`,
  which forwarded to `src/ir_rewrite/Makefile`. The forwarder now points to
  `src/compiler/Makefile`. Active headers and tests move with their owner.
- 2026-12-11 directory move verification at HEAD `35638830` plus the
  accepted local refactor: 353 moved files match byte-for-byte and the
  compiler README reflects the new path. The root build and 14 regression
  groups pass, including Acc and original QuickSort. All four CLI binaries
  match the pre-move build. The Native C, Sorted admission, and source
  reconstruction prototype builds also pass. See
  [move evidence](evidence/2026-11-07-recursive-function-graphs/compiler-directory-move-2026-12-11.json).
- 2026-12-11 output-path follow-up: the default root build in `build/compiler/`
  passes 12 test groups. An explicit `BUILD` under an isolated legacy path
  produces the same four binaries. All CLI operations and earlier saved
  compilation replay pass from both locations with identical outputs.
- The [original pre-migration snapshot](../archive/2026-10-31-ir-rewrite-before-structured-artifact/ARCHIVE.md)
  preserves 356 inputs. The [November 4 snapshot](../archive/2026-11-04-current-compiler-before-plan-review/ARCHIVE.md)
  preserves 389 inputs and already includes structured artifact support.
- Fresh preservation for this review: the [November 6 snapshot](../archive/2026-11-06-current-compiler-before-artifact-replanning/ARCHIVE.md)
  contains 394 copied inputs, 4,060,975 bytes, including local source/test/build
  changes and selected documentation/evidence. Its manifest records every size
  and SHA-256. All 356 and 389 preceding entries were also checked unchanged.
- Fresh archive-only C11/O2 `check-core`, `check-module`, `check-freshness` pass,
  exit 0. This checks the new copy, not a new full compiler qualification.
  See [review baseline](evidence/2026-11-06-artifact-plan-review/baseline.json)
  and [archive smoke log](evidence/2026-11-06-artifact-plan-review/archive-smoke.log).
  [Review checks](evidence/2026-11-06-artifact-plan-review/checks.json) record
  unchanged implementation inputs and final documentation/archive validation.
- Fresh comparison: all 317 source/fixture/example/policy hashes and 71 binary
  hashes match the [origin109 qualification](evidence/2026-11-06-source-graphs/verification.json).
  Reading and matching that evidence is not rerunning its tests.

### Assessment

- 2026-12-11 architecture description: the current compiler uses a structured
  artifact boundary and an ordinary source projection. Internal reduction
  executes the staged computations. Following user approval, use
  `src/compiler/` as the active directory. Point prototype builds that share
  the compiler to `src/Makefile` and preserve the paths in dated records.
  The follow-up request supersedes the initial choice to keep
  `build/ir-rewrite/` as the default. Use `build/compiler/` for default
  commands and keep the existing `BUILD` override for scripts with an
  explicit output path.

- Agent review decision: keep all three dated copies. The October copy is
  the historical IR Rewrite requested for preservation; the new copy preserves
  subsequent useful work before replanning. Neither copy changes acceptance.
- The earlier review retained the original directory to limit migration work.
  The user's 2026-12-11 approval supersedes that layout decision.
  Frozen archives and `src/handmade/` remain outside the implementation work.
- The exact revision plus local source hashes define each qualification.
  Earlier reports cannot silently qualify later code or all language features.

### Plan

- [x] E0: preserve the original implementation, local edits and owning inputs.
- [x] Review: preserve current inputs separately, verify all three manifests,
  and independently smoke-check the new copy without active source inputs.
- [x] Review handover: verify documentation, links, archive hashes and unchanged
  implementation inputs; save the results in the linked review evidence.
- [x] Move the active compiler directory, update its consumers, and qualify
  the root build and relocation-sensitive checks.
- [x] Update the default CLI output directory and verify the explicit
  output-path override.
- Completion: preservation is independently checkable and active code remains
  available for incremental adaptation.

## P2. The `.a` Graph Boundary

### Subjective (User)

- 2026-11-06, current chat, English paraphrase: machine-only `#object`,
  `#binder` and related records make human A Program source unacceptable.
  Re-formalize `.a` independently. A system that compiles by rewriting a
  source-shaped IR is no longer required. This supersedes that earlier
  persistence requirement, not the need to preserve computational information.
- Earlier conversation, English paraphrase, exact dates unavailable: keep Core
  minimal Lambda calculus; Pi, CBPV and Higher Observational TT structures
  belong to localized verification systems. Use intrinsic `#import`.

### Objective (Code)

- `core.h` has only Lambda, Application and Reference. Nominal/binder objects
  have identity separate from term-node identity; `declaration.c` owns seals.
- `artifact.c/h` already supplies the shared bundle reader/writer. Current
  magic is `APGART` followed by `0x01,0x00`; wire schemas are Core 1 and source
  presentation 3. Readers accept source 2 or 3 without inventing missing origins.
- `module_graph.c/h` supplies common indexed/postorder graph traversal for
  transport, module statements and GC roots. `language.c` and owner codecs
  carry inert semantic payloads; the container does not interpret type theory.
- Actual sections are `META`, `OBJS`, `TERM`, `MODS`, optional `SRCE`.
  Facts and pending requests are ordinary shared graph roots. Separate `FACT`
  or `WORK` sections are not implemented and are not necessary for this plan.
- Default compiler/Solve output is binary. `ir-tool --dump` emits diagnostic
  native text; `--source` is a distinct operation. The old machine grammar
  remains a compatibility/inspection path, not the human source contract.

### Assessment

- Agent formalization: persist an object/term/module graph and project human
  source from retained presentation. Internal term rewriting can continue;
  persistence need not be a public textual rewrite protocol.
- Agent implementation decision retained: reuse the existing binary codec and
  shared graph. The user requested representation separation, not a particular
  binary format, another extension, a sidecar, or another evaluator.
- Direct `.a` save/load preserves graph edges and binder/declaration relations
  up to address/ID relocation. IDs are file-local references, not global names,
  structural hashes, or evidence that independently compiled declarations agree.
- Type and proof interpretation stays local. Loading allocates and decodes;
  native admission checks claims; optional resume checks work compatibility.
  None of those boundaries may be collapsed into trusting a saved assertion.

| Logical information | Representation and owner |
| --- | --- |
| Required interfaces | `META` codec versions plus exact intrinsic names in `OBJS`; reject unknown interfaces. Pending policies are separate. |
| Binder/nominal identity | One reference relation through object records; distinct declarations/binders never merge by equal shape or payload. |
| Core DAG | Shared `TERM` table with Reference, Lambda and Application records; child references precede parents. |
| Module roots | `MODS` definitions, ordered expectations/assurances/required facts and explicit dependency modules. |
| Source presentation | `SRCE` occurrence tokens, lexical binding links, original names/constraints, nominal origins and source-item/result associations. |
| Checked results/equalities | Ordinary roots with exact native certificates, phases, classifiers, selected witnesses and dependencies. |
| Optional unfinished work | Ordinary staged requests with compatible policy, registry, residual and creation/replay data. Completed artifacts need no obsolete work. |

All graph-valued fields use the same identity world. Do not create a second
semantic graph in the source view, proof index, cache or continuation store.
Imports of one provider share that provider's world; independent same-source
providers do not become identical by pathname, name or hash.

### Plan

- [x] E1/E3: specify and implement the versioned container, two-phase object
  reconstruction, graph ordering, bounded lengths, codec checks and atomic save.
- [x] E3: exercise sharing, distinct equal-payload declarations, owned binders,
  dependency aliases, invalid IDs, cycles, unknown codecs, truncation and faults.
- [x] E4: use the shared container in default consumers; keep graph inspection
  separate from ordinary source output.
- [ ] E6: repeat those contracts on the final source pins; remove only genuinely
  obsolete default adapters. No new public identity grammar is part of delivery.
- Completion: `.a` retains machine structure without making `.p` a graph dump.

## P3. Source Recovery and the Round-Trip Law

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: implement `.a -> .p -> .a`
  on a development copy of the archived compiler and preserve its checking
  speed. This supersedes the earlier choice of the active baseline.

- 2026-12-12, current chat, English paraphrase: the user is considering the
  archived implementation as the baseline, provided it can meet the
  `.a -> .p -> .a` preservation property.

- 2026-11-06, compilation/round-trip clarification, English paraphrase: source
  round-trip stability is useful only after the intended program successfully
  compiles. Require successful compilation followed by `.a -> .p -> .a`
  stability; saving/recovering an unfinished program is not the target outcome.
- 2026-11-06, current chat, English paraphrase: compilation must retain enough
  information to recover at least originally named constructs and original
  `::` constraints. The initial `.p -> .a` may add information. Later
  `.a -> .p -> .a` should be stable in the intended sense even though source
  projection discards internal term sharing and identifications.
- Earlier correction, English paraphrase, exact date unavailable: same-shaped
  `T1` and `T2` are distinct declarations. Selected constructor correspondences
  differ; elaboration must not identify them automatically.
- Earlier requirement, English paraphrase: `::` is a source expectation;
  `:::` distinguishes a compiler assurance. Keep their roles separate.

### Objective (Code)

- `source_view.c/h` retains the existing lexer's tokens, lexical roles/binding
  links, original subject/type roots and completed descriptor associations.
  Distinct alias occurrences survive even when their terms share a node.
- `module.c:ir_module_source_check` reuses the parser with exact retained nominal
  and imported referents. It compares raw roots in one `ir_alpha_equal_many`
  batch. This checks descriptive correspondence, not source authorship or a
  compiler correctness theorem.
- `source_result.c` additionally admits native claims and checked
  original/current reduction connections through one verification DAG before
  compiled source publication. Unrelated changed roots reject readback.
- Origin109 evidence covers three compiled/source cycles, aliases, independent
  constructions, open dependent scopes, native imports/reexports, source deletion
  and schema-2 readback. The full original Sorted source projection also passes
  O2/SAN with identical canonical text. A new full recovered-source Sorted
  recompile at source88 was not run; the earlier source86 recompile is historical.
- 2026-11-06 compilation-first clarification: `source_readback.py` alone tests
  source presentation, while `structured_artifact.py` and `function_graph.py`
  actually start with completed compilation and check every recompiled native
  result. The explicit `structured_quicksort.py` target additionally tests the
  original practical library and an actual sorting equality. Its new source89
  O2 and SAN runs complete three compiled cycles and reject the false empty-list
  result, with 67,549 native confirmation transitions on every artifact. Both
  runs are terminal and their final artifact hashes agree. See [completed QuickSort round-trip
  evidence](evidence/2026-11-06-compiled-quicksort-roundtrip/verification.json).
  This explicit target is not covered merely by reporting 108 default targets.

### Assessment

- Agent proposal: use a source-visible fixed point. The user's stability idea
  does not by itself define which observations count; the following law makes
  that choice explicit. It does not promise recovery of information omitted
  from human source.

Let `C` be successful compilation under fixed semantic interfaces, profile and
dependency environment; let `R` be supported source readback. For supported
source `s`, put `a0 = C(s)` and `a(n+1) = C(R(a(n)))`. Require from `n = 0`:

```text
Q(a(n+1)) ~= Q(a(n))
canonical_source(R(a(n+1))) = canonical_source(R(a(n)))
```

`Q` observes original exported names/order, alias relations, scopes, `::`,
typing phase, computation meaning, nominal distinctions and source-visible
selected correspondences/witnesses. `~=` permits hygienic bound renaming and
one consistent fresh nominal bijection for newly compiled declarations. Fixed
imported referents stay fixed. It never permits merging distinct declarations,
changing a result or substituting a different selected correspondence.

`Q` omits physical sharing of pure anonymous terms, allocation order, file IDs,
proof execution history, compiler-only facts and pending-work progress. Thus
`C(R(a)) = a` is not a byte/graph/checkpoint promise. The equation is a design
contract with executable examples, not a completed general metatheorem.
Arbitrary native graphs without recoverable source are outside `R`'s domain;
artifacts compiled from supported source must retain enough information for it.

| Observation | Direct `.a` save/load | `.a -> .p -> .a` |
| --- | --- | --- |
| Original names, aliases and `::` | Preserve | Preserve, allowing hygienic local renaming. |
| Distinct declarations and chosen source correspondences | Exact relations after relocation | One consistent nominal correspondence; never merge by shape. |
| Pure anonymous DAG sharing | Preserve edges | May be rebuilt differently. |
| Native certificates, learned equalities and computed roots | Retain required roots; admit them freshly | May be recomputed; no work-history preservation. |
| Compatible pending work | Retain when present | May be discarded; compilation starts from source. |

For example, ordinary source must retain this distinction:

```text
T1 := @{ zero:*; one:*; };
T2 := @{ zero:*; one:*; };
alias := T1;
a := T1.one;
b := T2.one;
a :: T1;
b :: T2;
```

`alias` must stay a reference to `T1`, not another datatype literal. `T1` and
`T2` stay distinct even if every field spelling agrees. Explicit evidence for
one isomorphism does not authorize another constructor mapping or merging them.
Losing pure Lambda DAG sharing can be harmless; duplicating a generative
allocation can change meaning. Preserve an existing ordinary binding, or use
an owner-supported hygienic source binding where legal; otherwise report the
precise unsupported root instead of emitting machine identity directives.

The source view must be captured before name resolution/optimization discards
occurrences. Protect original roots during GC even when the optimized export
no longer references them. Keep a checked link from the original typed result
to its current value; copying the original text alone is insufficient.
Do not retain every intermediate source snapshot or build another executable AST.

Default `R` restores the authored program and authored expectations. Compiler
assurances remain in `.a`; a diagnostic may display `:::`. They must never be
printed as new unproved `::` assumptions. A learned equality may be omitted
only if the needed obligations can be rederived from ordinary source and fixed
dependencies; otherwise source recovery is unsupported until an appropriate
ordinary source proof/reifier exists. Semantic comparisons use native checked
conversion/equality, not a structural-hash oracle.

`#import` and `#Act` remain legitimate language intrinsics. Banned pollution is
machine graph/proof/work administration, not all `#` syntax. A projected import
also needs its declared provider environment: one emitted `.p` is not promised
to recreate an unavailable provider. Missing/substituted dependencies reject.
Schema-2 sources remain readable, but a callable lacking retained graph origin
requires provider recompilation before using that origin-dependent feature.

### Plan

- [x] E1-E3: capture scoped presentation and nominal origins; implement ordinary
  source printing, compiled result links and three compiled source cycles.
- [x] E4: check raw syntax/bindings through the shared parser and a scoped batch;
  validate native original/current links after Solve and native recompilation.
- [x] E4: keep dependency expectations in their provider's provenance. Check
  imported facts before publishing assurances; never turn them into local `::`.
- [ ] E6: qualify names/constraints, aliases, shadowing, constrained unnamed
  expressions, dependent scopes, Match/IH, imports and nominal distinctions
  together on the final code. Compare `Q` and canonical text for three cycles.
- [ ] E6: delete original source/provider paths, use the explicit saved closure,
  reject foreign providers, stale source-result links and unsupported roots;
  preserve the prior output on every error.
- Completion: `R` uses human syntax, retains the agreed observations and fails
  explicitly when its contract cannot be met. Exact internal progress uses `.a`.

## P4. Checked Results, Equality and Optional Work

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: compare the old and current
  verification algorithms, including measured duplicate work, and implement
  the direction supported by the comparison.

- 2026-12-12, current chat, English paraphrase: correct the measured
  redundant checking work affecting `quick_sorted`. The focused Sorted
  plan records the work and verification.

- 2026-11-06, current chat, English paraphrase: internal graph information can
  live in `.a`; human `.p` need not encode every sharing/identification detail.
- Earlier conversation, English paraphrase, exact dates unavailable: compilation
  accumulates established equalities; first-order Act/equality must work.
  Repeated graph/alpha scans within one run are a concrete performance concern.
  Hashing was suggested as an idea, not as an approved proof-validity mechanism.

### Objective (Code)

- 2026-12-12 the [focused verifier comparison](evidence/2026-11-07-recursive-function-graphs/quick-sorted-verifier-comparison-2026-12-12.json)
  records the archived Solve scheduler, the current staged admission path,
  and a byte-identical 3.45M transition control for the scoped alpha cache
  and term-index reuse together. The combined compiler is a prototype.

- 2026-11-08 trial151 compatibility control: source109 pending work rejects
  without changing input/prior output. After deleting source, explicit fresh
  reconstruction produces exactly the same source110 native bytes as direct
  compilation. The old Native81-only receiver independently checks both the
  old completed fold artifact and the new one (6,025/6,016 transitions).
  This checks the scoped pending/fact distinction, not cross-policy identity
  of every changed helper graph interface. See [compatibility evidence](evidence/2026-11-07-recursive-function-graphs/typed-observation-progress.json).

- `inferred.c` couples a certificate to its sequent. Fresh verifier admission
  establishes the judgement; parsing/deserializing a descriptor does not.
- `rewrite.c` already retains original/reduced/confirmation records. The
  source-result owner reuses those native records, not a new trusted receipt.
- `checkpoint.h` stores policy/registry, original certificate, residual and
  prefix. `freshness.c` retains generated nominal/binder events. Pending resume
  currently rechecks its prefix; a different file format does not remove that.
- Shared Core alpha/substitution/free-dependency algorithms and per-verification
  premise reuse already exist. Origin109 includes a scoped closure test with
  80 candidates, an 8,192-deep shared DAG and 64 roots. This is specific evidence,
  not a claim that every graph scan across all runs occurs exactly once.

- November 7 fresh source95 compatibility observation: rechecking the completed
  concrete QuickSort artifact adds one assurance whose classifier is alpha-equal
  to an already checked assurance but uses different binder objects. No native
  root/proof changes; the artifact grows by 32 bytes. This is redundant fact
  publication, not a failed QuickSort proof. Source95's recorded source cycles
  still pass. A minimal alpha-renamed-classifier control reproduces the extra
  assurance at source95. Source96's retained-assurance index fixes it; the
  control now preserves exact rows across two native recompilations and rejects
  a forged assurance without changing prior output. Nine affected O2/SAN groups
  pass, together with all CLI allocation controls and four publication-specific
  allocation failures/retries. Actual QuickSort native rechecking is byte-exact;
  its three source cycles pass in O2/SAN. Source94 completed facts remain exact;
  stale pending94 rejects atomically and source-free explicit fresh reconstruction
  succeeds. See [the scoped qualification](evidence/2026-11-07-retained-assurance-idempotence/verification.json).

### Assessment

- Agent decision: keep decoding, checked admission and pending resumption
  distinct. Completed facts can be checked without rerunning source elaboration;
  native proof checking may still be required and must be measured separately.
- Equality records must retain selected witness, endpoints, family, phase,
  context/scope and dependency references. Matching endpoint shapes or sharing
  a hash is insufficient to identify witnesses or declarations.
- Within a run, index exact identities and memoize structural work under the
  required scope/dependency/owner keys. A flat global visited bit is unsound
  when the same term is reached under different binders. Do not scan each whole
  graph separately for every root, binder or source item.
- Hashes can check changes or accelerate collision-checked lookup. A persistent
  proof receipt or new trust policy is deferred, not introduced during migration.
- Context is inferred from ordinary lexical scopes; there is no user-written
  Gamma database. Native contexts stay local evidence in the machine graph.

- Agent repair decision: index retained assurance roots once from the exact
  compilation task. After the existing native batch check, preserve an existing
  assurance for a retained root instead of synthesizing another classifier
  spelling. Keep the original assurance row and its independently checked type;
  malformed/foreign assurances must still fail the batch. This avoids adding an
  alpha-equivalence search or trusting an unchecked validation receipt.

### Plan

- [x] E3/E4: retain materialized results and selected equality certificates;
  reject wrong endpoints, families, witnesses, dependencies and phases.
- [x] E4: producer/save/source deletion/new native consumer derives a checked
  fact, including open dependent cases, without source elaboration replay.
- [x] E4: qualify zero/half/last-step replay, mixed fresh identities, stale
  profiles, allocation rollback and removal of unreachable producer/work roots.
- [ ] E6: profile source work, native checks, graph/alpha traversal and I/O
  separately on the final practical chain. Add a cache only for a measured
  remaining duplicate operation with a sound lifetime/key.
- Completion: saved evidence is usable and checked; optional work is resumable
  under explicit compatibility rules without becoming human source syntax.

## P5. Incremental Adaptation and Responsibility Boundaries

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: move the existing experiment
  to a runnable archive. Refactor a development copy of the previous engine
  for source round-trip support. Preserve the archived original.

- 2026-12-12, current chat, English paraphrase: consider whether to keep
  the archived checker and execution model as the baseline and add the
  required `.a -> .p -> .a` behavior.

- 2026-12-12, current chat, English paraphrase: implement the live dependency
  retention correction discussed immediately above.

- 2026-12-12, current chat, English paraphrase: explain the reason for retaining
  repeated dependency discovery after a dependency has been selected. The user
  considers repeating that discovery unnecessary.

- 2026-12-12, current chat, English paraphrase: preserve the old demand-driven
  computation principle throughout the shared engine. Named Lambda and Apply
  nodes run only when requested and once the relevant dependencies are ready.
  Eager evaluation of the entire term can diverge. The principle applies to
  proof checking and program execution.

- 2026-12-11, current chat, English paraphrase: inspect the main implementation
  for opportunities to refactor it further. The earlier request to keep the
  implementation clean still applies.
- 2026-12-11, current chat, English paraphrase of the reply to the refactor
  review: the user authorizes applying the reviewed change to the main
  implementation.

- 2026-11-08/09/21/22/23, current chat, English paraphrase of the repeated
  comparison requirement: typing-history boundary selection sounds promising;
  compare it with the archived implementation and choose by generality and
  appropriateness. The description alone does not justify selection, and this
  does not approve promotion of a particular alternative.

- 2026-11-21, replacement AGENTS.md supplied in chat, English paraphrase:
  unaccepted alternatives stay in `src/prototype/`; promoting them into accepted
  code requires explicit adoption. The ongoing `src/ir_rewrite/` task authority
  remains, and frozen archives must not be edited.

- 2026-11-06, current chat, English paraphrase: revise the implementation plan
  carefully and modify the current implementation toward this direction;
  a source-shaped IR rewrite system is not required.
- 2026-11-06, renewed implementation goal, English paraphrase: implement this
  plan with compilation/checking/execution as stages of one computation
  framework; develop the required A Program theory locally. Prefer consistent
  shared representations and algorithms over migration shortcuts. Complete
  appropriate verification before the final scoped Git main push. This
  supersedes the immediately preceding documentation-only next action.
- Earlier requirements, English paraphrase, dates unavailable in supplied chat:
  Core remains minimal and verification structures are localized. Prioritize
  working practical code rather than speculative theory or repeated restarts.
- The pre-review plan records subsequent 2026-10-31/11-04 implementation goals
  for one staged computation framework, shared algorithms, full verification
  and eventual scoped main push. Those are historical authorizations, not
  additional actions performed by this documentation review.

### Objective (Code)

- 2026-12-12 at HEAD `35638830` with the pinned local compiler, `compute.c`
  dispatches an owner's explicitly requested argument in weak-head mode.
  `ir_compute_advance` uses the residual term as the next contraction root.
  A weak-head query leaves unrequested arguments untouched. A new contraction
  can rediscover the dependency path, and the old spine traversal repeats
  owner discovery for every function prefix. The archived ready queue keeps
  pending dependency edges and wakes consumers in `synthesis_work.c`. The
  [focused Sorted plan](2026-12-11-QUICK-SORTED-CERTIFICATE-COMPLETION-PLAN.md)
  owns the comparison controls.

- 2026-12-11 fresh refactor trial at HEAD `35638830` plus the current local
  sources, with all 395 production pins matching. The
  [prototype patch](../src/prototype/module_records_refactor/module-records.patch)
  extracts 60 lines of module management, shrinks the parser file from 886 to
  829 lines, and reuses `ir_module_emit` for parser statement insertion.
  An isolated build passes eight existing test groups in O2 and with ASan/UBSan.
  Five byte comparisons pass, including saved-work continuation. Independent
  Native checks pass, and 968 simulated allocation failures per build preserve
  the prior output across direct and imported cases. See
  [refactor evidence](evidence/2026-11-07-recursive-function-graphs/module-records-refactor-2026-12-11.json).
  After approval on 2026-12-11, the root build from the three reviewed files
  passes 14 test groups, including original Acc, QuickSort helpers, and
  QuickSort. All five byte comparisons and both independent Native checks
  pass from that build. The reviewed and root O2 CLI binary hashes match.

- 2026-11-23 fresh reinspection at HEAD `35638830` plus unchanged source113:
  all395 production pins match. Archive `evidence.c` keys origin/input queries
  by immutable typed subjects; `function_graph.c` combines those origins with
  scoped actual arguments and scheduled computation. Current paired projection
  retains that semantic information and memoizes both views in one traversal.
  The unaccepted source120 consumer freshly passes the10-positive/3-negative
  boundary group, exact source-free replay, source cycles and artifact-only
  import. Archive execution, whole-run structural reuse and arbitrary computed
  captures are not established by this check. See
  [fresh comparison](evidence/2026-11-07-recursive-function-graphs/helper-boundary-review-2026-11-23.json).

- 2026-11-21 comparison, revalidated on2026-11-22 at HEAD `35638830`
  plus unchanged source113: all395 production pins and six comparison modules
  match their recorded hashes. Archive `helper_call` already follows typed
  construction origins, applies actual/formal mappings and retains calls that
  inspect fixed parameters. The current paired projection preserves those
  distinctions through ordinary staged computation. The unaccepted source114
  prototype passes the existing boundary group in O2 and SAN; its boundary
  modules are unchanged. This review did not run the archived compiler.
  See [comparison and scope](evidence/2026-11-07-recursive-function-graphs/helper-boundary-review-2026-11-21.json).

- 2026-11-22 source116 comparison qualification: the existing boundary
  group passes O2/SAN, with10 positives,3 semantic rejections, exact source-free
  replay, three ordinary source cycles and an artifact-only client. Both runs
  retain their input hashes and show no sanitizer error. Boundary modules and
  all395 production inputs are unchanged. This is fresh prototype consumer
  coverage, not a fresh archive execution or full-theorem acceptance.
  The later source117 refinement prototype passes the same boundary group
  in O2/SAN (71.8s/194.7s), including forwarded/sequenced/partial calls,
  fixed versus local cases, recursive helpers and returned callable phases.
  Its boundary modules are unchanged; this adds consumer coverage for the
  new refinement owner and does not establish universal archive parity.

- 2026-11-09 fresh comparison review at HEAD `35638830` plus the unchanged
  source112 edits: all 395 recorded production hashes match. The archived
  `helper_call` uses typed construction origins, actual/formal mapping and
  scheduled typed computation. Current `ir_elaboration_code_pair` builds
  executable and observation projections in one memoized descriptor traversal;
  graph exposure uses common normalization. Fresh `check-function-graph-boundaries`
  passes 10 positives, 3 semantic rejections, applicable source-free replay,
  three source cycles and an artifact-only client (61.8s). This is a fresh
  current-code check; archive execution and the earlier comparison trials are
  historical. See [review evidence](evidence/2026-11-07-recursive-function-graphs/helper-boundary-review-2026-11-09.json).

- Pi/CBPV/datatype/HOTT owners already localize elaboration, reduction and
  verification; `elaborator.h` composes them and `compute.c` drives reductions.
- `artifact`, `source_view`, `source_result`, shared graph traversal and default
  client integration are already present. A new serializer alone would not
  replace the source/result correspondence work they perform.
- At the review baseline, `elaboration_graph.c:function_view` accepted a value of
  `U(Pi(domain, F TOTAL empty output))`. A direct subsequent Pi was rejected;
  schema and witness construction were also unary. This was a concrete local
  feature boundary, not evidence that structured `.a` cannot support QuickSort.
- 2026-11-06 telescope110 local implementation replaces that limit with one
  aligned direct Pi/Lambda telescope, persisted as an ordinary descriptive
  graph-plan tuple through schema and witness production. Native81 and wire
  Core1/source3 are unchanged; source policy89 rejects stale pending profiles.

### Assessment

- 2026-12-12 agent implementation decision. The shared engine schedules only
  the dependencies of the requested judgement or execution result. Weak-head
  demand, explicit strong normalization, and declared proof obligations give
  distinct reasons to visit nodes. Preserve each reason and the observation
  of blocked, failed and completed work. Reuse the semantic owner along
  the immutable function spine in a contraction. A rule can still make a
  different decision at a different arity, and a demanded argument starts
  with its own owner. If live source profiles justify retaining dependencies
  across contractions, use exact node, lexical context, operation and mode
  keys inside this engine. Preserve residual and fresh identity replay.

- 2026-12-11 agent refactor decision: separate module lifetime, exports,
  and statement storage from the source parser. Route parser insertion through
  the existing module API. Prototype the layout against the current default
  sources and check publication bytes, readback, and rollback. Keep source
  syntax, wire format, proof rules, and the running Sorted inputs unchanged.
  The user approved promotion after the scoped review. The accepted change
  follows the reviewed patch and its original public API.

- 2026-11-23 agent selection after reinspection: keep the current shared
  paired view. Its basis agrees with Archive: linked typed construction origin,
  scoped actual/formal mapping, local versus fixed discriminants, recursive
  roles and CBPV phase boundaries. Keep the Archive query-key discipline as a
  performance requirement; the present local memo alone does not meet a
  whole-run uniqueness criterion. Do not replace ordinary staged computation
  with another host cursor or infer nominal identity from executable shape.
  Broader generality remains a qualification goal, not a demonstrated theorem.

- 2026-11-21 agent comparison decision: retain paired typed projections.
  Typing history and the archive are not opposing approaches: the archive
  already supplies the same semantic basis. Select by preservation of nominal
  call origin, actual/formal scope, fixed/local discriminants and computation
  phase through wrappers, partial application and sequencing. Observations
  select work; they do not establish equality or replace native admission.
  Per-traversal memoization does not prove whole-run uniqueness. Arbitrary
  computed captures and the original theorem chain remain separate open gates.
  Reinspection on2026-11-22 confirms this choice against the archived
  `construction_origin`/`helper_call`/`computation_view` implementation and
  unchanged current modules. Here, history means linked typed construction
  provenance, not a chronological compiler log. Keep nominal origin,
  actual/formal scope and computation phase together; ordinary normalization
  exposes code while the paired observation retains boundary information.
  The comparison establishes the design basis and scoped consumer coverage,
  not that the current implementation is universally more general than the
  archive. No archived executable was run in this reinspection.

- 2026-11-09 agent review decision: retain the already integrated paired
  typed-observation implementation. The archive supports its semantic basis;
  the earlier forwarding-wrapper comparison rejects normalized-body shape
  inspection, and the current focused checks cover partial application and
  sequencing. This does not select a new algorithm or establish universal
  computed-capture support. Per-traversal memoization is observed; absence of
  repeated queries across an entire run remains a separate performance claim.

- 2026-11-08 agent design decision after the requested comparison: select
  linked typing-history observation for helper boundaries, with actual/formal
  scope mapping and explicit CBPV phase stops. The archived owner already uses
  typed history; this is not a choice between history and the archive. Keep
  executable exposure in the common computation driver and exact native
  schema/witness admission. Trial147 is a comparison implementation, not an
  accepted production change. Before integration, factor a reusable staged typed-computation
  view, discharge the sequenced-wrapper case through common computation, and
  keep descriptor-structure work separate from call-specific mappings;
  do not repeatedly search full proofs or infer origins from normalized bodies.
  See [comparison evidence](evidence/2026-11-07-recursive-function-graphs/helper-boundary-comparison.json)
  and the [unadopted patches](../src/prototype/graph_helper_boundary/README.md).

- Agent decision: retain qualified algorithms and APIs. Extend the implicated
  owner/shared operation, then requalify consumers. No second parser semantics,
  private host evaluator, host sorting, or unchecked migration cache.

| Owner | Responsibility / concrete adaptation |
| --- | --- |
| `core`, `store`, `memory` | DAG identity, scoped alpha/substitution/dependency closure, collection and indexes; no type-theory union. |
| `language`, `declaration`, owner codecs | Intrinsic resolution, generative identity and inert payload reconstruction. |
| `module`, `source_view` | Source grammar, scoped occurrences and descriptive original/result associations. |
| `module_records` | Module lifetime, exports, statement storage and source/statement correspondence. |
| `module_graph`, `artifact`, `file` | One graph/index/relocation owner, explicit dependencies, atomic read/write publication. |
| `compile` | Source tasks to checked typed roots; preserve names, expectations and source anchors. |
| Pi/CBPV/datatype/HOTT owners | Local formation, checking, conversion, selected equality and owner-specific reification. |
| `inferred`, `verify`, `rewrite`, `generate`, `source_result` | Native claims, materialized results and checked source/result updates. |
| `checkpoint`, `freshness` | Optional compatible work; preserve identity/replay rules and fault rollback. |
| `elaboration_graph` | One typed telescope/call/branch plan for checked schema and witness generation. |
| CLI/backend | Thin clients of admitted artifacts; source readback and diagnostic dump stay distinct. |

Keep owner headers beside their modules in `src/compiler/`. Internal
reduction continues to drive the staged computation. The structured `.a`
container is the artifact boundary.

### Plan

- [x] E1-E4: establish API boundaries, shared transport/source handling and
  default consumers before extending graph/content proof features.
- [ ] E5: extend the common typed plan through P6's ordered cases. Persist any
  new staged operands as ordinary terms; change a wire schema only for an
  actual encoding change. Version incompatible pending policies explicitly.
- [x] Qualify reuse within a contraction against the focused Sorted plan.
  Cover a divergent unused branch, a required operand, arity-dependent
  dispatch, and replay.
- [ ] Retain fixed live dependencies across contractions and verify their
  readiness, failure and replay boundaries in the focused Sorted plan.
  Use the practical proof chain to measure remaining parent rediscovery.
- [ ] E6: remove demonstrated obsolete adapters/dead code after consumer tests;
  preserve minimal Pi/CBPV-only clients without requiring every elaborator.
- Completion: responsibilities are separated by narrow shared graph APIs while
  compilation, checking and execution remain stages of the same computation.

## P6. Practical Programs and the Remaining Proof Work

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: use the archived two-second
  `quick_sorted` implementation as the practical baseline and keep that
  speed when adding source round-trip support.

- 2026-12-12, current chat, English paraphrase: the user is considering a
  return to the archived implementation that checks `quick_sorted` in about
  two seconds, conditioned on retaining the `.a -> .p -> .a` property.

- 2026-12-12, current chat, English paraphrase: the Sorted correction must
  preserve demand-driven computation of named term nodes and their required
  dependencies, following the old checker and execution design.

- 2026-12-12, current chat, English paraphrase: use an evaluation of the
  previous verifier and the current verifier to choose and implement the
  performance correction for the Sorted milestone.

- 2026-12-12, current chat, English paraphrase: correct the performance
  problems identified while checking `quick_sorted`, after comparing
  current and archived checking costs.

- 2026-12-11, current chat, English paraphrase: follow the focused Sorted plan
  and keep the codebase clean while making the correction.

- 2026-12-11, current chat, English paraphrase: repeated local fixes made the
  implementation target hard to follow. Write the next milestone under
  `doc/` and carry it out. The [QuickSort Sorted certificate plan](2026-12-11-QUICK-SORTED-CERTIFICATE-COMPLETION-PLAN.md)
  owns the detailed `quick_sorted` work list for E5f.

- 2026-12-11, active-goal continuation, English paraphrase: retain the full
  implementation, shared staged-computation architecture, verification and
  final main-push objective. Resume from current code/process evidence; scoped
  prototype success does not replace the original proof and delivery gates.

- 2026-11-23, current chat, English paraphrase: choose the boundary mechanism
  by comparing typed provenance with the archived implementation for generality
  and appropriateness. A promising description is not sufficient; P5 records
  the shared comparison requirement. This does not approve prototype promotion.

- 2026-11-22, active-goal continuation, English paraphrase: complete the full
  referenced plan under one staged computation framework and shared algorithms,
  rather than redefining completion around passing subsets. Verify the final
  implementation before the eventual scoped main push. Existing prototype and
  archive boundaries still apply.

- 2026-11-21, active-goal continuation, English paraphrase: continue the full
  implementation plan, preserve the common staged-computation philosophy and
  shared algorithms, and publish only after the complete verification gates.
  This does not reduce the remaining Sorted/content and round-trip scope.

- 2026-11-09, active-goal continuation, English paraphrase: continue the full
  structured-artifact implementation and its verification before the scoped
  main push. Retain the common computation framework and shared representations;
  a smaller passing subset does not replace the requested delivery.

- 2026-11-09, current chat, English paraphrase: the boundary mechanism should
  be selected by comparison with the archived code and by its generality,
  rather than by its description alone; see P5 for the shared requirement.

- 2026-11-08, current chat, English paraphrase: selecting boundaries through
  typing history sounds preferable, but compare it with the archived approach
  and choose the more general and appropriate implementation. This expresses
  a comparison criterion, not approval of a particular new algorithm.

- 2026-11-08, active-goal continuation, English paraphrase: continue the full
  structured-artifact plan, preserving the common computation model and
  responsibility boundaries; validate completion before the scoped main push.
  This repeats the active objective, without approving a new design principle.

- 2026-11-07, current chat, English paraphrase: continue implementation
  while removing the remaining obstacles. The referent of "there too" is not
  explicit; this does not authorize deleting unspecified user work.
- 2026-11-06, continuation after the compilation-status report, English
  paraphrase: continue implementation while resolving the remaining compilation
  obstacles.
- 2026-11-06, progress question, English paraphrase: prioritize successful
  compilation of the intended programs and proofs. File-format round trips
  alone do not constitute completion; report the remaining compilation gaps.
- Earlier supplied conversation, English paraphrase, exact dates unavailable:
  Acc, QuickSort, helpers and general Sorted proofs take priority. Identify
  concrete obstacles and likely rework before starting. First-order Act is
  necessary; full higher HOTT/e-graph work must not indefinitely delay examples.
- 2026-11-06, current chat, English paraphrase: reuse the current implementation
  where it supports the separate `.a` and recoverable `.p` direction.

### Objective (Code)

- 2026-12-12 original Sorted progress at HEAD `35638830` plus the pinned
  local prototype. The 96M checkpoint has completed rows through the
  `quick_sorted` definition and is checking the authored assertion.
  `quick_all` independently verifies from the 24M prefix. The original
  source task is continuing under the
  [focused Sorted plan](2026-12-11-QUICK-SORTED-CERTIFICATE-COMPLETION-PLAN.md).

- 2026-11-23 terminal practical status and source120 qualification, HEAD
  `35638830` plus the pinned prototypes: source116 standalone QuickSortAcc
  graph compiles (12,059,596 source steps) and independently admits (5,338,656
  Native transitions). The updated Sorted64M snapshot is pending in
  `quick_sorted`; its163 stored prefix rows through `quick_all` independently
  admit in11,701,001 transitions. Source120 restores both the minimized import
  and constructor-context controls. Its focused32-command O2/SAN scopes pass,
  including exact source-free resume and3 source cycles. The CLI arity fix
  reproduces the earlier zero-cut result byte-for-byte. Original graph-content
  and Sorted sources are now freshly running under120; no116 work is credited.
  Separate old117 imported-task `--fresh` exceeds120s while fresh ordinary
  source completes26,254 steps. The subsequent isolated reconstruction trial
  fixes that source-free fresh path and reproduces direct bytes/Native results.
  Its two-client scope passes72 commands per O2/SAN configuration, including
  current zero/half/last replay and3 source cycles. All152 allocation cuts,
  raw-source-provider retention and workspace kind/dependency controls pass in
  both configurations. A final parser-header dependency cleanup preserves O2
  bytes and SAN text/rodata; fresh SAN source/import/graph/fault controls pass.
  Base source120 also completes all8 affected regression groups in O2/SAN.
  The earlier120s limit was an
  observation timeout, not a logical rejection or full-theorem result. See the
  [pinned prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 fresh source116 content milestone, unchanged production395 pins:
  the original helper tail through `quick_partition_content` compiles at
  6,782,915 actual contractions and passes independent Native81 checking at
  1,431,553 transitions, including its authored `partition_content` constraint.
  Adding33 ordinary aliases produces a public helper interface at7,220,291
  contractions and1,431,748 native transitions, with all theorem bodies
  unchanged. Public `@use`/Act and independent equal-shaped T1/T2 controls pass
  through the ordinary alias mechanism. Full QuickSort graph-content and
  Sorted theorem chains remain unproved. See
  [prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 ordinary-result milestone, unaccepted source116: the original
  `quick_sized_content_result` and `quick_content_result` bodies and authored
  constraints compile and independently admit. The public prefix takes
  8,345,413 source contractions /2,038,040 Native81 transitions; its ordinary
  result tail takes5,724,188 /2,125,833. The earlier private prefix
  (6,262,650 /2,037,722) remains a separate completed run. One public provider
  resolves the earlier two-world assembly rejection without changing theorem
  bodies or the engine. Concrete duplicate-containing consumers and three
  semantic negatives pass O2/SAN, preserving rejected outputs. Their normal
  artifacts are byte-identical. General Sorted, graph-content and final
  combined-source qualification remain open. See
  [prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 original graph-content continuation terminates in rejection
  after12,730,814 actual source contractions, at `quick_sized_content_steps`
  with163 rows. The first terminal owner is `induction_branch_body`; inspect
  the generated constructor telescope and authored branch parameters before
  changing typing/equality rules or extending fuel. Full graph-content is
  not admitted. See [terminal evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).
  The subsequent fresh current-schema consumer update also rejects, now at
  13,300,983 contractions in native admission of `quick_sized_content_steps`
  with163 rows. A bounded diagnostic identifies a rejected `proof_claim`
  comparison, rather than the earlier branch-header binding failure. Inspect
  its claimed/computed sequents before choosing a further change; the one
  independently admitted diagnostic branch did not establish whole-source
  success. The first rejected claim has exactly matching kind, context and
  classifier; only the subject fails Core alpha comparison. Its recorded
  premise applies the typed List factory to the same parameter where the
  claim already has `RETURN(List A)`. The common normal-form driver takes
  zero/two contractions respectively and then Core alpha agrees. The premise
  certificate is headed by `proof_normalize`; that existing rule normalizes
  the classifier of a value/computation, not its subject. This is a fresh
  diagnostic observation, not yet a localized producer defect or accepted
  equality. The fresh updated Sorted source run is still live.

- 2026-11-22 unaccepted source117 refinement trial: five explicit dependent
  type-code controls independently admit in O2/SAN, including a captured
  prefix, dependent index tail and self-dependent result. Five semantic
  negatives reject atomically. Each positive passes exact source-deleted
  replay and three ordinary source cycles; the artifact-only client and stale
  policy rejection/source-free fresh reconstruction pass. All229 allocations
  in the reached changed builders pass failure/retry checks per configuration.
  All five affected context regression groups also pass O2/SAN. Native81 and
  the accepted395 inputs remain unchanged. Prior constructor/nullary and
  helper-boundary consumers also pass both configurations. This is scoped
  qualification of an unaccepted trial; it does not establish automatic
  fixed-index graphs, repeated/computed constraints or a completed E5c gate.

- 2026-11-22 E5c revalidation: the preserved `indexed-fixed-input`
  program's ordinary function compiles identically at source113/116 and
  independently admits in723 Native81 transitions. Its graph request fails
  at `graph_scan`: `split_view` requires every index to be a distinct earlier
  binder, so the fixed constructor `Bool.false` is rejected. This is a
  preexisting missing feature, not an invalid source program or a116 regression.
  It is not established as the cause of either pending original proof run.
  See [exact control and localization](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 source116 Sorted continuation is terminal pending after
  32M actual source contractions, still in `quick_all` with158 provider rows.
  A1000-step unvalidated diagnostic remains active in ordinary elaboration,
  without a terminal rejection. This establishes neither a loop
  nor theorem success. Its exact checkpoint and profile are pinned in the
  [prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-21 unaccepted source114 trial: both original
  `partition_lower_content`/`partition_upper_content` bodies compile with late
  alias expectations and pass independent Native81 admission in O2/SAN.
  Two focused positives, five semantic rejections, exact source-free replay,
  three source cycles, artifact-only client and pending113 rejection/explicit
  fresh reconstruction pass in both builds (53 commands each). Ten broader O2
  groups pass; broader SAN remains running. Full original content compilation
  now reaches `partition_content_steps` and rejects at2,722,351 contractions
  after49 rows; this is not full content acceptance. See
  [implementation pins and qualification](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-21 public archive audit on unchanged source113: all25 original
  fixture prefixes were tested with appended public graph/result controls.
  Six modules (13 expected result rows) pass complete native admission after
  two saved continuations;15 reject and4 stop in parsing/resolution.
  Most rejection frontiers are authored graph witnesses, but their common
  cause is not established. The original fixtures remain unchanged. This is
  public-path coverage, not archived optional packet API parity. See
  [exact inputs/frontiers](evidence/2026-11-07-recursive-function-graphs/archive-public-graph-audit.json).

- 2026-11-21 retention audit: source113's old suffix handle4450 is terminal0
  after 5,526.6s, but its temporary log and `.a` are absent. Compiler exit0
  includes pending outcomes, so no theorem completion is inferred. Current395
  source/test/build hashes and all four root binary hashes still match. The
  exact historical prefix source (`635b4e60...`) was reconstructed byte-for-byte
  and freshly compiles in a durable workspace at13,017,247 contractions;
  independent Native81 checks all obligations in2,556,480 transitions.
  Source projection retains58 names and25 expectations with identical
  normalized tokens. Preserve future checkpoints there; do not report the
  expired artifact as resumable. See [fresh reproduction](evidence/2026-11-07-recursive-function-graphs/original-prefix-source113-reproduction.json).

- 2026-11-09 source113 suffix continuation is terminal pending at 12M total
  work (the added 8M slice took 1,518.0s). It still retains 158 provider rows
  and is in `quick_all`. A 20,000-contraction diagnostic confirms the active
  `graph_project`/`graph_finish` path is checking the mandatory generated
  witness. Pi codomain lookup now takes 0.000108s for 16 calls; alpha and
  substitution together take 0.025s. The sample allocates about 6.9M IR nodes
  while probing 4.95M owner frames; total sample time is 4.40s. This points to
  deep reconstruction/traversal cost, not a demonstrated typing failure or
  repeated expensive Pi search. A read-only source113 debug sample with
  byte-identical `.text` confirmed active new work at 11,945,986, beyond the
  4M replay prefix. Diagnostic runs publish no facts.

- 2026-11-09 source113 integration: four implicated implementation/header/test
  inputs exactly match trial157. Nine scoped O2 groups pass (158.9s), with the
  same SAN scope plus three builder groups passing (298.4s, including build).
  Root build, exact fresh/boundary outputs, old Native81 and proof/private
  protocol checks pass on [395 pinned inputs](evidence/2026-11-07-recursive-function-graphs/principal-proof-lookup-integration.json).
  Its initial 4M suffix snapshot had 158 retained provider rows. The updated
  suffix frontier is above; the preserved112 20M checkpoint is historical
  and cannot count as compatible113 progress.

- 2026-11-09 terminal continuation report on the same source112 inputs:
  the original suffix remains pending in `quick_all` synthesis/expected
  checking at 20M total work, after a 16M slice taking 4,356.2s. Its 158
  retained provider rows contain no newly completed named theorem. No compiler
  is running. A read-only runtime sample confirmed active source work rather
  than repeated provider validation; the saved syntactic operand path does
  not establish a loop or identify a failed judgement. Inspect/isolate that
  frontier before allocating more large fuel. See [suffix state and pins](evidence/2026-11-07-recursive-function-graphs/remaining-sorted-progress.json).

- 2026-11-08 source112 integration: 13 implicated owner/build/test files match
  trial155's [395 proposed production pins](evidence/2026-11-07-recursive-function-graphs/match-parameters-integration.json).
  Nine scoped O2/SAN groups pass (264.7s / 662.6s); the root build, identical
  candidate/root artifact, independent old Native81 check and private protocols
  pass. Old pending110 rejects without changing input/prior output; source-
  deleted `--fresh` reconstruction equals direct112 bytes. The unchanged full
  original proof prefix through `partition_ordered` compiles across one saved
  continuation, then passes all obligations in the old Native81 receiver.
  See [source/continuation/native evidence](evidence/2026-11-07-recursive-function-graphs/original-partition-ordered.json).
  Remaining original `quick_all`/`quick_sorted`/`quick_correct` are being tried
  from that completed provider; no success is yet claimed for that suffix.
  Fresh source projection of the completed prefix retains all 58 named binding
  occurrences (including locals), 25 original `::` expectations and exactly
  the same tokens after removing whitespace/comments. This is a projection
  result, not a completed source recompilation cycle.

- 2026-11-08 source110 integration: 16 implicated owner/build/test files now
  exactly match trial151's 392 pinned inputs. Complete scoped O2 (768.9s) and
  SAN (2334.3s) graph construction/CLI/value/recursion/boundary/source checks
  pass. The root build, private-protocol check and byte-identical candidate/root
  compilation pass; the resulting root artifact checks in the old Native81
  receiver. These remain scoped checks, not final E5/E6 qualification.
  See [reviewed scope and input identity](evidence/2026-11-07-recursive-function-graphs/typed-observation-integration.json).

- 2026-11-08 original-prefix terminal result: trial150 saves pending work at
  50M contractions in `partition_ordered`, after 77 admitted rows. Its extracted
  preceding prefix, including original `partition_all`, checks independently
  in the old Native81 receiver (1,620,414 transitions). See [exact pins and
  extraction limits](evidence/2026-11-07-recursive-function-graphs/original-partition-all.json).
  A minimized original comparator proof rejects with its authored `case0`
  branch and one captured argument; the explicit canonical `call` branch with
  both arguments and full motive compiles. Changing only label or only arity
  still rejects. This isolates a source-view compatibility gap, not a native
  equality-rule failure or proof of a loop in the 50M run. The dependent-hint
  trial reaches the same 2M pending frontier as production and is not adopted.

- 2026-11-08 typed-observation implementation continuation: trial150 compiles
  all 13 focused controls, including the previously failing sequenced wrapper.
  Four direct/nested/partial/sequenced artifacts pass independent old Native81
  admission. The implementation builds executable and observation code in one
  typed-descriptor traversal and uses common normalization for sequencing.
  Trial151 adds owning boundary/replay controls and three allocation-fault
  boundaries (197 injected failures/retries pass O2). Its SAN boundary CLI
  passes 10 positives/3 negatives, source-deleted replay, three source cycles
  and an artifact-only client. Complete scoped qualification and integration
  are recorded above. The earlier read-only 11,182,254-contraction snapshot
  was provisional; the terminal run and independent prefix check supersede it.
  See [candidate pins and live handles](evidence/2026-11-07-recursive-function-graphs/typed-observation-progress.json).

- 2026-11-08 focused boundary comparison, HEAD `35638830` plus the unchanged
  388 source109 input pins: unadopted trial147 passes 12 of 13 positive
  fixtures, with 12 independent old Native81 checks. Direct, forwarding-wrapper
  and partial-helper cases pass, as do fixed captures, used recursive IHs,
  returned callables, dependent positions and the indexed Acc control. Seven
  ASan/UBSan positives pass. Three small programs each pass source-deleted exact
  replay at zero/half/last fuel and three ordinary source cycles; a partial
  artifact-only client checks independently. Wrong-result and foreign-origin
  negatives reject while preserving prior output. The thirteenth fixture,
  `copy := n; helper copy;` inside a wrapper, still rejects: the trial's typed
  cursor stops at `proof_bind_v1`. These are prototype comparison results,
  not production integration or original QuickSort theorem qualification.
  See [exact sources, patches, hashes and results](evidence/2026-11-07-recursive-function-graphs/helper-boundary-comparison.json).

- November 8 expanded original proof prefix: fresh same-world original library
  plus original generic graph declarations now admits `append_sorted`,
  `append_all`, `lower_all`, `upper_all` and `decision_all`; the run terminates
  semantically at `partition_all` (5,600,398 source contractions). Later
  `partition_ordered`/QuickSort general theorems have not yet been reached.
  [Exact source and residual pins](evidence/2026-11-07-recursive-function-graphs/original-partition-proof-prefix.json)
  preserve this next blocker; admission in a failed workspace does not replace
  independent completed-module checking. The exact 72 admitted rows were
  subsequently extracted as an untrusted native-only prefix, with every
  classifier assurance retained; the old Native81-only receiver independently
  accepts all obligations including `decision_all` in 678,980 transitions.
  This does not certify `partition_all` or the later statements.

- November 8 source109 integration: the shared context refiner now specializes
  recursive IHs after their existing pointwise prefix and supplies the
  generalized ambient parameters. Five minimized law/comparison cases compile
  and independently check. The exact original generic prefix through
  `append_sorted` compiles in 1,298,972 contractions and independently checks
  in 264,474 transitions. See [original theorem pins](evidence/2026-11-07-recursive-function-graphs/original-append-sorted.json).
  A higher-order recursive control that failed at source108 now compiles,
  while an invalid parent-to-child dependent argument still rejects. The
  integrated O2 builder gate passes 2,022 isolated allocation failures;
  extended root O2 case/context/checking, 13/10 recursive controls, source
  readback and compilation checks pass (379.1 seconds). Fresh original
  QuickSort O2 acceptance with actual results and replay also passes (132.6
  seconds). Affected root SAN checks also pass (885.3 seconds), including all 13/10
  recursive controls and the 2,022 allocation failures. The final context
  harness adds a constructor-index recursive type-code fixture and passes
  O2/SAN (60.0 / 170.7 seconds), including actual values, semantic negatives,
  exact source-free replay and three source cycles for all three new fixtures.
  See [final 388 input pins](evidence/2026-11-07-recursive-function-graphs/recursive-context-verification.json).
- November 8 source108 original QuickSort graph qualification: its exact
  completed artifact passes the independent old Native81-only checker in
  5,679,178 transitions (all module obligations, empty context). See
  [full original graph pins](evidence/2026-11-07-recursive-function-graphs/original-quicksort-graph.json).
  This establishes automatic original `@quickSort` construction; general
  Sorted/content, downstream clients and final-source cycles remain open.

- November 8 fresh status: the preserved source108 full original library plus
  `@quickSort` job is terminal-success: 62 statements, 15,357,539 source
  contractions, 1,711.1 seconds. Native-only checking of this exact artifact
  remains required; this is not yet full proof/downstream qualification.
- November 8 minimized indexed-case controls: the generated append graph with
  its adjacent expectation compiles. Merely adding comparison/law arguments
  also compiles (221,668 contractions). Using any one of the comparison,
  transitivity, reflexivity or decision arguments inside the branch gives
  semantic failure (580,301 / 593,619 / 580,767 / 783,243). The all-laws
  pending workspace was resumed with the same source108 binary and terminated
  semantically at 1,139,967 total work. These are new source108 controls,
  not proof that a particular refinement owner is faulty. See [minimized controls](evidence/2026-11-07-recursive-function-graphs/indexed-motive-minimization.json).

- November 7, source107 integration: delayed code values and computed-case
  continuations are now integrated in 18 scoped files. O2 fault/retry checks
  pass at 38 construction boundaries (new paths: 11/19/37 allocation sites),
  and the independent Native81-only checker passes 12 new positives, five
  semantic rejections, exact source-free replay and three source cycles.
  The same 12/5 controls pass ASan/UBSan, including a total producer returning
  partial code while a total graph for the partial callee remains rejected.
  The prior 78 graph CLI positives and the 13/10 recursive CLI controls pass
  O2. All 38 construction fault/retry boundaries also pass ASan/UBSan;
  its 13/10 recursive CLI controls pass as well. This is not
  whole-goal qualification. See
  [integration pins](evidence/2026-11-07-recursive-function-graphs/wrapper-integration.json).
- Fresh source107 practical rechecks compile `@accessibleSucc`, `@natAccessible`
  and `@measure` at 435,653 / 1,700,629 / 274,756 contractions; the independent
  Native81-only checker accepts their exact obligations. A new artifact-only
  generic consumer of a nested opaque-case graph passes, including recovered
  source recompilation. A source104 pending file rejects without overwriting
  output; explicit `--fresh` reconstructs byte-exact source107 native output
  after deleting its source. The long source106 original wrapper job terminated after 1,418.6 seconds
  with `verification operational failure` and no completed artifact. This is
  distinct from semantic rejection; its exact owner/operand is not yet known.
  It does not establish the same fault on current source107. The source104
  QuickSortAcc nil-client replay has since compiled and passed its independent
  Native81-only check. Neither is a fresh source108 whole-program qualification.
- Fresh source107 original graph-proof subset: the exact archived generic
  `append_all` declaration/expectation with its `All`/projection helpers
  compiles in 323,267 contractions and passes the independent Native81-only
  checker in 117,387 transitions after source removal. A changed result
  theorem rejects without overwriting output. This confirms an original
  universally quantified helper, not the full graph Sorted/content chain.
  See [source and verification pins](evidence/2026-11-07-recursive-function-graphs/original-append-all.json).
- Fresh source107 original generic proof prefix through `append_sorted`
  currently fails semantically at 2,351,525 source contractions. The pending declaration is `append_lower`; preceding generic predicates
  and projection helpers are admitted. The terminal residual is in branch
  lambda-domain recovery. This does not invalidate the separately checked
  `append_all` subset; the exact failed native obligation is still unknown.
- A smaller source107 wrapper using actual `measure`/`natAccessible` and an
  opaque sorter also faults operationally after 79.9 seconds. This removes
  the large QuickSortAcc graph body from the reproduction; use it for the
  first-fault owner/operand diagnostic. No shared cause with the semantic
  `append_lower` failure is established. See [current controls](evidence/2026-11-07-recursive-function-graphs/wrapper-and-sorted-controls.json).
- The source107 isolated wrapper diagnostic run is now active. Its hook is
  inert on a checked opaque-case control (byte-identical native output) and
  records the first owner returning an operational fault into an untrusted
  operand artifact. Diagnostic-only source files stay under `/tmp`; accepted
  computation/verification code is unchanged. See [fault investigation](evidence/2026-11-07-recursive-function-graphs/original-wrapper-operational-fault.json).
- Isolated source108 scrutinee-retention trial: the tiny recursive observed
  call now compiles (60,014 contractions); generic graph constructors check
  independently. The actual opaque-sorter wrapper compiles in 2,454,929
  contractions and independently checks in 967,612 transitions. Original
  source107 full wrapper fault is confirmed at 8,564,954 contractions.
  Source108 is now integrated in nine scoped files. Earlier 78 graph and
  13/10 recursive O2 controls pass; corrected 14/7 observed-value controls,
  source cycles/replay and 713 case-builder allocation failures also pass.
  Broader O2/SAN checks pass from the real source layout after the flat
  trial layout made `match.py` look for `/examples/07_add.p`. That harness
  path failure was not a compiler rejection. See [integration pins](evidence/2026-11-07-recursive-function-graphs/scrutinee-lineage-integration.json).
  See [trial pins](evidence/2026-11-07-recursive-function-graphs/scrutinee-lineage-trial.json).
- The source104 QuickSortAcc downstream nil client now compiles from its
  source103 graph artifact after 18,728,742 total source contractions; its
  independent Native81-only checker accepts all module obligations (including
  `w` and `nil_eq`) in one DAG, 4,665,438 transitions. See [nil-client pins](evidence/2026-11-07-recursive-function-graphs/original-recursive-graph-nil-client.json). This is a generic nil graph
  constructor and actual nil-result equality, not general Sorted.
- Historical full direct proof baseline: [origin109](evidence/2026-11-06-source-graphs/verification.json)
  pins Native81/source88. Original QuickSort, common proof helpers and Sorted
  complete in 622,474 / 5,960,961 / 14,852,478 source contractions. Native
  checking, public positive/negative instances and source-free replay pass.
  Sorted source recovery passes O2/SAN; its full recovered-source recompile at
  source86 is historical. This direct theorem does not qualify automatic graph
  Sorted/content proofs or the final whole-goal chain.
- [Callee113 qualification](evidence/2026-11-06-source-binding-provenance/verification.json)
  pins Native81/source92 and 319 inputs. All 108 default O2 targets and ten
  affected SAN groups pass, including original Acc/helpers/thirteen QuickSort
  cases. Actual QuickSort equality passes three completed source cycles in
  O2/SAN, with 67,713 native transitions per confirmation and identical final
  artifact bytes. Completed source91 facts/readback work at source92; stale
  pending91 rejects while preserving prior output.
- Preceding [call114 qualification](evidence/2026-11-06-direct-call-function-graphs/verification.json)
  pins Native81/source93. Core/source wire schemas remain 1/3; source2
  remains readable. Nine affected O2 and nine SAN groups pass. The isolated SAN
  inputs were checked byte-identical to all 274 corresponding integrated
  source/test/build inputs. All qualification jobs are terminal.

| Current function-graph capability | Verified scope and limit |
| --- | --- |
| Dependent Pi telescopes | Multiple arguments, dependent domains/results, distinct classifier/implementation binders, lexical shadowing and returned callable boundaries. |
| Cases | Nonrecursive and native structural recursive fields, nested/reordered cases, dependent tails and call-result cases; code-only contexts preserve pending helper/constructor arguments, BIND and branch-selected callees. |
| Generic indexed cases | Distinct earlier index variables, dependent indices/results, captured families, reordered parameters, interleaved arguments and dependent tails. |
| Canonical partial factories | Typed Pi prefixes specialize the original graph/schema/witness with the same origin; type/value, chained, local, opaque and imported partials pass. Returned-callable head exposure remains open. |
| Direct opaque calls | Explicit result and callee-graph premise, general completeness/soundness, polymorphic/multi-argument calls, branches and constructor arguments. |
| Closed named calls | Direct, aliased, polymorphic, helper-chain and branch-leaf calls; general simple soundness, exact selected origin and native imports. |
| Public source contract | Source103 retains the 78 source101 positive programs and adds 10 recursive positives and nine semantic negatives; three completed source cycles pass. The preceding 32 rejection controls remain recorded. One rejection is a known unsupported fixed-index graph, not a semantic invalidity; it remains an E5c delivery gap. No private graph directives in recovered source. |
| Independent consumers | Native-only schema/witness admission, artifact-only call-graph imports/reexports and foreign-origin/family/callee rejection. |
| Saved work | Exact source-free field/indexed/call replay at 1,161/10,380; 2,203/22,113; 563/19,186; named helper 1,075/37,272; sequential 1,354/18,245; call-result branch 1,804/65,336 contractions. |
| Failure controls | Twenty-seven graph construction boundaries and eight namespace allocation points retry; forged receipts, malformed calls and non-total callables reject. |

Preceding [telescope110](evidence/2026-11-06-dependent-graph-telescopes/verification.json),
[branch111](evidence/2026-11-06-function-graph-cases/verification.json) and
[index112](evidence/2026-11-06-indexed-function-graph-cases/verification.json)
records preserve their own pins/results; they do not qualify later edits.
The November 7 source94 lineage extension is integrated at the
[qualification pins](evidence/2026-11-07-typed-derivation-lineage/verification.json).
All 108 default O2 targets and nine affected SAN groups pass. Actual QuickSort
equality passes three completed source cycles in O2/SAN, with identical final
artifacts and wrong-result rejection. All source94 jobs are terminal. Its initial isolated full run reached
original Acc/helpers/QuickSort successfully, then hit an example path derived
from the temporary source location. Legacy explicit-fresh tasks retain exact
native certificates/sequents; their absent source origins are not invented.
The source95 closed-helper extension is now integrated at the
[qualification pins](evidence/2026-11-07-named-helper-function-graphs/verification.json).
O2/SAN tests pass for 37 positive programs, 18 negatives, named native imports,
three source cycles, native-only helper witnesses, and fourteen allocation-fault
boundaries. The helper-chain regression was fixed by keeping only closed keys
inside executable call markers; descriptor data stays outside normalization.
A shared owner code-premise mask also filters persisted lineage. Original
QuickSort source still completes in 624,013 contractions; its plain library
artifact grows from 2,474,158 to 2,624,762 bytes (6.09%). All 108 default O2 targets pass on these exact inputs. Actual QuickSort equality
and three source cycles pass in O2/SAN, with identical final artifact bytes and
wrong-result rejection; all source95 qualification jobs are terminal.
The source97 expression/scope split is integrated at the
[recorded pins](evidence/2026-11-07-ordered-call-function-graphs/integration.json).
Five focused O2/SAN groups pass: 47 positive programs, 19 negatives, universal
nested-call soundness, separate F/U returned-call boundaries, unused sequenced
calls and seventeen allocation boundaries. Code shapes and exact call descriptions
share leaf-local memos while result/premise pairs retain occurrence order. A real
source96 provider with a computed dependent result type remains usable by a
source97 consumer and new `@f`. All 108 default O2 targets and actual QuickSort
native byte-exact recompilation plus three source cycles pass in O2/SAN; all
qualification jobs are terminal. See [source97 qualification](evidence/2026-11-07-ordered-call-function-graphs/verification.json).
A fresh [case-after-call control](evidence/2026-11-07-ordered-call-function-graphs/case-after-call-results.json)
compiles and confirms the actual result without `@f` (4,540 contractions), but
fails graph generation (5,136 contractions). This localizes the next gap to
symbolic call-prefix/branch continuation, not ordinary execution or storage.
The [source98 call-result extension](evidence/2026-11-07-call-result-function-graph-cases/integration.json)
is integrated after scoped O2/SAN checks: 54 positive / 22 negative CLI programs,
three source cycles, universal result-equality soundness, indexed/field/nested
cases and twenty construction-fault boundaries. A residual callable has its own
runtime arguments while original graph inputs remain unchanged; a code-only
prefix continuation supplies actual call results and witnesses. Older Native81
receivers admit four new graph theorem artifacts. Source97 completed actual
QuickSort artifacts remain byte-exact under native recompile. All 108 default O2 targets, five affected SAN groups and actual QuickSort
result confirmation plus three source cycles pass on the
[qualified 338 input pins](evidence/2026-11-07-call-result-function-graph-cases/verification.json).
O2/SAN final artifacts match and native recompilation is byte-exact. Real
source97 pending work rejects while preserving previous output; source-deleted
explicit-fresh reconstruction succeeds. All qualification jobs are terminal.
A fresh [partial-factory control](evidence/2026-11-07-call-result-function-graph-cases/partial-results.json)
compiles `partial := helper Bool` normally (805 contractions), then rejects the
new caller graph (1,878 contractions); this remains a separate E5d blocker.
The isolated [source99 Pi-prefix trial](evidence/2026-11-07-partial-function-graphs/trial.json)
passes canonical/aliased, value/type, multiple/chained, local and opaque partial
calls: 65 positive / 27 negative programs, three source cycles and Vec/Fin/Eq/
Matrix regressions. Twenty-three O2 graph fault boundaries, eight common
namespace fault boundaries and native alpha/shadow invariance pass. Prefix
applications reuse the existing typed Pi/CBPV argument cursor. All six scoped
SAN groups and original direct QuickSort/helpers/Sorted source/native/replay
acceptance passed at source99 (624,013 / 6,046,455 / 15,234,900 contractions).
These results qualify that trial, not the subsequent correction.
Fresh [constant](evidence/2026-11-07-partial-function-graphs/constant-namespace-before.json)
and [computed](evidence/2026-11-07-partial-function-graphs/computed-namespace-before.json)
namespace controls pass source98 but fail source99. Integration of source99 was
rejected. The isolated source100 correction preserves general closed-family
namespace selection while retaining actual uniform curried-code prefixes. Both
[regression controls](evidence/2026-11-07-partial-function-graphs/namespace-correction.json),
canonical partial graphs and all six scoped O2/SAN groups pass. Source100 is
[integrated](evidence/2026-11-07-partial-function-graphs/integration.json) with
351 [qualified inputs](evidence/2026-11-07-partial-function-graphs/verification.json).
All 108 default O2 targets, six scoped SAN groups and actual QuickSort confirmation
plus three source cycles in O2/SAN pass. The final artifacts match source98 exactly;
all source100 qualification jobs are terminal. Old Native81 receivers admit
new graphs from a source98 computed-dependent provider; real source98/99 pending
work rejects while preserving output, and deleted-source explicit-fresh rebuilds
pass. See [compatibility](evidence/2026-11-07-partial-function-graphs/source100-compatibility.json).
[Preserved direct proof artifacts](evidence/2026-11-07-partial-function-graphs/original-proof-continuity.json)
are independently admitted at source100; this does not claim their source100
original-source recompilation. Fresh [expression controls](evidence/2026-11-07-partial-function-graphs/pending-expression-controls.json)
confirm ordinary results natively but reject graph generation for a case in a
helper argument or constructor field.
The [source101 expression-context extension](evidence/2026-11-07-expression-context-function-graphs/integration.json)
is integrated on 362 inputs after focused qualification: ten new source/native
cases cover helper arguments, constructor fields, ordered prefixes/arguments,
BIND, case fields, generic indices, opaque calls, nested fields and selected
callees. The 77-program CLI passes O2/SAN, plus a universal soundness fixture
passes native checking and three source cycles in both builds. All 27 graph
allocation-fault boundaries and the source/readback/compilation SAN groups pass.
The initial C probe's preconditions differed between nominal and injected runs;
the corrected probe repeats its malformed-input control before every fresh
runtime. No production change followed that test correction. Production inputs
match between isolated copies; only the C probe, one fixture and its list entry
differ. See [scoped trial evidence](evidence/2026-11-07-expression-context-function-graphs/trial.json).
All 108 default O2 targets and actual QuickSort confirmation plus three source
cycles in O2/SAN pass on the [integrated qualification pins](evidence/2026-11-07-expression-context-function-graphs/verification.json).
Final artifacts match source100 exactly (2,700,669 bytes); all qualification
jobs are terminal.
A source100 provider supplies a new context graph, older Native81 receivers admit
ten new theorem artifacts, real pending100 rejects preserving prior output and
source-deleted explicit-fresh rebuild succeeds. The completed source100 actual
QuickSort artifact remains byte-exact; see [compatibility](evidence/2026-11-07-expression-context-function-graphs/compatibility.json).
Fresh source101 [remaining controls](evidence/2026-11-07-expression-context-function-graphs/remaining-controls.json)
compile a computed-discriminant function ordinarily (1,202 contractions), then
reject its graph (1,226). The returned-callable graph request also rejects at
3,633 contractions. A basic captured declaration compiles, but its two member
probes reject; that alone does not identify a verifier bug or establish an
accepted constructor shape. A callable produced across F still needs checked
head exposure/lineage; producer arguments are not flattened into its graph.
The original `acc_quicksort.p:154-172` defines `quickSortAcc` over explicit size
and accessibility arguments; its Acc branch returns a Pi over `SizedList`, and
uses `*down` twice before append. At source101 the graph child builder required
`ir_datatype_branch_nonrecursive(...) == 1`. Fresh source101
[recursive controls](evidence/2026-11-07-recursive-function-graphs/source101-controls.json)
reject the original `@quickSortAcc` at 624,055 contractions (ordinary source
completes at 624,013). Nat case/fold and List length all compile ordinarily, then
reject their graph. The failed Nat case is a graph split on its recursive `succ`
field. At that pin, native `ir_datatype_describe_branch` already supplied paired
field/IH binders but discarded the positive-position description immediately.
The isolated source102/Native81 build6 now natively checks Nat case/fold,
List length, universal fold soundness/completeness and an applied Pi-tail graph.
The existing function-graph C/CLI regression targets pass (exit 0), including all
27 allocation-fault families. These are fresh scoped checks; integration followed O2/SAN qualification,
while whole-goal qualification remains open; see [build6 pins](evidence/2026-11-07-recursive-function-graphs/trial-build6.json).
The original `@quickSortAcc` has passed the former 2,218,334-contraction failure
and has advanced beyond 6,000,000 contractions; the saved artifact is being resumed.
The higher-order Tree graph and its generic branch witness now pass native
checking. Eight recursive positive programs, seven semantic negatives, exact
source-free replay, three source cycles and five new allocation-fault boundaries
(146/15/1/2/120 attempts) pass O2/SAN. The source101 Native81-only receiver admits
all sixteen selected graph/witness roots. Six scoped SAN targets and four common
native O2 targets pass. Source102 is integrated; all 109 default O2 targets pass on the actual source
layout. Actual QuickSort O2/SAN qualification passes, with the same 2,700,669-byte
final artifact and SHA-256 as source101. See [source102 qualification](evidence/2026-11-07-recursive-function-graphs/verification.json).
The source102 original graph remains pending at 9,000,000 cumulative
contractions; that superseded diagnostic run is now terminal and is not being
restarted. Fresh smaller controls isolate another positive gap:
an indexed inner case with an outer live recursive IH fails native witness
recovery at 263,966; the same body without the recursive call (70,197) and an
independent inner Nat case (78,573) both complete. A functional recursive field
with dependent type arguments also rejects at 2,637 after ordinary compilation.
These valid unsupported programs remain positive obligations, not semantic
negative tests. See [source102 trial evidence](evidence/2026-11-07-recursive-function-graphs/qualification-progress.json).
The now integrated source103 witness-context extension completes the nested-index
positive at 162,142 contractions. The old Native81-only receiver checks its graph
in 64,600 transitions. A real generic `Acc Nat LT` descent with a relation proof,
a dependent list argument and a Pi tail now produces its graph (359,125 source
contractions); a general cons-branch consumer also compiles (828,518) and checks
in the old receiver (153,501). Scoped O2/SAN qualification passes, including ten positives, nine semantic
negatives, exact replay and three source cycles. The original `@quickSortAcc`
has reached `elaboration_graph_finish_v1` native witness checking. It saved a
pending artifact at 10,000,000 contractions and is resuming that exact artifact
with the same source103 binary; it remains unconfirmed. See [witness-context pins](evidence/2026-11-07-recursive-function-graphs/witness-context-trial.json).
The now integrated source104 native type-value extension also completes a dependent functional
recursive position with a general branch consumer (82,226 source contractions,
15,220 transitions in the old Native81-only receiver), plus named/opaque calls
with closed nominal type arguments. Thirteen positives, ten semantic negatives,
exact source-free replay and three source cycles pass O2/SAN. Corrected O2 C
checks cover 35 construction boundaries, including 162/769/4 context allocation
fault points; corrected SAN C also passes. The harness correction preserves
exhaustive atomicity/retry at every failure index and full native checks at
nominal/first/middle/last points for the three expensive context probes. Source103 pending work rejects preserving
output, then source-deleted explicit-fresh reconstruction succeeds and produces
byte-identical completed native Acc artifacts. The two preserved archive length
programs still reject at 77,889; a minimal member control isolates an E5f label
API gap (`G.nil` rejects at 15,997 while `G.case0` completes at 42,648). Archive
programs remain unmodified and unqualified; this is not a semantic negative.
See [source104 trial pins](evidence/2026-11-07-recursive-function-graphs/type-values-trial.json).
Fresh practical milestone: the preserved original `@quickSortAcc` source103
continuation completes at 12,732,198 cumulative contractions. Its 176,222,755-byte
artifact checks in the old Native81-only receiver in 4,653,451 transitions. The
current source104 default build independently recompiles the original 60-statement
library at 624,013 contractions and the generic Acc branch consumer at 828,518;
its completed Acc artifact matches the source103 native bytes. From the current
provider artifact, actual `@append` and `@partition` compile at 100,167 and
2,629,637 contractions, then check in that old receiver at 77,460 and 1,044,767
transitions. Their temporary request sources were deleted before those checks.
The isolated source105 deferred-code trial now compiles original
`@accessibleSucc` / `@natAccessible` from the source104 provider in
435,653 / 1,700,629 contractions; three small returned-code/constructor-code/latent-recursion
controls also compile. All three graph/witness controls and both original
helpers pass the independent Native81-only checker (original helpers:
212,085 / 666,595 transitions). Source106 also compiles original `@measure`
in 274,756 contractions and independently checks it in 152,347 transitions.
Its opaque computed-case control passes, while inline/constructor controls
expose unfinished code normalization/no-event continuation handling.
The isolated source107 correction uses the existing common normalizer once
for an unresolved computed case, retains its genuine normal-form tag, and
resumes no-event concrete cases through the existing continuation. Six generic
constructor/witness controls now compile, including nested opaque cases,
Pi tails and constructor contexts. O2/SAN regressions and 38 fault boundaries
are in progress on immutable trial inputs.
Source107 is now integrated; sanitizer C construction, 12/5 values, readback
and compilation checks pass, as do the 13/10 recursive SAN controls. These earlier trial observations remain distinct from final
acceptance; see [wrapper trial pins](evidence/2026-11-07-recursive-function-graphs/wrapper-trials.json).

The wrapper `@quickSort`, original graph/content consumers and final same-source
qualification remain open. See [practical evidence](evidence/2026-11-07-recursive-function-graphs/original-recursive-graphs.json).

 Recursive Acc acceptance, captured/computed
discriminants and fixed/computed/repeated index patterns remain open.
Original graph/content consumers, archive parity and independent C realization
are also incomplete.
Completed source92 facts/readback work at source93; stale pending92 rejects
without changing prior output. Supplemental O2/SAN import/reexport controls
pass with the implementation inputs unchanged; their fresh logs are pinned in
the call114 record.

### Assessment

- 2026-11-23 agent fixed-index graph decision: current source120 still
  rejects the automatic `Tag false` graph with an operational failure, while
  the original function and explicit self-dependent witness admit. The graph
  split cursor only accepts distinct earlier index binders. Extend a separate
  source121 prototype using common free-closure/pattern matching over the
  actual index telescope. Share constructor-disjoint classification with the
  ordinary match owner; unknown mismatches must not be treated as unreachable.
  Lower generated witnesses through the existing match/refinement pipeline
  and retain complete native schema/witness admission. This is a staged
  implementation decision, not a new equality rule or completed E5c gate.
  Keep source120 long proof runs and all their implementation inputs frozen.

- 2026-11-23 agent reconstruction decision: source120 fresh human inputs and
  O2 affected regressions pass, but old117 imported pending `--fresh` retains
  its inline proof-bearing plan and exceeds120s. Implement an isolated
  reconstruction trial using the same parser over retained source tokens,
  preserving nominal declaration seals and construction origins. The compiler
  owner extracts retained native rows from the old plan; ordinary checking
  revalidates them. Reuse the existing source-seed parser path and lexical
  import references; do not normalize proof metadata or merge nominal worlds.
  Keep running source120 theorem/qualification inputs frozen. The implemented
  trial uses a single token pass to remap import occurrences, preserves required
  rows for ordinary checking, and matches direct bytes for indexed and imported
  graph/Act clients. Review caught and restored the existing workspace root-kind
  and dependency guards; both readable malformed cases now reject atomically.
  Both full72-command O2/SAN scopes and152 allocation cuts pass. The parser
  header now uses module declarations and a forward compiler reference; O2
  bytes and SAN text/rodata remain equal, and fresh final-header SAN controls
  pass. The trial remains unaccepted; original full proof gates stay open. See
  [scoped qualification](evidence/2026-11-07-recursive-function-graphs/import-reference-reconstruction-qualification.json).

- 2026-11-21 localized content trial decision: original content compilation
  reaches `partition_lower_content` and rejects at1,545,839 contractions after
  47 admitted rows. A small constructor-index/context fixture rejects with
  inferred and explicit motives. The current refinement builder only accepts
  a non-indexed constructor in the final index position; the source uses an
  indexed constructor in an earlier position. Extend that existing builder in
  a prototype, using its ordinary checked type-code functions and exact scope
  mappings. First qualify one constructor-pattern anywhere in the telescope,
  then checked defaults for omitted incompatible branches and the original
  helper. No equality assumption, new native rule or theorem-body rewrite.
  The first trial admits the indexed-pattern execution control and explicit
  dependent motives, but the original helper still rejects. Removing immediate
  `::` guidance isolates unhinted motives whose result depends on a constructor
  field. The trial now retains the typed scrutinee in hint planning and reuses
  `ir_pattern_match` for scoped field substitutions before the existing branch
  preimage operation. Original lower/upper helpers and ten regression groups
  pass O2/SAN; this remains an unaccepted prototype. Keep the unspecialized
  candidate and native admission. The next rejection is
  `partition_content_steps`; inspect the failing owner/judgement through an
  untrusted diagnostic of its saved residual before changing another rule.
  Diagnostic exports contain ordinary terms only, never assurances. Exhaustive
  builder fault runs restart after removing zero-allocation logging overhead;
  all3992 actual allocation cuts per configuration remain required.
  A source114 residual diagnostic rejects at `elaboration_match_refine_v1`
  in the nil-only `sized_contents` elimination, with no graph-schema query.
  The minimal `nullary_pattern.p` also rejects at12,951 contractions. Isolate
  the zero-ambient-parameter guard in a separate source115 trial while keeping
  source114 implementation/fault inputs frozen. Accept this explanation only
  after independently checked control and original-source evidence.
  Guard-only source115 still rejects the explicit motive at `proof_u_v1`:
  with no ambient Pi, its actual fiber may be a value type rather than a
  computation type. Trial116 checks that fiber first and selects the ordinary
  F/U construction from its judgement kind. The unhinted control's constant
  `P nil` inference is valid and is not evidence of a general inference bug.
  Trial116's explicit motive now compiles at39,566 contractions and passes
  independent Native81 checking at6,791 transitions. Guard-only115's original
  run reaches the following `partition_content` at4M with50 admitted rows;
  this is still pending, not complete/native-admitted content. Trial116 checks
  the unchanged original tail against the completed same-world114 provider.

- 2026-11-22 agent staging decision: the completed content-helper artifact
  exports its four local definitions. `compile_output` flattens dependency
  facts; imported names such as `Nat` survive as source-view items with exact
  completed descriptors, rather than necessarily as separate public modules.
  The next source's
  `#import Nat` therefore rejects as a missing supplied import; this is an
  input-assembly error, not a theorem or kernel failure. Avoid loading separate
  copies of nominal worlds or changing transitive-import language policy.
  Build an inert prototype client that explicitly exports requested existing
  names and recorded imported bindings from one loaded bundle, retains that
  entire bundle as a dependency,
  and rejects ambiguous names. Qualify identity-preserving downstream use and
  native admission before continuing the unchanged original graph-content tail.
  Superseded after the small integration check: a value-only view admits
  natively but loses the lexical origin required by a later public `@use`.
  Reject a new metadata/presentation protocol solely for staging. The existing
  ordinary form `#import Nat; Nat := Nat;` already re-exports the exact imported
  value and origin; a downstream graph/Act client passes. Rebuild the helper
  interface with those ordinary aliases, preserving every original theorem
  body. This is a changed export interface, not reuse or credit of pending work.

- 2026-11-22 agent staging decision: while the original graph-content and
  Sorted continuations run, compile the distinct original ordinary-result
  proof prefix through `quick_sized_content_result` against the same completed
  public helper provider. Preserve its bodies and constraints. Stop before
  measurement-family consumers. This advances another required theorem,
  without replacing either graph-content or Sorted gates. After its native
  admission, extend the independent ordinary-result test module with the exact
  original `measurement_contents` declaration and remaining original bodies.
  This supersedes waiting for the graph module before testing that distinct
  result theorem. Its private family is not equated to the separate
  graph-content module's family; final combined-source qualification must use
  one declaration.

- 2026-11-22 agent staging correction: the independent ordinary-result tail
  rejects at `quick_measured_content_result` after3,806,803 contractions. Its
  two separately loaded binary providers each embed the base nominal world;
  `artifact_load` does not link supplied imports into binary decoding and
  declaration decoding creates fresh objects. Do not equate these worlds by
  names, shapes or hashes. Rebuild the result prefix with ordinary same-name
  aliases and use one public artifact for both base values and the theorem.
  The terminal direct-elaboration fallback alone does not identify a kernel
  defect. Confirm the assembly explanation with the unchanged original tail
  against that single provider before attributing its failure.

- 2026-11-22 agent compatibility diagnosis: the actual QuickSortAcc
  case1 schema has23 fields, including two accessibility results and two
  opaque down-call graph premises. The legacy17-name header is padded with6
  leading index placeholders; its `*leftGraph` then refers to nonrecursive
  field18, while real recursive fields are16/20. Keep the uniform call
  observations and IH checks. Test an explicit21-name consumer header that
  names the four added observations; preserve every generic theorem statement
  and proof expression. This is an agent compatibility trial, not approval of
  a new language rule or a weaker theorem. First check the corrected failing
  branch against its exact type, then freshly compile the updated source;
  a modified diagnostic term does not resume or credit old source work.
  The corrected branch now completes55,104 diagnostic contractions and passes
  4,259,917 independent Native81 transitions under its explicit context.
  The fresh whole-source graph-content run subsequently rejects during native
  admission at13,300,983 contractions; its frontier is under inspection.
  The fresh Sorted run subsequently terminates pending at64M in `quick_sorted`;
  its prefix through `quick_all` independently admits. Neither whole theorem
  is yet admitted.

- 2026-11-22 agent consumer-update trial: the checked schema records
  `down l lb` and `down r rb` as opaque calls, each with an actual access
  result and graph premise. Name those four fields explicitly in the legacy
  QuickSortAcc case headers. In `quick_sorted`, pass the recorded access
  results to `quick_all`; its graph premise already refers to those values.
  This supersedes the initial header-only/exact-expression trial solely for
  those two argument references. Every authored theorem statement and generic
  quantifier, the other proof expressions and the frozen archives remain
  unchanged. Keep legacy failures as compatibility evidence. A diagnostic
  reheadered branch computes through the common driver; independent Native
  admission and then fresh whole-source compilation remain required. Do not
  infer judgemental equality from an opaque graph premise.

- 2026-11-22 agent E5c refinement trial: a constant explicit fixed-index
  motive independently admits, while the self-dependent explicit motive
  `G self (f self)` rejects; an ordinary conditional type-code function
  already proves the latter with Native81. Test a generalized result motive
  in the existing index-function builder, returning functions over the
  remaining index telescope and selected discriminant. Keep one branch
  construction algorithm and ordinary checking; add no Core/HOTT rule.
  Isolate source117 in a new prototype and retain source116 qualification
  inputs. Start with non-indexed constructor patterns and verify dependent
  tails, source cycles, semantic negatives and rollback before integration.
  This is a prerequisite trial, not automatic fixed/repeated/computed graph
  support or a completed E5c gate; those delivery obligations remain open.

- 2026-11-22 agent native-claim diagnosis: the updated graph-content proof's
  rejected List-factory claim is a premise of `proof_extract`, then datatype
  signature/schema/code formation inside a generated type-code lambda.
  Its declared subject is the reduced return, while the recorded producer
  subject is the factory application. Minimize with a type-indexed case whose
  motive uses a polymorphic List factory, and locate the descriptor producer
  before changing it. Preserve strict native claims; use existing checked
  subject-reduction operations if a producer needs reduction. Do not globally
  reinterpret `proof_normalize` or bypass a descriptor's original certificate.
  Ancestry now identifies the enclosing permutation-family formation
  (`nil/keep/swap/compose`). Small fresh and imported graph/List controls
  independently admit, so plain List-factory use is not a reproducer.
  An external-request diagnostic reaches4M source contractions without an
  inferred-descriptor normalization input; this does not cover the later
  failure or conversion-internal requests. Continue diagnostic work from that
  saved state with a normal-form-step observer. Keep it separate from the
  practical theorem runs and give it no compilation-progress credit. A fresh
  standalone `@quickSortAcc` control subsequently compiles and independently
  admits, separating graph generation from the dependent proof consumer. No
  semantic patch is selected from these observations alone.

- 2026-11-23 agent source-exposure trial: the small imported fixed-index
  motive captures a detailed descriptor in `ir_elaboration_normalized_context`
  before strong normalization; the inline control compiles/admit in0.6s,
  while the imported regular source116 control exceeds120s. That timeout is
  not a terminal logical rejection. Try head exposure before elaboration and
  let existing typed operations perform checked normalization. Isolate the
  change as source118 over the qualified source117 trial, retaining Native81
  and all accepted395 inputs. Test the minimized imported case and affected
  computed branch/motive consumers before choosing whether the trial suffices;
  do not infer complete original proof acceptance from it.
  Focused O2/SAN checks pass, but the existing `constructor-context` graph
  value control rejects at250,617 contractions. Reject head-only exposure as-is
  and stop its two long proof trials for this verified regression, not an
  observation timeout. Test source119: head-expose source, elaborate it, then
  use the existing native `proof_reduce` for value/computation subjects.
  Preserve checked type normalization and original descriptor certificates;
  restore the constructor-context case without weakening its expectation.
  Source119 still rejects that case at251,099 contractions, so it is also
  unadoptable. Supersede both normalization-strategy trials with source120:
  keep the original strong-normalization algorithm and stage typed imports
  outside source code. The parser currently embeds the supplied descriptor
  directly in every imported source occurrence (`module.c:import_name/atom`).
  Give human-source imports ordinary lexical declaration references and retain
  their original descriptors in the existing source/import environment.
  Reuse the source view's import result association and existing binding terms;
  pass that initial environment in the versioned compiler task after checking
  all retained inputs. Preserve artifact imports, nominal origins, ordinary
  source syntax, Native81 and one parser. Qualify source cycles and native-only
  receivers explicitly; no source120 adoption is implied by this decision.

- 2026-11-22 agent compatibility decision: source116 changes match/context
  inference, so repeat the25 preserved public archive fixture prefixes while
  the original proof continuations run. Use the existing audit unchanged with
  a3M bounded source budget; preserve archived bytes and distinguish pending,
  logical rejection and parse errors. This updates E5f gap accounting and
  does not claim old witness-packet API parity.
  Fresh results match source113's completed audit:6 native-admitted fixtures,
  15 logical rejections and4 parse/name stops. All15 rejection frontiers are
  now measured. Separate curried and callable-map controls pass native checking
  after only graph constructor spelling/field-order translation. Keep this
  source-interface distinction explicit; do not infer missing type theory or
  change accepted graph-label policy from it. See
  [current audit and localization](evidence/2026-11-07-recursive-function-graphs/archive-public-graph-audit-source116.json).

- 2026-11-21 continuation decision: the preceding goal work made progress by
  qualifying the corrected test and building a public archive audit; the
  terminal default result is now recovered. Expired temporary artifacts require
  an explicit new reproduction, not a speculative source restart or claimed
  continuation. Keep original theorem bodies and native admission. Stage the
  independent content helpers before their Acc/QuickSort graph consumers, using
  explicit imports from the reproduced same-world provider; this advances an
  existing E5f requirement without waiting for every Sorted theorem.

- 2026-11-09 agent archive-audit decision: while the original continuation
  runs, qualify the 25 preserved packet fixtures on the unchanged source113
  compiler. Keep original fixture bytes intact; add ordinary `@f` requests
  and `#Act` result equalities from the 75-row inventory in separate inputs.
  Record parse/rejection/pending frontiers separately from successful native
  admission. This checks the current public producer/result path; it does
  not claim parity with the archived optional packet API itself.

- 2026-11-09 agent continuation decision after the 12M frontier: keep native
  schema/witness checks mandatory and preserve the original source. The
  smaller diagnostic confirms productive witness checking after the fixed
  lookup, without identifying a semantic rejection. Continue the same113
  snapshot with a 24M work cap to reach the original proof consumers; earlier
  original graph costs are sizing references only. Do not restart source,
  import the historical112 prefix as current work, skip witness admission,
  or claim that a larger budget proves termination or theorem completion.

- 2026-11-09 agent integration decision within the active implementation task:
  adopt trial157's returned-premise-first descriptive lookup after all nine
  scoped O2 groups and the same SAN scope plus three builder groups pass.
  The builders cover 5,301 isolated allocation failures; invalid/blocked
  producer guards remain effective. Pending112 rejects without mutation,
  source-deleted fresh rebuilding equals direct113 bytes, and an old completed
  provider supports a new113 client checked by the independent Native81
  receiver. Diagnostic Pi lookup time drops from 1.90s to 0.00006s for the
  same 20,000-contraction sample; this is not a production benchmark or full
  proof completion. Change source policy to113; leave native rules/profile81
  and artifact schemas fixed. Trial's original suffix is terminal pending at
  4M work, so E5/E6 remain open. See [trial evidence](evidence/2026-11-07-recursive-function-graphs/principal-proof-lookup-trial.json).

- 2026-11-09 continuation audit: the previous turn made progress by freshly
  qualifying the boundary controls and resolving the stale live-run report.
  HEAD and the source112 baseline are unchanged; no compiler remains live.
  Next isolate the saved `quick_all` frontier and measure the implicated
  operation before adding large work fuel or changing a semantic mechanism.

- 2026-11-09 measured next trial: 20,000 diagnostic contractions from the
  saved 20M suffix take 5.68s; ten Pi codomain inquiries account for 1.90s
  inside `ir_proof_find`. This run skips checkpoint validation and publishes
  no results; it is performance diagnosis, not proof admission. The shared
  finder currently visits the guard of `proof_require(guard, result)` before
  its returned proof. Try visiting the returned premise first, retaining the
  same DAG memo, complete logical search and independent native validation of
  both premises. This follows the existing require rule's conclusion and adds
  no evaluator, proof cache or QuickSort-specific logic. Compare the identical
  residual and qualify guard rejection, blocking and allocation faults before
  adoption. Do not infer that this removes every source-work bottleneck.

- 2026-11-08 agent integration decision: adopt the trial155 source-parameter
  completion and isolated opaque branch alias within the active implementation
  task. All nine scoped O2/SAN groups pass. The full unchanged original prefix
  through `partition_ordered` compiles in 13,023,225 source contractions and
  passes old Native81 admission of every obligation (2,557,878 transitions).
  This justifies the incremental shared-owner change, not complete E5/E6 or
  universal computed/captured refinement. Keep the constructor-valued capture
  probe as an explicit remaining case; retain unchanged native admission,
  canonical schemas and ordinary human source. Native81 stays fixed; source
  policy112 rejects incompatible pending110 while completed facts remain valid.

- 2026-11-08 agent next trial decision: keep the integrated typed-observation
  boundary algorithm. For the isolated source-view gap, reuse the datatype
  owner's uniform leading-field test and Core's capture-aware abstraction to
  complete omitted motive/branch parameters from the actual checked fiber.
  Submit the resulting full induction to unchanged native rules. Keep the
  archived opaque `case0` spelling as a graph-owner source alias for its unique
  canonical `call` constructor only; do not rename native schemas or match
  arbitrary datatype labels by position. First qualify the unchanged minimized
  proof, full-form controls and wrong-index/foreign-family negatives before
  returning to the original theorem. This is an agent trial, not adopted code
  or a user-approved new language principle.

  Trial155 now passes five new positive programs, six semantic negatives,
  exact source-deleted replay, three source cycles, an artifact-only client
  and 134 allocation failures/retries. Its unchanged original comparator
  fragment also checks in the old Native81 receiver (5,783 transitions).
  Trial154's original theorem dependency closure reaches native admission at
  2M source contractions, beyond production110's synthesis frontier; a resumed
  run exhausts its 1M validation budget before further source work. This is
  progress, not a completed theorem. Keep the [patch and qualification
  record](evidence/2026-11-07-recursive-function-graphs/match-parameters-trial.json)
  unadopted until the full original prefix finishes. The integration decision
  above now supersedes that trial-only status. Scoped O2 (264.7s) and
  SAN (662.6s) now pass the same nine match/context/constructor/datatype/graph/
  source/compilation groups. The full prefix's 6M checkpoint is in native
  admission of `partition_all`; continue that same saved artifact with enough
  validation budget, rather than restart its source.
  Additional fresh generality probe: replacing the captured variable by the
  constructor value `Bool.true` still rejects the short motive; its explicit
  full-form control compiles. Raw member syntax and canonical native index
  terms differ, so syntactic abstraction alone does not establish full
  computed/captured refinement support. Retain that limitation; investigate a
  typed parameter view through shared elaboration if required by the original
  consumers, rather than add shape guesses or special-case Bool constructors.

- 2026-11-08 next barrier after independent `partition_all` admission: the
  saved 50M checkpoint remains in `partition_ordered` result discovery, with
  nested `result_callee_v2` inquiries for the dependent `PartOrdered.parts`
  constructor. The Pi hint owner currently declines every argument-dependent
  codomain, forcing full prefix/body synthesis as fallback. This is a measured
  frontier plus a code observation; the amount of duplicate work is still a
  hypothesis. Agent trial: check only the actual argument against the formed
  Pi domain, instantiate/re-form its codomain through the existing shared
  checking/type machinery, and retain both producer/argument dependencies.
  This supplies a type hint, never a proof that the original call/body is valid.
  Compare identical theorem clients and retain existing semantic negatives
  before adoption. Trial152 does not improve the measured 2M frontier, so defer
  it. The inspected comparator classifier has one canonical `call` constructor
  with two fields; the archived proof expects a specialized `case0` view with
  its first argument captured. Investigate shared parameter/motive completion
  and the archived source view before choosing a compatibility implementation.
  Preserve canonical origin/schema identity and full native branch validation;
  arbitrary positional label matching is not a solution.

- 2026-11-08 continuation audit: the previous turn was progress: comparison
  evidence changed the selected boundary design and exposed the sequenced
  wrapper. Fresh inspection confirms the same HEAD, all 388 production pins,
  and no live comparison process. Agent next implementation decision: derive
  an observational code projection from linked native typing operations.
  Case markers retain explicit descriptive keys and shared IH-role metadata;
  callable F/EXTRACT boundaries remain opaque. Normalize and apply only this
  code through the existing common driver, with metadata outside beta. Reuse
  the existing projection traversal for executable and observational outputs;
  do not add a host reduction loop or repeated full-history search per call.
  This refines the staged-view proposal; it is not a new user design principle.

- November 8 comparison decision: reject trial143's normalized projected-code
  shape test as the next implementation: direct helper exposure works, but an
  intervening named wrapper hides the case and partial results discard expansion
  metadata. Typed-premise traversal (trial146) also handles the wrapper;
  preserving partial planning data (trial147) handles the partial helper without
  changing its canonical schema. Select this typed-observation direction for
  the shared-owner integration, subject to the remaining qualification gates.
  Fixed root arguments, used IHs and F/EXTRACT keep their call boundaries;
  executable exposure still uses common computation. This supersedes the
  preceding trial143 implementation choice below. It is an agent decision
  within the active task, not user approval of an exact algorithm or all cases.
  Adoption is explicitly deferred for trial147 itself: its manual cursor stops
  at native bind/return sequencing. Reuse the shared staged computation view
  with retained typed provenance and resumable computation for that case; do
  not grow a private graph evaluator or waive the failing forwarding wrapper.


- November 8 earlier locality trial decision (superseded by the comparison): retain each completed
  helper's already projected code and its callee registry as descriptive
  private planning data. Normalize executable code with the existing common
  driver; inspect only the resulting typed case, its actual argument mapping
  and shared recursive-IH description. Expose an unused-IH case when its
  discriminant is not a fixed root argument. Reuse the existing pending-code
  continuation and case splitter, including inner named-call boundaries.
  Native schema/witness checking remains mandatory. This is an agent trial
  within the existing restoration goal, not a new user-approved principle.


- November 8 continuation audit: the preceding goal turn made progress:
  source109 generalized recursive IHs were integrated and qualified, original
  QuickSort graphs and the generic append proof passed independent checking,
  and the next graph-interface gap was minimized. Fresh inspection confirms
  all 388 recorded input hashes and no live preceding trial. Continue the
  same full objective; no new user design principle is inferred from resume.


- November 8 archived owner comparison: its `helper_call` also retains
  typed named/opaque calls, but a match helper is retained only when its
  instantiated discriminant is a fixed root parameter. A local computed
  discriminant instead permits ordinary typed exposure and splitting. The
  current expression `call_view` uniformly records every named call. Agent
  proposal for the next trial: restore that locality distinction in the
  shared typed plan, reusing the common normalizer/splitter and retaining
  explicit call origin; do not introduce another evaluator or infer a
  function identity from body shape. This is not yet an adopted algorithm.


- November 8 concrete next gap: the actual generated `partition` graph has
  two constructors, `case0`/`case1` (3/12 fields), whereas the archived
  `partition_all` requests three observable constructors, `case0`/`case1`/
  `case2`. The source match-domain candidate builder cannot describe the
  absent `case2`. This is graph-interface parity work, separate from the
  fixed generalized-IH defect. Preserve branch coverage and one canonical
  schema per function origin. The exact archived `graph-helper-leaf.p`
  reproduces the three-versus-two branch problem in 46,106 contractions,
  without the large QuickSort library. Inspect the archived helper expansion and the
  current explicit ordered-call plan before proposing the shared lowering;
  do not map constructors by position or add different schemas under the
  same nominal identity based on a consumer's patterns.


- November 8 correction to the classifier-alignment trial: the independent
  native alpha-only `proof_claim` control also accepts the exact saved
  classifiers (240,691 transitions). Different graph keys did not establish
  alpha mismatch. This supersedes the agent's earlier conversion-gap
  interpretation. The isolated source110 conversion trial is not adopted
  and was stopped after this counterevidence. Inspect actual schema
  labels/arities and motive-candidate construction at the terminal
  match-domain request instead; accepted source109 code is unchanged.

- November 8 localized source transformation defect: refinement generalizes
  two ambient fields (`le`, `R`) into the motive and hence each recursive IH,
  but leaves authored `*rest lo ...` calls unchanged. Supplying the two
  administrative arguments explicitly in the minimized control compiles
  (238,983 contractions). Agent implementation decision within the active
  goal: specialize the internal IH through its existing shared positive
  recursion position and the generalized ambient fields. Construct ordinary
  FORCE/application/THUNK/typed-lambda proposals; native checking must reject
  any invalid ambient argument at a child index. No new source syntax,
  equality, native rule or nominal identity inference is authorized.

- November 7 continuation audit: the preceding goal turn made progress
  (source108 integrated, scoped root O2/SAN qualified, original native graph
  nil-client independently admitted). The fresh original wrapper job is
  confirmed live again. Minimize the separate generic indexed-case motive
  issue before changing shared context builders; an adjacent authored
  expectation already supplies a possible checking path.

- November 7 `append_lower` next investigation: branch discovery currently
  checks a fresh constructor type parameter and its List field alongside
  `lo`/relation parameters over the original outer type. The exact source
  predicate binding is present. Inspect inferred-motive discovery before
  ambient-parameter generalization, using the existing shared context-refinement
  builder. This is a hypothesis, not a proved common cause or permission to
  equate distinct type parameters. See [localization](evidence/2026-11-07-recursive-function-graphs/append-lower-localization.json).

- November 7 provider provenance boundary: an imported source104 callable
  retains the pre-fix typed scrutinee lineage. Re-running source108 graph
  construction on that provider still fails at the same 8,564,954 step.
  The newly compiled source108 wrapper controls pass. Recompile the original
  library plus `@quickSort` freshly in one source108 run before judging the
  fix. Do not reconstruct missing named-call origin from old code shape.
  Separately, the failing `append_lower` lambda is source syntax (`data_declaration_v3`),
  and its exact source key is present in the environment; a native-alpha reuse
  diagnostic rejects. Thus absence of a native-function cache is not established
  as its cause. The failed branch instead has a distinct constructor type
  parameter and a List field over that parameter; context/motive refinement
  remains to be localized.

- November 7 source108 fixture decision: preserving named scrutinee calls
  restores their ordered result/premise fields. Update the two earlier inline-only
  computed-case constructor witnesses to provide those fields; their graph
  theorem is unchanged. The new tests check generic recursive/named observed
  calls and reject foreign helper origins and wrong results. This is an agent
  correction under the existing ordered-call contract, not a user-approved
  new principle. Pending policy is bumped to source108; completed Native81
  facts keep their native verification boundary.

- November 7 projection hypothesis correction: adding reduce/head/step
  principal traversal does not repair either the tiny recursive-case control
  or the opaque-sorter wrapper; that isolated trial is not adopted. A code
  walk shows the named helper already re-elaborated as an anonymous Lambda.
  Source case lowering discards its inferred scrutinee descriptor and later
  elaborates only `value.subject`. Trial retaining that exact descriptor in
  the local environment for all synthesis/checking motive candidates, through
  the existing binding/import mechanism. No shape-based origin inference or
  nominal-family merging is permitted.

- November 7 first-fault localization: the smaller source107 wrapper fails
  in `graph_scan` after 1,103,951 contractions: the selected Binder has List
  domain, but the case expects Measured (different nominal seals). Preserve
  that distinction. Agent hypothesis: code projection omits subject-changing
  conversion wrappers and loses the named `measure` boundary, routing its local
  IH through the root function. Trial typed principal-premise projection for
  reduce/head/step; native completeness remains mandatory. See [fault pins](evidence/2026-11-07-recursive-function-graphs/computed-wrapper-first-fault.json).

- November 7 continuation audit: the preceding goal turn made concrete progress
  (source107 integrated; scoped O2/SAN and original `append_all` verified).
  Both outstanding compiler sessions have now been revalidated live. While
  the current diagnostic wrapper runs, exercise the exact original general
  append Sorted proof prefix; preserve the full E5/E6 end state.

- Agent interpretation of the continuation: resolve the identified compilation
  gaps within the existing goal. Preserve unrelated work and the stated proof
  obligations.
- Agent implementation decision: retain the practical baseline while extending
  the implicated shared owners. A storage redesign neither supplies these proofs
  automatically nor requires discarding the working direct Sorted theorem.
- One descriptive typed plan retains the Pi/F telescope, constructor-row rope
  and family-abstracted witness template. Schema and witness generation consume
  that same plan. Scan/beta/split/join cursors remain ordinary terms; the row
  rope is materialized once. This is neither a new proof rule nor an evaluator.
- Align dependent domains through lexical-prefix Core substitutions. Keep
  returned callable values behind their terminal total/pure F boundary. Beta
  only executable code: substituting an entire metadata tuple independently
  freshened scope binders and severed their argument links in an earlier trial.
  Failed structural views cannot supply valid output data.
- Native branch descriptions supply constructor fields and result indices.
  Refine index/discriminant variables and dependent domains/arguments through
  common Core substitution; abstract the same dependent index telescope in the
  witness motive. Relevant captures use Core's shared dependency closure.
- Generic source lookup now uses exact construction keys; typed owners retain
  explicit scoped alpha/conversion operations. Independent alpha-equal source
  Lambdas previously selected a nearby derivation before their exact binding.
  Native checking still established valid computation, but this erased selected
  construction provenance needed for helper graphs. The exact-binding change
  passes practical checks: QuickSort work increases 0.25%, helpers 0.14%.
- Direct opaque-call rows retain the result followed by the selected callee's
  graph premise. Existing opaque `.call` and first-order Act prove completeness
  and general soundness. A shared datatype description recognizes saturated
  constructor arguments without evaluating them; original expressions remain
  in the trace and every field is checked for hidden calls. Do not unfold a
  helper to erase its trace or use blanket transparent-function eta graphs.
- Retained construction origins now connect to selected typed application
  derivations. E5d now preserves ordered call occurrences. Remaining wrapper
  exposure must use shared owner operations. Native code shape alone cannot
  select an origin. Aliases/imports reuse the selected origin; independent
  constructions remain distinct. Any new cursors/operands stay in the same graph.
- 2026-11-06 agent E5d implementation decision: test an optional descriptive
  extension of native inferred descriptors. The common native-rule elaboration
  boundary already has the exact premise descriptors, but source93 replaced
  them with claims and discarded those typed links. Retain the native operation,
  its code-contributing premise descriptors as an inert shared certificate skeleton;
  attach a named definition's retained construction origin at publication.
  Native admission continues to read only the original certificate/sequent.
  This avoids reconstructing call selection by code shape or adding another
  evaluator. Keep old descriptors readable, machine details out of `.p`, and
  qualify space/work cost and practical programs before adopting the trial.
- 2026-11-07 agent E5d trial decision: project executable code through typed
  native-rule premises, with premise roles declared by their existing semantic
  owners. Reuse native conditional constructors and the shared compute driver.
  The same owner premise roles select which typed links are persisted; other
  premises retain their native claims. The unfiltered source94 trial enlarged
  the concrete QuickSort artifact from 2,538,449 to 4,735,437 bytes. Source95
  removed unnecessary type/context lineage before adopting helper generation.
  Named-call markers carry only a closed key; their descriptor registry stays outside
  beta-reduced code, so substitution cannot alter proof contexts or origin data.
  Resolve each selected closed helper's ordinary graph request before forming
  its caller's result/premise row. The implementation is integrated; final-source
  qualification is recorded separately from the preceding trial checks.
- November 7 [archive inventory](evidence/2026-11-07-named-helper-function-graphs/archive-parity-inventory.json)
  records the historical packet driver without claiming present parity. Four
  fresh source95 samples still reject: recursive helper/curried/partial graphs
  reach graph-related work; the call-site fixture first fails parsing a module
  block projection at line 18. Restore authored graph labels/named trace fields
  and distinguish sequence blocks from selected module fields as part of E5f.
  Do not count small `.caseN` examples as acceptance of those original sources.
- Agent E5d decision, implemented in source98: continuations keep graph inputs
  separate from residual-code inputs. After recording a helper result, a case on
  that result cannot assume it is judgementally equal to the original call.
  Fill the checked witness continuation with the actual result/premise; keep
  duplicate occurrences ordered and reuse the existing split/native machinery.
  Partial factories and checked subject rewrites also need retained typed
  lineage; these remain explicit gates rather than code-shape fallbacks.
- November 7 agent E5d implementation decision: first extend the common call
  description into a one-pass symbolic leaf plan for nested calls and constructor
  fields. Keep an occurrence cursor and a shared structural-view memo; equal
  DAG nodes may still produce distinct ordered result/premise fields. Materialize
  the telescope once and close witness code with typed continuations in reverse
  occurrence order. Selected calls are never evaluated by this planner; existing
  native checking must validate every proposed schema and actual-result witness.
  The same occurrence cursor handles sequential BIND and root residual cases.
  A completed call prefix persists as ordinary IR with separate graph/runtime
  arguments. Existing split/join produces branch witnesses; a code-only typed
  continuation fills their actual observations and premises. Native checking
  establishes the result without assuming judgemental equality from a graph
  premise. Source101 now supplies their typed continuations; the remaining capture/index
  refinements retain separate delivery gates.
- November 7 agent E5d inspection: the partial-factory failure retains a typed
  Pi application whose result still has a Pi classifier. Projection leaves a
  selected helper head with a supplied prefix while scan still expects a
  Lambda for the remaining arguments. Canonical specialization must use that
  typed application lineage and stop at terminal F/EXTRACT. Namespace member
  selection currently discards code-prefix indices; constructor specialization
  also needs explicit checked treatment. Merely adding an opaque wrapper row
  would change the original constructor/theorem shape and is deferred.
- November 7 agent E5d trial decision: specialize a partial callable through
  its retained typed Pi application and the original graph/schema/witness,
  preserving its selected construction origin. Namespace projection must retain
  actual code-prefix arguments through shared native head computation. Test a
  common datatype-owner operation that applies only a prefix represented by
  the distinct leading constructor parameters in every schema. Nonuniform
  constructor result indices retain unqualified family selection. Each proposed constructor
  application needs native checking; this is not an index-equality rule or a
  graph-specific metadata flag. Adoption requires ordinary indexed namespace
  regressions, graph/factory identity controls and practical qualification.
- November 7 agent correction decision: reject the source99 namespace
  regression before integration. An unapplied ordinary function may ignore an
  argument or compute indices while still exposing a closed family. Preserve
  that existing namespace view; infer supplied constructor fields only from a
  canonical curried datatype-code prefix. Deduplicate protected binders before
  the shared lexical dependency check, and test native alpha-equivalent values
  with reused/shadowed binder objects. This adds no Core semantics or alternate
  evaluator. Returned-callable exposure and checked rewrite lineage remain open.
- November 7 agent next-step proposal: retain the expression occurrence cursor's
  unfinished evaluation context as code-only continuations. Split on the existing
  native case; apply its saved context after each branch's fields are consumed.
  Use the full residual function in the native witness motive, preserving prior
  result/premise fields and the order of later calls. Do not drop pending arguments,
  evaluate selected helpers during planning or assume a new commuting equality.
  Every reconstructed schema/witness still requires existing native admission.
- November 7 agent context trial decision: stored total/pure case observations
  expand through the existing datatype owner. Reify unfinished cursor frames as
  code-only contexts; consume native branch fields before resuming them, and
  retain the full residual function in the witness motive. An empty prefix uses
  the continuation directly. Function descriptors here are known U(Pi) values:
  explicit native FORCE is required before calls, restored heads and fibers.
  Eleven controls, including universal soundness, pass; scoped O2/SAN
  qualification precedes integration. The C fault probe now repeats its rejection
  control before every fresh runtime, keeping nominal/injected preconditions equal. Candidate normalization alone did not resolve the earlier
  field failure; no general verifier defect is inferred from its recovery cursor.
- November 7 agent priority decision: after source101 qualification, return to
  the original Acc/QuickSort graph consumer and localize its first remaining
  failure. Keep the captured/F-return/index edge cases as delivery obligations;
  do not require every one before testing practical recursion. Proposed E5e
  direction: use native recursive branch roles to connect recursive results to
  self-graph premises, and preserve unexecuted thunk code as values. Inspect
  actual descriptors before choosing the IH mapping; this is not implemented
  and grants no recursive proof rule, evaluator or unchecked witness.
- November 7 agent E5e implementation decision: retain the shared positive
  position description for each recursive field and preserve the original native
  induction motive in the typed split state. Propose recursive call rows using
  the selected root function descriptor and its self graph; native checking must
  establish the exact result equation, not assume an IH is an arbitrary call.
  Carry IH proof code under code-only beta while descriptors stay in the registry,
  and interleave witness-only IH binders through the existing continuation path.
  This first restores native structural folds and Pi tails; non-root recursors
  whose IH does not match that call remain a full-goal obligation, with no fake
  proof or semantic rejection test. No Core, evaluation or native proof rule is
  added. Inspect original Acc again after the smaller verified cases.
- November 7 agent trial correction: instantiate child witness code with the
  common normalizer before directly constructing its witness-only IH binders.
  Capture-avoiding Core substitution was correct; placing free child IH code
  under a prebuilt binding closure incorrectly left those IHs unbound. Keep the
  exact native branch result telescope. A shared batch dependency closure now
  omits only unused source-IH slots; native witness IH binders remain present.
  This lets the inner SizedList case proceed without inventing an unused
  recursive Pi-tail application. Fresh nested-index comparisons now justify
  investigating witness-only context generalization when an inner case refines
  data on which an outer IH depends. The exact failed native judgement still
  needs localization before adopting a representation change; never add those
  proof binders to public graph row parameters. Native type-code values in
  dependent call arguments need a shared inert value description as well.
- November 7 agent source103 trial decision: preserve source102 while trying a
  witness-only typed context in its existing local registry. Generalize those
  proof dependencies in native split motives and instantiate them after ordinary
  data arguments. Public graph rows keep only their existing data/result/premise
  telescope; descriptors stay outside code beta. This agent implementation decision is now scoped-qualified; it is
  not a user-approved new design principle. Test the localized
  nested-index positive before extending it to the original Acc graph.
- November 7 agent dependent-position trial decision: the rejected polymorphic
  recursive position passes a closed nominal datatype type (e.g. `Nat`) as a
  value argument. The expression walker currently recognizes only reference and
  constructor values there. Reuse the native datatype type view for zero-index
  nominal type values; do not evaluate arbitrary computed types or infer function
  origins from their shape. Native witness admission remains the authority.
- November 7 agent qualification correction: the three new dependent-context
  allocation-fault probes repeat full native theorem checking at every failure
  index, making the harness dominate qualification. Preserve exhaustive
  failure/unchanged-input/one-step-retry checks. For these three expensive probes,
  perform full independent native validation at the nominal run and the
  first/middle/last injected failures; keep all preceding 32 probes unchanged.
  The two source104 test processes were intentionally stopped for this harness
  revision. This is not a compiler failure or a timeout-triggered restart.
- November 7 agent wrapper decision: current source104 rejects original
  `@accessibleSucc`/`@natAccessible`/`@measure` at 62,092/62,100/62,082 contractions
  from the checked provider; `@quickSort` rejects at 62,108. The deepest wrapper
  work is a RETURNed Acc constructor containing a THUNK value. Extend the common
  expression walker to retain deferred code as a value: restore selected native
  named/self heads inside that code, remove planning-only IH proof operands,
  and do not add call trace events for computations that have not executed.
  Native schema/witness checking must validate the resulting closure equation.
  Then lift a computed case discriminant through that same expression cursor
  (the smaller `measure` barrier), rather than create another case evaluator.
  These are agent implementation choices within the existing goal; no new Core,
  proof rule, source syntax or function-origin inference is proposed.
- Proposed plans, result tuples and source metadata confer no proof authority.
  Retain exact function/schema/witness obligations for native admission;
  receivers need no source elaborator or graph producer. Version incompatible
  pending policy explicitly, while completed native facts remain independently
  checkable. No private authority cache or host sorting is introduced.
- First-order selected Act/equality/transport remains in scope. Broader HOTT
  coherence and a general e-graph remain deferred until a concrete consumer
  requires them; they must not indefinitely delay the original proof programs.

### Plan

- [x] E4: preserve original Acc/helpers/QuickSort and the full direct Sorted chain.
- [x] E5a: qualify explicit-origin unary schema/witness construction, public `@f`,
  import/origin controls, native-only receivers, source cycles and fault/resume.
- [x] E5b: generalized direct dependent Pi telescopes using the shared typed plan.
  Check schema and witness natively; positive dependent/captured multi-argument
  cases, alpha-renamed formals, wrong argument/result and CBPV-boundary negatives.
- [ ] E5c: nonrecursive cases with one constructor per observable branch;
  refined indices/captures, native witness checking, source/reload and wrong-branch
  negatives. No transparent-function eta fallback.
- [ ] E5d: append and helper calls; ordered result/premise fields, duplicate-call
  occurrences, shared typed wrapper exposure and canonical origin reuse. Use the
  compared typed-history observation direction; factor shared staged descriptor
  views, pass the sequenced-wrapper gate, carry partial planning data, then qualify original `partition_all` and
  `partition_ordered` before returning to the QuickSort proof chain.
- [ ] E5e: Acc/recursive graph generation and QuickSort; recursive graph premises,
  totality/effect guards, bounded saved replay and foreign-family rejection. Pin
  the original `*down`/Pi-tail descriptors, then restore smaller Nat/List and
  higher-order Acc descent graphs through the same plan.
- [ ] E5f: original `quick_all`, `quick_sorted`, `quick_correct`, content/permutation
  helpers through `quick_content_result`; preserve theorem shape and reject
  missing/changed elements and wrong multiplicities. Run producer, artifact-only
  checker and downstream client, not only small demonstration graphs.
- [ ] E5f: inventory the pre-IR archive's acceptance cases and account for every
  relevant gap; keep unsupported higher-HOTT/backend scope explicit.
- Completion: original graph/content consumers work under the common machinery;
  a direct Sorted proof or unary graph alone does not complete this problem.

## P7. Qualification and Review Handover

### Subjective (User)

- 2026-12-11, active-goal continuation, English paraphrase: retain the full
  implementation, shared staged-computation architecture, verification and
  final main-push objective. Resume from current code/process evidence; scoped
  prototype success does not replace the original proof and delivery gates.

- 2026-11-23, active-goal continuation, English paraphrase: retain the full
  implementation, verification and final main-push objective. Inspect current
  evidence and make concrete progress; a passing subset does not complete it.

- 2026-11-22, active-goal continuation, English paraphrase: retain the full
  verification and final main-push objective; partial checks do not establish
  completion. Classify progress and inspect current process/file evidence.

- 2026-11-21, active-goal continuation, English paraphrase: complete the full
  requested implementation and verification before Git main push; prior
  progress and narrow successful checks do not establish final completion.

- 2026-11-09, active-goal continuation, English paraphrase: continue the full
  plan under the common computation model and shared algorithms, with final
  verification preceding main push. This reiterates the existing delivery
  objective; it does not approve a new backend or representation principle.

- 2026-11-06, current chat, English paraphrase: deliver the careful Markdown
  implementation plan and archive copy; report when writing is complete.
- Earlier supplied requests, English paraphrase, dates unavailable: give honest
  progress and obstacles rather than silently changing targets. The pre-review
  plan records earlier implementation/final verification/scoped push goals;
  this review does not itself perform compiler implementation or publication.

### Objective (Code)

- 2026-11-22 full public-helper SAN run completes at7,220,291 source
  contractions, with independent Native81 admission at1,431,748 transitions.
  Its artifact is byte-identical to O2 and both commands have no sanitizer
  diagnostic. This qualifies the completed helper module; final graph-content
  and Sorted SAN qualification remain separate open gates.
  See [prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 full ordinary-result producer SAN completes for both the public
  prefix and original theorem tail, at8,345,413 and5,724,188 contractions.
  Independent Native81 admits their roots at2,038,040 and2,125,833 transitions.
  Both artifacts match O2 bytes exactly, with no sanitizer diagnostic. All
  three ordinary-result source/native cycles also pass at those tail counts,
  preserving source tokens and producing identical canonical artifact bytes.
  Production native dumps of the original and first recompiled tail match
  exactly (133,323,317 bytes). This qualifies that theorem relative to its
  fixed public provider; final full graph-content/Sorted combined-source
  qualification remains open. Detailed reports are linked in the
  [prototype evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 practical helper roundtrip: all three completed source116
  `.a -> .p -> .a` cycles preserve every original source token, including all
  names and constraints, compile at7,220,291 contractions each and independently
  admit at1,431,748 native transitions each. Projected source files are deleted
  before native checking. All three resulting artifact files have identical
  bytes. Production native dumps of the original and first recompiled artifacts
  are also byte-identical (87,623,982 bytes), including native sharing, binders,
  nominal objects and proof/lineage roots; human presentation is excluded from
  that comparison.
  This qualifies the completed helper module, not the full Sorted/content
  theorem chain. See [cycle evidence](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 durable source116 native-C reproduction: the original algorithm
  fixture plus a closed `sort` alias compiles at784,391 contractions and admits
  at57,327 transitions. The standalone output contains473 expression functions,
  29 branches and two pointwise fields. Existing O2/SAN suites each pass425
  commands,350 numeric inputs,15 native-reference cases,380 model faults and
  2,562 target faults; both frontend scopes pass395 selected failures. No
  sanitizer error occurs in the saved records. The backend code is unchanged;
  reports and executables now live in the durable workspace. These scopes do
  not complete full E5/E6 or accept the prototype. See
  [fresh execution and delivery paths](evidence/2026-11-07-recursive-function-graphs/native-c-qualification-progress.json).

- 2026-11-22 fresh terminal recovery at unchanged HEAD/source113 pins:
  source114's corrected O2/SAN harnesses each pass all3992 real-builder
  allocation failures, preserve the previous output and reproduce exact bytes
  on retry with independent Native81 admission. Source116 passes53 inherited
  plus27 nullary-specific commands per configuration, including execution,
  nominal/coverage/result negatives, exact replay, three source cycles and an
  artifact-only client. These are prototype scopes; source114 fault coverage
  does not establish source116's changed-builder qualification. The unchanged
  original source116 tail is terminal pending at4M; no full content success.
  See [prototype progress](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json).

- 2026-11-22 source116 follow-up: all564 changed-builder allocation cuts and
  five context-consumer groups pass per O2/SAN configuration. A test-runner
  argument error stopped `match_parameters` before it invoked the compiler;
  its corrected invocation passes, with the failed invocation retained in the
  evidence. Independent Native81 admission of the extracted compiled prefix
  passes all108 rows at1,119,565 transitions, including both content helper
  descriptors. The final authored expectation is excluded from that prefix
  and remains pending after5M source work; no full module success is claimed.

- 2026-11-21 recovered terminal qualification: handle79954 exits0 for full
  `make -j2 check`; the unchanged Makefile contains112 default targets, and all
  current395 input/four root binary hashes match. Its temporary detailed log
  expired; no duration/transcript is reconstructed. Explicit original full
  Sorted/content stages and final SAN are outside this default result. See
  [qualification record](evidence/2026-11-07-recursive-function-graphs/source113-default-o2-qualification.json).

- 2026-11-09 prototype160 execution qualification passes O2 and ASAN/UBSAN:
  350 fresh numeric inputs across identity/map/pointwise/lazy/actual QuickSort,
  15 native-reference cases, 380 model allocation failures, 2,565 target
  allocation failures, deterministic emission, absent-provider execution,
  unknown-owner/foreign-result/forged-sibling/corruption rejection and I/O
  failures. Source113 freshly reproduces the exact tested export bytes at
  2,721,802 source contractions. Subsequent161 frontend initialization-failure
  cleanup passes 395 selected real-CLI allocation cuts and exact retry/output
  preservation in both builds. The backend remains an unaccepted prototype;
  this is not full E5/E6 completion. See [execution qualification](evidence/2026-11-07-recursive-function-graphs/native-c-execution-qualification.json).

- 2026-11-09 full default O2 at source113 stops after 930.8s at
  `tests/abstraction.c:140`: the test required raw conditional planning to
  block when an unrelated guarded candidate preceded the returned body.
  Fresh isolated O2/SAN diagnosis instead observes planning DONE and final
  native admission BLOCKED, with no result accessor success. A separate
  sole-candidate blocked domain still blocks planning. The complete producer
  is retained; the observed failure is a stage/order-dependent test assertion,
  not a demonstrated engine guard bypass. The test refinement also retains
  all 146 allocation-failure and source-free replay controls. The accepted
  revised test passes O2 and ASAN/UBSAN; the full default O2 rerun remains
  active. [Current395 pins](evidence/2026-11-07-recursive-function-graphs/source113-current-verification.json)
  differ from the historical integration only in that qualified test input.

- 2026-11-09 prototype159 first execution: one model now supplies inventory
  and C emission, replacing the old standalone classifier. Shared native
  positive-position descriptions build finite direct/pointwise IH closures.
  After fresh admission of every provider obligation, actual QuickSort emits
  476 expression functions (143,341 bytes of C), builds using only generated
  C plus the target runtime, and computes five fresh empty/duplicate/reversed/
  mixed inputs correctly. Three separate identity/map/two-argument pointwise
  controls also execute. `nm` finds no Core/kernel symbols. This is an initial
  unaccepted prototype result; differential, semantic/resource negatives and
  sanitizer qualification remain required. See [first execution](evidence/2026-11-07-recursive-function-graphs/native-c-first-execution.json).

- 2026-11-09 historical pre-emission inventory, source112 inputs unchanged: a freshly compiled
  `List Nat -> List Nat` export of actual QuickSort passes independent old
  Native81 admission (2,558,069 transitions). The isolated native-C inspector
  reports 410 executable nodes, 8 distinct nominal families, 17 inductions
  and 2 pointwise recursive fields with maximum arity 2. Input graph count
  and artifact hashes stay unchanged; a forged required sibling rejects.
  This was inventory only: the runtime had object-compilation coverage and
  no emitter/executable had yet been delivered. The first-execution result
  above supersedes that status. See [inventory evidence](evidence/2026-11-07-recursive-function-graphs/native-c-inventory.json).

- 2026-11-08 downstream inspection at source112's 395 pinned inputs: the
  default build has compiler/Solve/certificate/source-inspection clients, but
  no C emitter. The archived structural backend emits C functions per shared
  Core node and uses a separate lazy closure runtime; its Oracle views are
  incompatible with current native terms. Its `acc_frame` native example
  explicitly retains hand-authored target roles and is not a general compiler.
  Current native datatype branch/positive-position APIs already describe
  ordinary and higher-order recursive fields without evaluating source.

- The fresh work in this review is inspection, hash comparison, preservation,
  archive smoke execution and documentation. Current-code qualification is
  linked above with exact pins; its logs are retained, not recreated here.
- [Artifact contract](STRUCTURED-ARTIFACT-FORMAT.md) describes implemented wire
  layout. [Preceding codec guide](IR-ARTIFACT-SYNTAX.md) describes diagnostic/legacy
  text. Neither implies that machine records are human source requirements.
- Fresh review checks cover archive manifests, 341 unchanged active inputs,
  seven SOAP problems, local links and scoped whitespace. Full final delivery
  is not claimed; the linked review record separates fresh checks from history.

### Assessment

- 2026-11-22 agent retention decision: historical backend execution evidence
  remains valid for its pinned scope, but expired temporary files leave no
  current standalone delivery artifact. Recreate the actual QuickSort export
  with source116 and the completed same-world provider in the durable build
  workspace, then rerun the existing native-C O2/SAN qualification unchanged.
  This resolves the missing deliverable; it does not replace the original
  Sorted/content gates or imply acceptance of the backend prototype.

- 2026-11-09 agent test decision after direct O2/SAN evidence: update the
  abstraction control to check blocked producer admission even when conditional
  construction can finish, and add a sole-candidate domain that must block
  construction. This strengthens the observable guard test and removes its
  accidental dependence on dependency-query order. No engine, source profile
  or native policy change is required. Preserve source113's live continuation;
  rerun the affected test and the incomplete full default suite.

- 2026-11-09 continuation audit: the previous turn made implementation
  progress by integrating and qualifying source113's common proof lookup.
  Its original Sorted continuation is freshly confirmed live. Keep its source
  fixed while advancing the independent required C-delivery prototype. Factor
  one executable-node model for inventory and emission; use native branch and
  positive-position descriptions to construct ordinary finite IH closures,
  with an explicit recursive function binder instead of hand-authored Acc
  roles. Freshly admit the complete provider before selecting an export.
  Generated C must call target functions on actual new inputs, preserve lazy
  operands and nominal seals, and link no Core/type/proof interpreter.

- 2026-11-09 agent validation decision: compare generated execution with the
  existing common computation driver and native Pi/CBPV/datatype equations,
  using the same admitted entry and explicit nominal numeric ABI. This is a
  frontend reference path for testing, not an evaluator in generated output.
  Keep ABI selection in one description shared by emission and reference
  construction; do not add a sorting implementation or infer source identity
  from function shapes.

- 2026-11-08 agent downstream proposal while the original Sorted process
  continues: prepare an isolated prototype that selects freshly admitted
  native exports and lowers executable Lambda/CBPV/datatype terms into native
  C calls. Reuse the datatype owner's branch/positive-position descriptions;
  preserve nominal seals and lazy operands. Keep classification/proof operands
  in the compiler and generate no runtime Core/type/proof interpreter. First
  inventory actual reachable owners in an admitted `List Nat -> List Nat`
  QuickSort export. Do not restore the legacy Oracle layer, reuse hand-written
  sorting bodies, change `.a`, or treat earlier fixed native examples as a
  generated backend. The original proof continuation retains priority; E6
  stays open until independently built C computes new actual inputs, native
  differential/negative/resource checks pass, and its final source is pinned.

- Agent decision: finish the review without restarting completed expensive proof
  runs. After remaining code changes, qualify one final source/diff set across
  all delivery paths. Relevant focused checks precede broad requalification.
- Standalone C must compute selected actual results from admitted typed exports
  using native target calls. It must link no source parser/elaborator/proof
  engine, host-sort input, or embed expected answers. The documented prototype
  profile now passes these execution gates; full E6 delivery remains unfinished.
- Preserve prior outputs on read/check/write errors. Stale pending policies,
  malformed files or unsupported source roots must fail with useful diagnostics.

### Plan

- [x] Review handover: validate seven SOAP problems, local links, scoped diff,
  unchanged source/test/build pins and archive provenance; save fresh results.
- [ ] E6 source contract: first compile each intended source program and admit
  its native claims successfully; then run three completed-artifact/source/
  recompiled-artifact cycles with successful compilation and native checks on
  every cycle, preserving actual results and the intended theorem. Check
  original names/`::`, nominal
  and alias distinctions, dependent scopes/imports, full recovered-source Sorted
  recompilation and absence of machine administrative syntax in emitted `.p`.
- [ ] E6 artifact contract: exact relocation/sharing, distinct declarations and
  witnesses, independent admission, source-free new facts and compatible resume;
  wrong phases/dependencies/witnesses, corruption and stale work reject.
- [ ] E6 practical contract: fresh original Acc/helpers/QuickSort/common-proof/
  direct Sorted/graph/content chain and semantic negatives in O2 and affected
  ASan/UBSan, pinned to the same final code. Keep explicit expensive stages
  separate from the default test target's reported coverage.
- [ ] E6 resource/fault contract: relevant allocation/I/O faults, atomic output,
  retry, collection and shared-DAG controls; measure wall time, peak memory,
  artifact size, source work and native checks against the pinned baseline.
- [ ] E6 downstream contract: source-free new checked consumer and minimal
  independent C realization computing real inputs/results from the artifact.
- [ ] E6 audit/publication: scoped review of authorized changes, supported
  versions and deferred HOTT scope; commit/push only after delivery gates pass
  under the earlier implementation authorization. No commit/push in this review.
- Completion: review handover completes this planning request. Compiler delivery
  requires every remaining E5/E6 gate; checked planning boxes cannot substitute.

## Foreseeable Obstacles and Decision Rules

| Concrete risk | Resolution / earliest gate |
| --- | --- |
| Source round trip is treated as exact graph/checkpoint preservation. | P3 fixes `Q` and explicit losses before implementation; direct `.a` carries stronger preservation. |
| Pure term sharing is confused with nominal identity. | Test distinct `T1`/`T2`, aliases, anonymous generative captures and selected correspondences; never merge by shape. |
| Source names/constraints disappear during resolution or optimization. | Capture occurrences first; retain original roots and checked current links, not only saved text. |
| Learned facts cannot be rederived after source projection. | Retain ordinary proof/dependencies or implement a local reifier; report unsupported root rather than fabricate `::`. |
| Provider worlds are duplicated or substituted. | Explicit dependency identity and shared loading; source-free positive and foreign-provider negative controls. |
| Old source lacks graph origin. | Decode without fabrication; require provider recompilation for origin-dependent requests. |
| Repeated alpha/graph work consumes a run. | Shared indexed scoped batches; profile exact operation/key/lifetime, not a global unqualified cache. |
| Source/proof/work preservation retains all intermediate history. | Explicit reachable roots/lifetimes; remove obsolete work and measure heap/artifact growth. |
| Telescopes/wrappers erase CBPV or scope distinctions. | One typed plan, sequential scope-aware substitution and phase guards; no blanket flattening/eta fallback. |
| Graph Sorted is confused with the working direct theorem. | Separate E5 schema/witness/content gates and original consumers; preserve direct baseline. |
| A new proof obstacle triggers speculative HOTT expansion or another restart. | Record the first failing fixture, owner, judgement, source pin and cost; repair that shared mechanism and return to the original theorem. |

## Current Next Action

Native81/source113 is integrated on [395 recorded production inputs](evidence/2026-11-07-recursive-function-graphs/source113-current-verification.json).
Returned-premise-first descriptive lookup removes the measured Pi inquiry
scan without changing native checking order or dropping guards. The full
default O2 suite passes on these unchanged inputs. Final SAN and original
theorem-chain qualification remain open.

The [fresh source113 original prefix through `partition_ordered`](evidence/2026-11-07-recursive-function-graphs/original-prefix-source113-reproduction.json)
compiles at 13,017,247 contractions and passes independent Native81 admission
of all obligations at 2,556,480 transitions. Source projection preserves
58 names and 25 expectations; full original theorem cycles remain open.
The durable original Sorted suffix is terminal pending after27M total source
work (3M plus24M;3M revalidation counted separately), with no new theorem
admitted. A bounded1,000-step diagnostic still sees `quick_all`,158 provider
rows and no schema requests. This is not production timing or evidence of a
loop. Localize the current obstacle before allocating more fuel. The earlier
temporary checkpoint is unavailable and receives no continuation credit.
See [current suffix state](evidence/2026-11-07-recursive-function-graphs/remaining-sorted-progress.json).

The [unaccepted source114 constructor-index prototype](evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json)
now compiles the original lower/upper content helpers, with independent native
admission in O2 and SAN. Both ten-group regression scopes pass. All3992
active-builder allocation cuts per configuration now pass after correcting
only diagnostic logging. Source116 additionally handles the empty ambient
telescope and selects F/U from checked fiber kinds. Its inherited and new
focused O2/SAN scopes, all564 changed-builder cuts and five context groups pass.
The original helpers through `quick_partition_content`, including the authored
`partition_content` expectation, now compile at6,782,915 actual contractions
and independently admit at1,431,553 Native81 transitions. Re-export their
imported names using ordinary source aliases before the next unchanged content
tail; the value-only staging view is rejected because it loses lexical origins.
Source116 Sorted is pending at4M, with one bounded12M continuation from that
exact checkpoint. No incompatible checkpoint is reused. Its source114
Sorted slice is separately pending at3M; incompatible source113 work is not
reused. No universal
computed/captured refinement or full content result is claimed. The C
prototype's source116 O2/SAN execution and frontend-fault scopes pass with a
durable standalone target in
[the delivery status](evidence/2026-11-07-recursive-function-graphs/native-c-qualification-progress.json).
Complete all remaining
E5/E6 and scoped publication audit before main push; no commit/push has occurred.

The next unchanged graph-content tail advances past `quick_step_content` to
`quick_sized_content_steps` at4M with163 compiler-admitted rows. One bounded12M
continuation runs from that exact saved state. All three practical source cycles
of the completed public helper module preserve all original tokens, compile and
pass independent native checking, with identical resulting artifact bytes.
Full `quick_content_result`, Sorted and final
same-source qualification remain required.
