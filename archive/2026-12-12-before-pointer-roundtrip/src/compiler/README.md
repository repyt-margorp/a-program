# A Program Compiler

The compiler implements the structured artifact and source contracts in
[the active implementation plan](../../doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).
The [historical semantic contract](../../doc/2026-10-17-IR-REWRITE-SEMANTIC-CONTRACT.md)
describes the earlier IR rewrite design.

The compiler separates structured `.a` storage from human `.p` source. The
initial source-view implementation captures token occurrences, lexical bindings,
original expectations and graph references; `ir-tool --source` prints ordinary
source atomically. Compiler, reader and Solve outputs now default to the
structured `.a` container. `ir-tool --dump` explicitly writes a diagnostic
native graph; `ir-tool --source` writes the retained ordinary program.
`ir-compile` retains that presentation and
exact item/result associations in the shared binary graph. Small compiled
`.a -> .p -> .a` cycles and a concrete actual-result QuickSort equality pass
three cycles in O2/ASan/UBSan at artifact96. Later default/source qualification
passes the full suite; complete graph/content/backend delivery remains open.
`artifact.c` owns module bundles, `file.c` shares atomic
I/O, and `module_graph.c` supplies indexed traversal for transport, compiler
statements and GC roots. Parsing restores descriptions; native checking still
freshly checks every required certificate.
Module source output also reuses the parser to validate saved grammar, lexical
links and raw source graphs, retaining exact nominal/import identities. One
Core comparison batch shares scope-aware results across source items; this
structural check provides no native proof authority. Native source readback now
admits retained reduction records and all dependencies through one verification
DAG, then prints the original names and expectations. `source_result.c` owns
that projection; ordinary binary reading/saving remains inert. Native
recompilation preserves the original source anchors. Source86 keeps imported
expectations as checked dependency assurances, while authored `::` stays with
its own source view. Native81 remains the checking profile. Source88 adds
ordinary `@f` routing with optional construction origins in source-presentation
schema 3; schema 2 remains readable without fabricating absent origins.
Source89 extends the same graph producer to direct dependent Pi telescopes.
Schema and witness generation share a persisted aligned argument plan. Type
and implementation binders have separate lexical-prefix substitutions, and a
terminal total/pure F stops argument collection even when it returns a callable
value. Core1/source3 and native81 remain unchanged; stale pending source profiles
reject. Source90 adds staged nonrecursive cases over non-indexed inputs,
including constructor fields, nested cases and dependent trailing domains.
`elaboration_graph_plan.c` builds rows and witness templates together;
`elaboration_graph.c` orchestrates native checking through the existing
datatype/Pi/CBPV owners. Branch cursors, scope telescopes and joins persist as
ordinary machine terms. Completed plans confer no proof authority. Native-only
receivers, actual field-branch save/resume, allocation-fault retries and public
graph soundness checks are exercised by the graph targets. Source91 adds generic
indexed inputs whose indices are distinct earlier Pi variables, including
dependent indices/results, captured families, reordered parameters, dependent
tails and nested cases. Shared native branch descriptions and Core substitution
refine argument roots and witness motives together. Indexed native-only reload,
actual indexed-branch replay and failure retries are covered in O2/SAN.
Fixed/computed/repeated index patterns, captured discriminants, recursive fields
and transparent helper-call traces remain unsupported. Opaque parameters remain
alpha-compatible with separately written Pi annotations. Native imports retain
the original binding's origin even when two function exports share native code.
Core's shared free-reference/dependency closure selects relevant captures;
unrelated ambient binders do not change the family. Public graph/source cycles,
actual graph-stage checkpoint replay, independent native admission and semantic
negatives are covered by `check-function-graph` and `check-function-graph-cli`.
Source92 makes the generic source environment select exact source constructions;
independent alpha-equal Lambdas retain their own derivations. Typed owners keep
their explicit scoped alpha operations. Native81 and the wire schemas are unchanged.
Source93 adds direct calls to total/pure opaque function parameters. Each row
records its result followed by the callee's graph premise; native completeness
and general soundness are checked using the existing `.call`/Act rules. Generic,
multi-argument, branch and constructor-argument cases pass O2/SAN, along with
native-only call reload, fault retries and exact source-free call-plan replay.
Transparent helper origins, ordered multiple calls and recursion remain open.
A pre-migration copy of this implementation is preserved in
`../../archive/2026-10-31-ir-rewrite-before-structured-artifact/`.
The source became the default implementation under `src/ir_rewrite/` on
2026-10-25 and moved to `src/compiler/` on 2026-12-11.
The preceding implementation, tests and older trials are archived under
`archive/2026-10-25-pre-ir-rewrite/`, preserving local edits. The earlier
`archive/2026-10-17-pointer-core/` checkpoint remains historical evidence.
This layout promotion does not establish full language or HOTT completion.

The 2026-10-25 practical Acc extension has focused checks for positive
function-recursive positions, pointwise IHs, dependent local BIND, explicit
`&M` and checked function-argument boundary adapters. `make check-source-forms`
and `make check-function-recursion` exercise native results and fresh-process
replay. An actual finite Acc recursion computes to a checked Nat result.
Original accessibleSucc/natAccessible now compile without added motives. The
standalone `check-acc-accessibility` source checks and computes 0/1/2, rejects a
false result and resumes source/native work exactly at native60/source62; see
the [2026-10-28 evidence](../../doc/evidence/2026-10-28-original-acc/verification.json).
Later pinned runs qualify original QuickSort execution and replay. Native80/
source84 now qualifies the complete original actual-result universal Sorted
theorem, all native obligations in O2/SAN and exact source-free replay; see
[scope-reuse evidence](../../doc/evidence/2026-10-30-substitution-scope-reuse/verification.json).
Public API and Bool/Nat/rejection controls also pass. Generalized indexed/recursive
function graphs, helper-call traces, content proofs, archived parity and final same-source checks remain open in the
[active plan](../../doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).
The sections below retain dated results; their passes do not qualify newer edits.

The context producer generalizes dependent ambient values through ordinary
Pi/Lambda/application. Qualified fragments cover distinct variable indices and
one final constructor pattern. Formed expected types now propagate through
function arguments and native induction branches; the supported disjoint
empty-fiber case uses ordinary checked type codes. The
[native57/source59 evidence](../../doc/evidence/2026-10-27-branch-expected-checking/verification.json)
records O2/sanitizer, chosen-witness, actual-result, fault and exact replay
controls. Later profiles add syntax-directed checking and delayed motive
selection; the original-source Acc result above is a separately pinned fragment.
Full original-source/proof parity remains open. Later sections retain dated
fragment descriptions; use the active restoration plan for current gates.

Core has only Lambda, Application and Reference. Exact referent identity is a
shared structural query, independent of a reference cell's graph. Source
bounds, native schemas and induction branch types use that same query. All type constructors and
their verification belong to semantic owners. The implementation currently has
structural sharing, scoped alpha comparison, simultaneous capture-free
substitution, a common beta/owner computation driver, and a lambda/Pi/universe
source/artifact parser and writer. The Pi/CBPV certificate verifier and initial
source synthesis and initial typed HOTT certificate rules are implemented.
General source conversion, scoped/graded HOTT action, full higher
computation/coherence, generic runtime Solve and target realization
are unfinished.

Universe levels are canonical arbitrary-length decimal naturals. `@` is `#U0`;
`#U18446744073709551615` and larger levels have exact successors, with no
machine-word ceiling or self-typing rule. `natural.c` supplies the shared inert
payload, validation, order, maximum and successor used by Pi/HOTT and scalar
metadata. Fuel/count/version APIs still check the uint64 range; `#u64_...` and
`#U...` have distinct semantic owners. No number payload supplies type evidence.
Allocation failure stays operational, including large literal storage.

CBPV descriptors and pure FORCE/THUNK, EXTRACT/RETURN and BIND/RETURN equations
are local to `cbpv.c`. The native77 total/pure observation rule additionally
reduces EXTRACT(BIND M k) to EXTRACT(k (EXTRACT M)); native typing requires a
total, empty-effect input and observed result. Annotated lambda application
exposes ordinary Core beta through `pi.c`; it has no separate substitution/evaluation algorithm. These
operations compute descriptions and establish no typed conclusion. The frontend
registers their inert names but does not advance them when loading/saving IR.
An independent dimension owner transports coordinate maps and computes their
composition/inverse; geometric maps are not HOTT equality witnesses.

The diagnostic native text format uses versioned reference codecs through
explicit
`#object name #codec_version literal;` records. Each record allocates a fresh
identity, while references to that record retain sharing. Structured artifacts
transport the same objects through their binary tables. Equal payloads never
merge declarations. `declaration.c` owns fresh declaration tokens; schemas and
field dependencies remain ordinary Core operands. This is identity transport,
not datatype verification. Owned binders use the same codec interface; unknown
owners/versions and invalid payloads reject without replacing an existing file.

Native81/source85 extends the common creation trace to explicitly generated
nominal objects, including declarations. Inert semantic decoding and canonical
atom interning stay outside that trace. Mixed declaration/binder identities
survive source-free replay; a codec allocation fault rolls back and permits
retry, while a kind/owner/payload mismatch rejects. O2/SAN qualification is in
[governed generation evidence](../../doc/evidence/2026-10-30-governed-nominal-generation/verification.json).
This completes the generation prerequisite, not automatic function graphs.
Retired binder-trace names remain inert transport vocabulary; current resume
does not execute their strategy.

Uniform declarations use the existing source spelling:

```text
Nat := @{ zero:*; succ:* -> *; };
main := Nat.succ Nat.zero;
main :: Nat;
```

`*` names the local schema self type. Each literal has an independent seal;
constructor labels select only within its checked family. Ordinary fields can
depend on earlier ordinary fields. The first omitted-bound recipe erases direct
recursive fields from its bound-checking context; a type depending on an erased
recursive key needs the still-open general inference contract. Nested/effect
recursion and indexed source declarations remain unfinished.

`datatype.c` describes nominal families through ordinary operands: seal,
universe, index signature and constructor schemas. `datatype_verify.c` forms
empty-index families using existing Pi/F formation and common normalization.
Constructor fields may be direct recursive values or independent of self; the
result is TOTAL/empty F self. Duplicate labels, negative/nested recursion and
wrong scope, phase or universe reject. Signature/row/list judgements are logical
IR_LOCAL results; descriptive views and restored controls grant no evidence.
Checked families can be supplied as native providers. `elaboration_datatype.c`
reconstructs their formation through existing Pi/CBPV elaboration and native
rules, preserving the declaration seal and freshening only bound row keys.
Compilation and native generation use the same staged owner. Existing generic
HOTT/Pi rules support closed-domain function Act and confirmed rewriting.
`proof_data_constructor_v1` checks a selected schema and an independently formed
instantiated computation type. `datatype_compute.c` exposes its dependent fields
as ordinary typed lambdas using Core substitution and beta; the terminal
TOTAL/empty F returns `data_value_v1 family label ordered_arguments`. Temporary
reversed fields are explicit builder operands, and fresh lambda keys use the
common creation trace. Constructor labels only select rows within the explicit
family; they establish no correspondence between separate declarations.
Shared value reconstruction checks ordinary constructor applications, extracts
their total result and reduces its head without forcing stored THUNK fields.
The existing environment binds freshly checked D while reconstructing dependent
constructor types; imports still freshly check and weaken native evidence.
`datatype_induction_verify.c` checks motive frames, independently formed branch
and result computation types, unique complete branch collections and scrutinee
values from the exact family. Every direct recursive field adds an IH value at
U(M(field)); computation-Pi and partial motives retain their phase and quality.
`datatype_induction.c` constructs branch types through shared substitution/Pi
operations and exposes induction through the existing datatype pure owner.
`data_induction_fields_v1` retains the remaining schema, fields, branch and
quoted recursive calls as ordinary operands. Branch application uses Pi/beta;
FORCE demands an IH. An ignored IH does not force a neutral recursive value.
Weak-head induction waits on neutral scrutinees; full NF retains them using the
common driver's existing behavior. Native same-shaped families and explicit
name-preserving/swapped branch mappings remain distinct.
Uniform source literal/member planning with explicit nominal captures is in
the qualified frozen v17 profile. Live v18 adds source Match, explicit dependent/
computational motives and a checked constant-candidate inference path, lowering
to the same native induction producer. General dependent/indexed motive
inference, indexed fibers and varying datatype-field HOTT remain unfinished. No isomorphism or HOTT congruence law follows
from two explicitly supplied branch mappings. A raw native module still needs native
descriptors/evidence; this owner does not weaken native-provenance admission.

HOTT action carries selected endpoints/witnesses in explicit boundary data and
keeps its source telescope under ordinary Core lambdas. Pi and CBPV register
their action equations locally; HOTT does not inspect their private payloads.
Bare type actions retain their family structure. Scoped variable/application
and lambda action, initial Pi/F/U instance rules and diagonal transport/lift
equations use the common computation driver. Unknown owners and unsupported
higher/effect rules remain neutral or blocked. This is an executable rule probe,
not accepted type evidence or a claim of HOTT soundness/completeness.

`hott_verify.c` supplies the initial typed contract separately from raw action.
One generic local judgement describes chosen value/computation families through
HOTT-owned reference classifiers. Checked universe identifications supply
value families with transport/lift; arbitrary binary relations do not. Initial
reflexivity and pure reduction confirmations check all type/context/endpoint
premises. Computation witnesses require TOTAL/empty effects and remain
computation judgements; a computation family's universe bound is not value
inhabitance or a termination proof. Qualified diagonal field conversion calls
the existing field equations. Typed scoped variable/constant action is checked
in `hott_boundary.c`; general scoped action, partial/effectful witnesses and
general Pi/CBPV action preservation remain open. `cbpv_hott.c` implements the
initial TOTAL/empty F-family and RETURN preservation rules from independently
checked selected boundaries, prescribed families and value witnesses. The
result stays a computation witness; an unrelated relation or selected center
cannot be substituted merely because its endpoints/types agree.

`pi_family.c` forms chosen computational function families from a value-domain
family and a computation-codomain family under the two arguments and their
selected witness. Endpoint independence is checked before abstracting each
function type. Its versioned reference retains both chosen component families;
instance reduction constructs three computational Pi binders through the same
telescope constructor used by raw Pi action, then uses ordinary Core beta.
Native witnesses are ordinary checked lambdas. Such a family can be exported
as an independently checked descriptor and consumed by source application/::
without another source-owner case. The prescribed bridge checks selected
components explicitly; arbitrary chosen families do not become Act(Pi) by shape.

`verify.c` advances explicit certificate DAGs through the same computation
driver. Context/variable/claim guards are generic; universe/computational Pi
rules live in `pi_verify.c`, and F/U/RETURN/THUNK/FORCE/EXTRACT/BIND rules in
`cbpv_verify.c`. Shared premises are checked once per verification. Work lists
and result memos are ordinary IR; temporary lookup tables grant no authority.
Only an opaque fresh verification handle admits a conclusion. Saved sequents
and arbitrary restored control expressions cannot become accepted certificates.

`context_map.c` checks dependent contextual substitutions above Core. Each map
retains an ordered value chain and a source context bound under its complete
Lambda telescope. Extension checks a value against the already substituted
source type. Reindexing a checked term, type or local judgement uses Core
simultaneous substitution, preserving capture avoidance and free nominal
references. Reindexing a map composes maps with no separate composition
evaluator. Formal source binders remain protected when map values move to a
new destination context. Saved map descriptions are untrusted until their
certificates are freshly verified. These maps provide endpoint infrastructure
for typed selected-boundary action.

`hott_boundary.c` checks the initial selected boundaries. Each boundary retains
its protected source telescope, two typed endpoint maps and chosen centers.
Extension checks domain/prefix agreement, prescribed acted families and the
actual center classifier. Its prescribed-family guard uses fixed conversion
against scoped action, including source annotations that simplify to a constant.
A type variable uses its earlier selected center; an independent type uses
its diagonal family. Matching endpoint types alone
cannot substitute an unrelated chosen identification. Scoped variable and
constant formation/value action use this checked boundary. General dependent
Pi/U/datatype and general computation action still require their owner rules;
the initial dependent F/RETURN rules live in the CBPV checking unit.

Local checking rules can also return explicit pending computations. The DAG
commits their conclusion only after that computation returns a sequent, and
its computation registry is frozen while a fresh handle exists. Fixed conversion
uses `conversion.c`: normalization requests perform one contraction through
the same driver as execution and retain their current term in IR. The initial
pure registry includes beta, annotated lambda, the pure CBPV equations and
qualified canonical diagonal HOTT fields, structural variable/empty/unused
scope equations and owner-qualified TOTAL/empty F and RETURN action,
delegated to the existing action implementation. Owner registration is sealed
when its conversion rule is obtained; qualification does not accept a proof.
It excludes host realization, checking/source controls and unqualified HOTT
actions.
The sealed pure registry has five owner entries: Pi, CBPV, qualified HOTT,
chosen Pi families and uniform datatype construction; beta is common to the
driver. `proof_head_v1` reduces a checked value/computation subject in weak-head
mode, preserving its context, classifier and phase. Its `head_form_v1` wrapper
is distinct from `normal_form_v1`; neither displayed wrapper is proof evidence.
`proof_reduce_v1` still fully normalizes a term subject, while
`proof_normalize_v1` normalizes its classifier (or a type's subject).
`proof_step_v1` instead requires one forward pure-driver contraction of a
checked value/computation. It preserves the context/classifier, rejects normal
inputs and retains blocking; it accepts no caller-supplied replacement.
Fixed conversion first compares alpha-identical residuals, alternates common
head steps, then tries application/Lambda congruence with full normalization
as the logical-failure fallback. Faults and blocking never select that fallback.
Canonical U(C) identities now quote the computation identity on
the two FORCE observations. F identities use explicit EXTRACT observations,
including neutral endpoints. FORCE of unary Act moves to Act of FORCE; Act of
an unscoped FORCE instead demands the source computation, preventing an inverse
rewrite cycle. EXTRACT action observes its checked total computation witness.
The source adapter builds that witness with existing normalization, extraction
and prescribed-boundary certificates; no new native proof axiom is added.
Closed and iterated observations compute through the same pure driver. This
does not identify different value witnesses or grant totality to partial C.
General CF reflexivity is derived by THUNK, VALUE reflexivity at U(C), fixed
conversion of the quoted classifier, FORCE and one typed forward step. The
derivation does not evaluate a shared residual computation. Partial witnesses
remain computations and cannot be extracted as values.
Native v27 retains VALUE reflexivity at `Act a` until observation, including
datatype and EXTRACT values. `EXTRACT(Act c)` now orients toward
`Act(EXTRACT c)`. Applied function reflexivity on a canonical argument contracts
to reflexivity of the application. A scoped canonical entry is removed by
capture-free Core beta; every other selected entry remains ordered. Fully
canonical stored constructor paths contract toward `Act` of their value.
These orientations let a family code act along a canonical index consistently
with homogeneous equality, including value indices and interior entries.
Opaque chosen p/q, partial computation phase and nominal families stay distinct.

Chosen returning families now retain an explicit checked value correspondence
R as `#returning_family_v1 R`. Quoted families `#quoted_family_v1 S` require
both checked S and an exact S = returning_family(R) quality derivation. The
four `#returning_trr_v1`/`trl`/`liftr`/`liftl` operations preserve computation
phase and compute on RETURN or EXTRACT observations. FORCE of a quoted HOTT
field delegates to that same computation operation. Canonical families preserve
the original value/computation; independently chosen same-endpoint R stay distinct.
No quotation eta or witness collapse is added.

Prescribed scoped U uses those exact families. Checked THUNK action retains
its quoted witness and computes when FORCE observes it; its raw commuting
equation remains outside fixed conversion. Scoped FORCE planning composes
ordinary FORCE and the existing prescribed-boundary witness rule. HOTT shares
one scope decoder for action and registered owner observations. No Core tag,
second evaluator or domain switch is introduced. Non-returning/graded U and
higher coherence remain open.
Alpha-equal completed normal forms establish fixed conversion. Strong pure
normalization retains neutral eliminations, while weak-head execution waits
for their demanded operands. Explicit unsupported owner responses stay blocked;
divergence does not establish equality. Stored normal-form wrappers are
descriptive data, never accepted proof constructors.

The independent certificate command reads only artifacts and verifies all
certificate or compiled-descriptor roots/required dependencies through one
guarded DAG. It links inert staging vocabulary without executable elaboration,
certificate generation or module compilation:

```sh
make -f src/compiler/Makefile BUILD=/tmp/a-program-compiler /tmp/a-program-compiler/ir-cert
/tmp/a-program-compiler/ir-cert certificate.a main
```

A minimal `certificate.a` contains:

```text
#artifact v1;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e @;
#root main u;
```

This verifies the universe formation @ : U1, not @ : @. The command reports
whether the selected sequent has an empty or explicit context. Compiled
descriptors pair a derivation with descriptive context/term/type fields; all
fields, `::` expectations and `:::` assurances are freshly checked. Raw source checks
require compilation first. General typed higher rules remain unfinished.

`ir-solve` advances native checking and saves its residual in a structured artifact:

```sh
make -f src/compiler/Makefile BUILD=/tmp/a-program-compiler /tmp/a-program-compiler/ir-solve
/tmp/a-program-compiler/ir-solve certificate.a main /tmp/pending.a 10000 3
/tmp/a-program-compiler/ir-solve /tmp/pending.a main /tmp/done.a 10000 10000
/tmp/a-program-compiler/ir-cert /tmp/done.a main
```

The last two arguments bound validation credits and useful contractions. One
validation credit pays initial metadata/closure checking, each replay attempt,
residual comparison, and the final boundary observation. Useful work requires
that observation credit in advance. Prefix reconstruction uses the same fresh
verifier and engine; saved sequents/memos grant no authority. Counts use strict
`#u64_N` metadata literals, distinct from universe levels. A policy reference
and version commit to engine, equation and strategy semantics, with the exact
proof catalog recorded separately. Semantic changes require a policy-version
bump even if operation names/arities stay the same. Credits are logical steps,
not fixed CPU/time limits; traversal, alpha comparison and I/O have additional
size-dependent cost. Repeated prefix validation can be quadratic.

A workspace keeps all original statements plus one ordinary named checkpoint
root. Its certificate is bound to the entire current required closure, including
unused siblings. An existing checkpoint with zero/zero budgets resaves unchanged;
creating the first request may add its metadata root. Insufficient validation
produces `validating`, without useful work or a new assurance. `pending` and
`blocked` also retain the request. Successful fresh checking removes it and
publishes descriptor/assurance pairs. A failed checking run saves `failed`
and returns 2, retaining supplied untrusted assurances without generating new
ones. A corrupt checkpoint, invalid selection or I/O failure returns 1 and
preserves the previous output. Status reports validation and useful work for
this invocation; the saved prefix counts total contractions in the request.
`--fresh` explicitly starts a new request for the current native certificate;
it does not continue the old work prefix or trust its result. Reader/checker
clients link no executable elaborator. Solve shares the expression/action
elaborator with compilation, without linking the module compiler or reloading
.p files. Multiple jobs, generic runtime Solve and validation
skipping remain unfinished E5 work. Bounded source-module work is described below.
The common engine distinguishes invalid checking (`IR_COMPUTE_ERROR`), blocked
work, and operational failure (`IR_COMPUTE_FAULT`). Shared allocation failure,
an explicit owner fault or exhausted contraction counters cannot produce a
failed-proof checkpoint. Prefix admission propagates `IR_RESUME_FAULT`, exposes
no result/snapshot, and Solve returns 1 before publication. A rejected
certificate still does not prove its proposition false. Native policy version
7 records checked explicit equality consumption and its endpoint guards. V6
introduced forward subject reduction, confirmed rewriting, exact selector binding
and the existing chosen-family/observation equations and stopping contract. V5
introduced chosen returning/quoted families. Version 2 introduced
operational faults; trial v3 introduced the U/F instance equations but lacked
computational observations; v4 qualified canonical observations. Older/future workspaces reject until explicit
fresh validation. `memory.c` supplies the same malloc/calloc/realloc boundary to
Core, tables and semantic owners. Nested thread-local scopes carry host failure
diagnostics only; they grant no semantic authority and are never serialized.
The test client fails one allocation once, then permits allocation again, to
exercise output preservation even under transient failure. I/O uses an atomic
staged save. Foreign owner allocations must use this boundary or return an
explicit operational fault; arbitrary external allocators are not inferred.

The optional confirmed-rewrite mode advances the selected program itself:

```sh
/tmp/a-program-compiler/ir-solve --reduce T program.a main /tmp/reduced.a 1000000 1000000
/tmp/a-program-compiler/ir-cert /tmp/reduced.a _reduction0
```

`T` supplies independently checked type formation. An inferred value type uses
its native claim; an inferred value supplies formation through the existing
value-to-type proof rule. `proof_reduce_v1` computes the forward normal form of
a checked value/computation, keeping its context and classifier. The existing
`proof_normalize_v1` keeps term code and normalizes its classifier instead.
`proof_rewrite_v1` combines formation, the original proof, its exact reduction
and a freshly checked HOTT confirmation; its result is local publication metadata.
The native confirmation primitive supports values and TOTAL/empty F
computations. Automatic Solve additionally generates supported Pi/lambda/
application actions, including dependent and ambient contexts, through the
shared elaborator and existing native proofs. Unsupported actions require an
explicit checked equality witness or fail without publishing a rewrite:

```sh
/tmp/a-program-compiler/ir-solve --reduce T --confirm w program.a main /tmp/reduced.a 1000000 1000000
```

For example, a separately compiled `w := #Act main;` supplies a function witness
when that owner's action is available. Existing diagonal/instance formation and
classifier conversion check it at the original and reduced endpoints. No new
proof axiom or automatic action for arbitrary computation types is introduced.
The assembler checks the given evidence's phase, context, canonical family and
endpoints instead of requiring one certificate constructor. Different valid
witnesses remain distinct; a different family at the same endpoint types rejects.
Equality evidence never grants pure conversion or untyped replacement rights.

Successful publication replaces only the latest selected definition and adds
a collision-free `_reductionN` equality root. Original expectations, assurances,
proofs and other aliases remain intact. Repeating on normal code preserves the
same artifact/history after fresh checking. Pending work binds both selected
names, operation and module obligations, including when aliases have identical
code/type. The explicit witness certificate is also bound to saved work; a
different chosen proof requires an explicit `--fresh` operation. Two names for
the identical witness select the same evidence. Rewrite
and compile labels use one metadata codec with distinct namespaces; labels
cannot act as evidence or enable source proofs in native clients. General
effectful/runtime rewriting and unsupported HOTT confirmations remain open.

Source synthesis advances ordinary IR requests through local Pi/CBPV/HOTT adapters
and the common checking driver. Syntax dispatch uses its semantic owner;
application dispatch uses the independently synthesized classifier's owner.
One owner registry also handles local phase adaptation. Otherwise unrecognized
Core applications decompose through the common driver; domain-specific prefix
scans are unnecessary. A native provider's checked function or partial family
can therefore be applied without its original source.
There is no CBPV/HOTT rule switch in the shared elaborator. Both sides
of `::` are synthesized independently. Native output contains certificates
and typed code, with no dependency on source-adapter operations or source files:

```sh
make -f src/compiler/Makefile BUILD=/tmp/a-program-compiler /tmp/a-program-compiler/ir-compile
/tmp/a-program-compiler/ir-compile examples/type-infer-and-check/level0/02_dependent.p /tmp/compiled.a
/tmp/a-program-compiler/ir-cert /tmp/compiled.a main
```

An authored `t :: T` remains an expectation after compilation. Its lowered
native record shares a descriptor and classifier with a separate `d ::: A`
assurance. Definitions also receive assurances of their inferred judgements,
without inventing authored expectations. The descriptor retains context, phase,
subject and certificate; conversion evidence keeps both independently inferred
sides. The right annotation records the explicit native classifier, including
F/U adaptation. `:::` requires an artifact envelope and never grants trust by
itself. Native rechecking and dependency admission use the same obligation
constructor; inert I/O preserves each statement kind even for unproved claims.
Failed or blocked blocking compilation preserves the previous output without
adding an assurance. Bounded compilation can retain its governed task instead:

```sh
/tmp/a-program-compiler/ir-compile --fuel 10000 17 program.p /tmp/pending.a
/tmp/a-program-compiler/ir-compile --fuel 0 0 /tmp/pending.a /tmp/inert.a
/tmp/a-program-compiler/ir-compile --fuel 1000000 1000000 /tmp/pending.a /tmp/compiled.a
```

`--fuel` supplies validation credits then useful contractions. Supplied
`--imports` modules become part of the ordered input task, including required
siblings and independent expectations. Original source/provider files can then
be deleted. Both blocking and bounded compilation use one module computation:
statement synthesis, fresh native claim checking and output accumulation are
explicit IR stages in the existing verifier/driver. Pending task records retain
names, statement kinds, source/native provenance and annotations. Inert readers
can preserve them using the shared finite staging vocabulary. Continuation
requires the activated compiler profile; the native checker rejects them.
Completed publication emits the same native artifact as blocking compilation,
with no source-stage certificate authority or execution dependency. Output is
labelled `compilation IR`; bounded calls additionally report their state/costs.
Invalid source work saves `failed` and returns 2 in bounded mode. An artifact
workspace remains a continuation without `--fuel`, including validation and
exact resaving of a failed request with exit 2. Corrupted saved state and
operational faults return 1 without replacing the previous output.

The source policy/version is distinct from native checking. The current native
profile is v29 and the source profile is v31 during indexed-family development.
Checked schema collections retain their dependent signatures. Declared family
codes apply indices through existing Pi/F/U rules, and constructors retain their
result fibers. The shared producer reconstructs raw codes, fibers, constructors
and values with native evidence. Source `@\n:A => {...}` literals use this same
producer, including dependent telescopes and free-index generalization.
Pi application first tries the full explicit spine, then proposes the smallest
missing prefix from independently checked argument classifiers. Proposed values
are inferred in the original context and the complete application is checked
with native Pi/F/U rules. This includes free declaration-index prefixes,
constructors, aliases and ordinary functions; `::` provides no synthesis hints.
The general native induction rule checks motives over all indices and the
scrutinee, complete branches, an independently formed fiber and result type.
Recursive IHs use their own field indices and retain the motive's quality;
each branch result uses the constructor's actual result indices. Source Match
accepts multiple motive binders and shares this producer with raw native IR.
Indexed context refinement, varying-family/induction action and full qualification
remain unfinished. Native v24/source v26 retire v23/v25's induction schedule;
the four-premise uniform rule remains the derived zero-index case of the same
validation algorithm. Explicit fresh checking
reconstructs retained input. Source v24 retired v23's three-operand declaration
recipe and bound-inference schedule; explicit fresh reconstruction rechecks
retained input. The common
HOTT family-operand path accepts computations returning chosen VF witnesses
through the existing total/empty F value adaptation. All four transport/lift
fields keep the chosen witness and exact endpoints. Partial extraction,
arbitrary relations and equality reflection remain rejected. A neutral
returning witness stays a residual EXTRACT term; typing does not execute it.
Native v25/source v27 retire v24/v26's producer schedule without adding a
native logical rule or pure equation.
Native v26/source v28 subsequently add the typed-step rule and derive declared
constructor action from general CF reflexivity. Fixed indexed families share
the existing Pi/CBPV telescope and retain selected index/field witnesses.
Unused trailing source boundaries contract by weakening naturality. Unscoped
indexed VALUE action stays opaque pending fiber-diagonal coherence; unary
canonical application action exposes the ordinary head before decomposition.
Application recovery reuses a checked callee on argument failure and searches
directly synthesized spine heads, avoiding recursive retries of failed generic
applications. Later omitted prefixes of returned functions remain supported.
Native v27/source v29 retire that schedule for the canonical-unit orientations;
they add no native proof rule or Core kind. Varying-family/induction action and
higher coherence remain open.
Native v28/source v30 route canonical unscoped Act at every checked phase
directly through the native HOTT rule. Selected-boundary planners remain
separate. The former ambient diagonal builder and context-prefix retry are
removed, and Pi planning no longer borrows the source HOTT adapter. Canonical
VALUE subjects remain exact `Act operand`; partial-quotation functions use the
already derived CF reflexivity. Old staging names stay inert for reading old
work, while explicit fresh reconstruction uses the current schedule. The native
version changes for generator replay; checking rules/pure equations are unchanged.
Native v29/source v31 reuse proposed schema premises from the existing producer
certificate DAG. The shared structural query follows registered logical premise
edges, visits shared nodes once and excludes raw parameters/programs. Reuse keeps
the original producer as a checked dependency, weakens through native evidence
and claims the exact requested schemas/context/classifier. An inapplicable
proposal takes the common logical-failure alternative; faults and blocked work
propagate. This adds no native logical rule or pure equation.
The datatype relation description helper constructs a finite ordinary indexed
family over the complete left/right/selected-witness index triples and two
endpoint values. It shares Pi's HOTT telescope pairing, keeps recursive witness
fields as direct self-code references and retains the original declaration and
captures. Native signature/schema rules check the result; ordinary induction
supplies recursive IHs with the motive's original quality. This is a descriptive
foundation for path elimination, with no new intrinsic or Equality-instance
equation. Ordinary fields/result indices depending on earlier recursive fields,
varying captured families and the HOTT connection remain open. The helper is
linked into its construction test/client in the qualified v29/v31 profile;
exported artifacts use only existing native terms, and that profile's default
reader/checker need no construction helper.
Its companion diagonal function uses original-family induction with the complete
index telescope. Ordinary fields supply Act witnesses; recursive fields use the
existing quoted IH and extract only a TOTAL/empty result. The shared branch
description builds both this function and ordinary induction branches. Native
motive/branch checking establishes the function, including partial quotation,
large-index/small-fiber bounds and empty/phantom-capture cases. It remains a
function returning an ordinary relational proof, with no HOTT-instance coercion.
The subsequent native-v30/source-v32 bridge trial is unqualified. It adds
fixed-family instance action, stored constructor-path observation, canonical
relational-value folding and original-family elimination of Act. Branch
construction shares field/IH descriptions and retains partial user IHs as
quotations. Exploratory O2 tests cover neutral/closed Nat, selected recursive
witnesses and witness-dependent/partial motives. Indexed changed-result
observation in that frozen trial remains stuck: normalization changes the relation
description, invalidating raw alpha-based origin recognition. This also exposes
an overlap obligation for canonical folding. A checked relational description
reference with canonical expansion was selected for the subsequent prototype;
an unchecked provenance flag or another evaluator is not a substitute. This
trial is excluded from the earlier 26-group v29/v31 qualification.

The native-v34/source-v36 prototype retains the
original family in an ordinary `data_relation_schemas_v1` recipe. One native
rule admits it from original-code and ordinary-row certificates, comparing
the complete bound/signature/rows against a shared descriptive expansion.
Origin recovery uses that admitted recipe and its nominal declaration;
normalization cannot erase its identity. Source/native generation share the
same premise join. Computed schema metadata and generated branch types use
explicit normalize-then-infer tasks; authored motives and branch bodies are
checked before their computation can erase ill-typed arguments. A staged
branch-body producer annotates generated binders from the checked branch type.
Motive-inference field-only templates also use the checked constructor
classifier, through one shared pending producer. This keeps computed field
domains separate from the unchecked authored body; IH-dependent branches still
need their checked motive. There are 126 inert staging symbols in the same eight domains; Core remains
Lambda/Application/Reference. Exploratory O2 checks now pass the changed-result
indexed comparison and independent native recipe admission, including 2,852
injected native-checking failures. Larger selected-index/witness, negative,
replay and sanitizer regressions remain gates; no full qualification or
replacement completion is claimed.
The separately qualified lexical namespace index retains exact string collision
checks and latest shadowing without changing nominal identity or replay. Six
focused O2/SAN groups and 32 allocation faults pass. On a retained 10.6 MB IR,
inert reading/writing fell from 168.19 seconds to 0.273 seconds with identical
bytes; a matched saved source continuation also retains exact bytes. This does
not qualify the larger Equality bridge or the later motive-inference changes.

The native-v35/source-v37 producer builds untrusted result proposals
using the exact registered native rule callbacks. Every premise contributes an
exact `proof_claim` to the emitted certificate. Existing guards/normalization
run as pending IR; compiler and generator publication still independently check
the completed claim. Opaque proof requests without a proposed sequent still use
fresh checking. Pi/CBPV/variable/descriptor import and datatype joins share this
producer. One additional staging operation brings the inert catalog to 127,
with the same eight domains and no new logical rule or pure equation.
Forged proposals wrapped by later rules still fail independent checking and
publication; source/statement/replay regressions pass exploratory O2 checks.
The retained value-index reflexivity case takes 170,628 synthesis / 10,635
native transitions instead of 3,431,782 / 8,548. The complete selected-index
and recursive-path CLI passes at 557,597 synthesis steps, including distinct
R/S/p/q, dependent/partial motives, negatives and exact source-free replay.
Full fixed-input O2/SAN qualification and broader E1-E8 work remain open.
Its immutable 188-input pin subsequently passes all 33 focused O2/SAN groups.
The current native-v36/source-v38 revision distinguishes malformed context
metadata from allocation failure in the shared context collector. A new
40,180-case mixed metadata audit rejects 2,135 assembled false claims through
independent checking, with no operational failures in exploratory O2/SAN runs.
This audit/fix is outside the 33-group pin; its separate 189-input qualification
passes 36 O2/SAN groups. The catalog stays at 127 stages and no logical rule is
added by that collector correction.
The later scoped-relation foundation extends the same descriptor builder over
a supplied action scope. Endpoint families substitute the captured values;
index/field triples use the existing HOTT pairing. Endpoint codes and used
capture witnesses remain ordinary checked capture values, including phantom
captures. Its output is an ordinary indexed datatype, without a sealed recipe
or an Equality coercion. Varying/phantom/recursive/indexed formation and selected
witness/nominal/unused-boundary checks are separate from the fixed-family
Equality bridge. Scoped Equality admission and higher coherence remain open.
Native v38/source v40 add `data_scoped_relation_schemas_v1`, retaining the
ordinary HOTT family-action template. A native introduction checks the source
code, matching typed boundary and complete ordinary target rows through the
same recipe-conclusion implementation as fixed families. Template units use
the existing HOTT driver; unary `Act D` selects the fixed recipe. Structural
weakening removes any unused source boundary while keeping explicit captured
operands and used selected witnesses. These rules qualify schema formation
and specialization; no scoped datatype Equality-instance equation is added.
Source/native reconstruction reuses a checked code or LOCAL schema producer;
bare recipe data cannot be silently elaborated into ordinary rows. Missing or
forged evidence rejects. This shared reconstruction correction retires the
earlier v37/v39 trial schedules as well as the pre-recipe v36/v38 schedules.
The common
compute foundation supports owner-requested recovery from a demanded task's
logical failure. Blocking and operational faults propagate, and the complete
alternative remains ordinary IR. Source Match first checks the constant
candidate, then a scoped structural constructor preimage through the existing
native pipeline. Core abstraction establishes only a structural beta/alpha
round trip; every proposed motive and branch still needs native evidence.
Returning-family candidates independently check functions returning type codes
and use existing induction to select the result type. Recursive fields may be
used in independent probes, but their IH slots may not. All branches retain
their quality/effects and must yield the same checked code universe. Varying
Nat/Bool results and dependent Pack unpacking now have focused regressions;
general dependent/indexed inference remains unfinished.
The native-v46/source-v48 trial extends the constructor-index type-code
candidate over a dependent index telescope. A checked field-only result supplies
an ordinary code function and motive; the inspected last index must have a
known constructor. Missing branches receive typed defaults only for known
disjoint index constructors of the same nominal family. The complete induction
is checked natively. Original All/SizedAll head/tail projections have focused
O2/sanitizer tests without explicit motives or nil branches, including distinct
evidence, reachable/unknown-branch rejection and exact source-free replay.
The default identity closes over preceding indices so no field escapes into
other cases. General ambient refinement and IH-dependent inference remain
unfinished; this does not establish full original QuickSort proof parity.
Source Act first tries the containing context prefix of its explicit operand,
then weakens its freshly checked result back. This prevents unrelated equality
assumptions from demanding higher action. Tests accumulate a reduction fact,
import it, derive another witness by Act, transport a type and publish/use a
further equality after source-free resume. Full integration of equality facts
into pending compiler work and varying-family/Match action remain open.
`datatype_hott.c` supplies declared constructor congruence and typed equality
nodes. Existing Pi/CBPV action equations handle the dependent field telescope;
the datatype owner retains the exact family/label and all selected field
witnesses. It lifts existing constructor head steps under protected scopes,
without another evaluator. Native equality-node reconstruction checks the exact
constructor-action application and fixed conversion, retaining typed reducible
fields. Source/native application action uses one classifier-directed Pi
planner even when the callee belongs to another owner. Fixed-family constructors,
dependent Pack fields and ordinary constructor functions are covered; varying
captured families, explicit cross-declaration correspondences and induction
action remain required.
The index-signature foundation checks dependent domains and projects their
value-code kind through existing Pi/F/U: K(empty)=U_j and
K(A::S)=U(Pi i:A.F TOTAL empty K(S)). Complete application yields a universe
value; partial codes retain U/Pi and cannot be promoted by their bound. Kind
projection commutes with the existing typed context maps. Index domains retain
their checked bounds as explicit data. Uniform schema/list rules reject nonempty
signatures until indexed schema/instance support is implemented; this does not
yet enable source indexed declarations or path elimination.
This does not implement general runtime effect handling.
Frozen v18 adds uniform source Match with five inert planning
stages. Explicit `@(z => M)` motives retain computation phase/quality; value
types use the existing F formation rule. Omitted motives use a nonrecursive
branch classifier only after checking it in the original context, then check
every branch with native induction. `*k` is FORCE of a quoted recursive IH;
nonrecursive fields have no IH. Native branch types and source annotations
share one descriptive telescope builder; no proof rule or pure equation is
added. General dependent/indexed inference and varying-field Act remain open.
V17 corrects the unqualified v16 source literal/member
trial. Source v24 uses `data_declaration_v3 seal captures index_template rows`
for both uniform and indexed declarations. It retains every lexical parameter,
even when unused in the fields. Captures are ordinary IR values checked through
three owner-local native rules in the exact context; they grant no HOTT action
or computation totality. Lexical seals and capture operands persist under beta,
aliases and replay. Nonempty captures wrap checked schemas and remain in full
family identity; lookup projects only the rows. V16 schema-only parameterization
failed phantom-parameter preservation and is not qualified. Its literal remains
inert for inspection, without a compatibility producer. V24 also keeps v17's
v2 literals inert; a pending v2 declaration needs its matching retained compiler
snapshot to finish producing native IR. Completed native v22 artifacts remain
independently checkable. For omitted bounds, one candidate recipe checks schema
bodies under the native self-code kind, raises U0 to freshly observed bounds and
rechecks at the stable level. Every retained schema, capture and family code
has native evidence. This supersedes v17's projected ordinary-field scanner.
General universe constraints, implicit index recovery and indexed elimination
remain open. V15 added a shared
native-rule join and raw induction
reconstruction in the datatype elaborator; native generation and compilation
activate the same producer. The native-rule join excludes certificate programs
and freshly checks its generated program-free evidence. Scoped computation
candidates compose existing left-map substitution, total-returning reflexivity
and prescribed scoped-witness checking. Constant induction bodies work through
this generic path; varying induction remains unsupported without its own Act
derivation. No new native rule or pure equation is added for this composition.
V14 added five native
uniform-induction rules and pure field/IH application under the existing
datatype owner. V13 added uniform
constructor introduction/execution, typed head reduction and shared
constructor/value reconstruction with explicit checked-D stages. V12 added shared datatype formation reconstruction and
its governed fresh row keys/stopping steps. V11 introduced the native nominal
schema-formation rules and shared declaration codec registration. V10 introduced
shared canonical natural
payloads for universe levels and bounded scalar metadata; logical levels have
no uint64 ceiling. The preceding
v9 catalog layout retains proof kind in `verification_rule_v2`,
and generation/module programs return `IR_DATA` rather than logical `IR_LOCAL`.
V8 was the shared-elaboration/program-kind trial, including a preceding LOCAL
result contract; v9 separated the final DATA semantics and rejected v8 workspaces.
V10 requires fresh checking of decodable v9 workspaces after changing the
formation domain; it does not inherit the v9 profile's qualification.
V11 likewise rejects decodable v10 workspaces until explicit fresh checking;
the completed v10 qualification is historical, not qualification of v11.
V12 rejects saved v11 progress until explicit fresh checking; its new inert
datatype stage names do not activate an elaborator in readers/checkers.
V13 likewise rejects saved v12 progress until explicit fresh checking; the
completed v12 qualification does not qualify v13's expanded proof/pure base.
V14 requires fresh checking of saved v13 progress. Its new checking rules and
fresh branch-type keys are qualified at the frozen 138-input snapshot, with
all 41 O2 and exit-isolated sanitizer groups. V15 requires fresh checking of
saved v14 progress and is qualified at its frozen 143-input pin: all 43 O2
and exit-isolated sanitizer groups pass, including 146,195 raw-induction and
115,802 CLI allocation points per configuration. V17 requires fresh checking of decodable saved v15 progress and is qualified
at 147 source inputs/42 fixtures: all 45 O2/exit-isolated SAN groups pass,
including 162,865 CLI and 146,195 raw-induction faults per configuration.
Live v18 requires fresh checking of decodable v17 progress. Its separate
150-input foundation passes eleven focused O2/SAN groups, including source Match
images, dependent/partial motives and 29 template faults; full 46-group/fault
qualification remains pending. The lossy v16 literal cannot be upgraded by guessing its missing
captures. Use its matched snapshot for recovery.
The preceding v7 included explicit equality consumption; v6 introduced native forward-
reduction/rewrite rules and a shared metadata label codec; v5 introduced chosen
returning/quoted families and scoped U/THUNK/FORCE;
v4 introduced canonical observation rules; v2 introduced fresh
binder creation and trial v3 had only the U/F instance equations. Recorded identities must be
unique and absent from all original input binders, including Lambda keys.
Replay supplies those exact fresh keys and checks complete event consumption;
subsequent work extends the log. Discarded terminal observation rolls events
back. This preserves source freshening and input declaration identity, without
matching names/shapes/hashes or trusting saved work memos. Native automatic
generation uses this same creation trace and replay algorithm. Owned binder payloads
use their inert codec contract; the original and generated keys stay distinct
after reload. `--fresh` explicitly discards a stale/corrupt trace and checks the
retained program from zero; it does not continue the old prefix. Generative
semantic declarations still need their own owner contract before qualification.

The verifier keeps a derived result-list index only within each opaque
verification handle. It reuses an exact list head, extends an immediate
predecessor and rebuilds after rollback or switching lists. This structural
index neither caches proof validity nor changes fresh logical stores, native
callbacks, fuel or replay. Unscoped low-level steps use a temporary index;
no verifier-wide cache extends borrowed input lifetimes.

Certificate-producing programs compute data, then independently check their
expanded native evidence. `IR_DATA` has empty context; an embedded result may
describe an open context without proving its regularity. Data cannot supply a
logical family, weakening/substitution premise or subject-reduction proof.
Claim checking preserves its sort; normalization leaves it unchanged. Program
operations are excluded from complete exported evidence, including otherwise
unused guard premises. Automatic rewrite data is decoded only after fresh
successful generation; the decoder itself grants no trust. Completed native
output retains neither producers nor their data envelopes. Explicit `--confirm`
continues to use the native rewrite record directly.

Exportability analysis reuses completed structural results for immutable nodes
owned by the verifier's graph, including shared premises of later certificates.
The private index lasts only for that verifier and is invalidated when a proof
program is registered. Foreign nodes use per-call scratch storage so borrowed
addresses cannot become stale cache keys. No entry certifies a type judgement,
no entry is serialized, and independent native proof checking is unchanged.
The native77/source79 semantic profiles are unchanged by this optimization.

`stage_symbols.def` fixes 123 inert symbols in eight owner domains; registering
their spelling activates no rule. The shared `elaboration_*` units replace the
former source-specific planner units. Old prototype pending vocabularies
(`source_*`/`infer_*` controls and catalog v1) are retired without an interpreter
or aliases. `--fresh` can reset a decodable stale request, not an input the
current reader cannot parse. Use its matching saved source snapshot to recover
an old workspace. V15 retains three preceding datatype join names as inert transport vocabulary;
their producer callbacks are retired. Finished native logical certificate
vocabulary from v14/v15 remains readable. V17 adds the three checked capture
rules; old native plain-schema families retain their original meaning.

The initial HOTT source adapter supports `#Act`, `#trr`, `#trl`, `#liftr`,
`#liftl` and `==`. Equality is non-associative, tighter than -> and looser than
application; parentheses admit compound endpoints. Both endpoints synthesize
independently. The left classifier selects a checked value/computation family,
whose usual phase boundary adapts the right endpoint. Forming an identity type
does not supply a witness. For example:

```text
id := \A:#U1 => A;
main := #Act @;
main :: @ == (id @);
```

Chosen universe identifications can be bound as ordinary variables and applied
or used for transport/lift. Curried family application retains a checked local
partial descriptor, with endpoints and nominal family identity explicit. Source
equality markers and checking operations are absent from completed native output;
native consumers freshly check its derivations. General scoped action and
partial/effectful witnesses still require their full theory and implementation.

The initial source boundary wraps value bodies in RETURN, quotes computational
types with U and exposes pure-total results with EXTRACT. It supports the three
universe/function/dependent-function seeds, explicit initial CBPV forms,
shared declarations and supplied source/native imports. Computed domains and
dependent annotations use fixed beta/Pi/CBPV conversion with independently
checked target types. General conversion for future owner extensions,
partial/effectful argument sequencing and the rest of the source language
remain unsupported. `ir-compile` fails before replacing
an existing output if synthesis or fresh admission fails.

The same exact-key table implementation supports graph interning and temporary
scoped memoization. Different declarations remain different references even
when their owner and payload are identical. Core does not establish typing or
interpret opaque owner payloads.

Run the current focused check:

```sh
make -f src/compiler/Makefile check
```

The default build directory is `build/compiler/` in the repository. Set
`BUILD` to choose a separate output directory for another configuration.

`ir-tool` reads `.p` or descriptive `.a` and writes a structured artifact.
It labels the output as unverified. Use `--dump` for the diagnostic text view.

```sh
make -f src/compiler/Makefile BUILD=/tmp/a-program-compiler /tmp/a-program-compiler/ir-tool
/tmp/a-program-compiler/ir-tool examples/type-infer-and-check/level0/02_dependent.p /tmp/example.a
```

Initial artifact identity/envelope forms are documented in the semantic
contract. Unknown owner payloads reject explicitly. The first parser supports
the stated lambda/Pi/universe fragment, not the complete existing language.

The R2 owner contract distinguishes computation-family instance formation from
computation transport/lifting. U of a computation identity is a well-formed
quoted type, but cannot become a value identification merely through quotation.
Tests retain opaque U identities and reject that promotion, phase changes and
transport from a CF-only contract. Chosen Pi-family witnesses can be eliminated
through three ordinary computational applications and their beta result can be
confirmed. Scoped Pi now checks the prescribed bridge premises; U/THUNK
preservation still requires its separate transport/lift/quality contract.

R3 implements a governed request with registry versions, native certificate,
work prefix and candidate residual. Its initial admission policy freshly
validates the prefix with the same engine and reports validation cost separately
from useful work. Both native checking and supported source-module compilation
resume through that API. This does not implement arbitrary runtime Solve or
validation skipping, or establish a performance gain. Inert I/O grants no admission.

The Pi owner now checks prescribed scoped Pi families and annotated lambda
witnesses using the exact extended boundary and triple frame. The new native
certificates are `#proof_scoped_pi_v1 pPi pB pR pBx pS` and
`#proof_scoped_lambda_v1 pLambda pB pPi01 pBx pBody01`.
`#proof_scoped_witness_v1 pSource pB pFamily pWitness` is the shared HOTT
boundary rule checking a derived value/computation witness against its prescribed
action and classifier; ordinary triple applications supply Pi-application
witnesses. It adds no second application inference algorithm. Pi instance, annotated lambda and formed
annotated-lambda application conversion delegate the existing action algorithm.
Unknown/neutral function action and U/graded rules remain outside this coverage.
Native tests cover chosen same-endpoint relations, dependent codomains, changed
boundary prefixes, alpha/capture, nontrivial reindexing and source consumption
of an independently admitted lambda-action descriptor. Bounded pure action also
resumes in a fresh graph through the existing computation driver.

Source `#Act` now plans the supported scoped Pi/lambda/application and F/RETURN
certificates through the same computation driver. The source owner registry
routes typed action requests by subject/classifier, with HOTT structural
fallback. Pi builds checked frames, CBPV handles its own constructors, and HOTT
builds diagonal context boundaries from existing maps, families and centers.
Checked context-of and parent-context proof rules express context regularity.
Body/classifier formation reuses native IR synthesis independently of `::`.
No recursive C evaluator or second syntax graph is added, and successful native
artifacts contain none of the source planning operations. Dependent/ambient
lambdas, shadowing, computed domains, maximal bounds and source/provider deletion
are covered. Chosen total-F/U families, scoped U/THUNK/FORCE and EXTRACT now
compose checked witnesses; non-returning/graded U and higher cases remain open.

The exhaustive raw-induction allocation test partitions the complete discovered
interval into isolated subprocesses, each with a fresh runtime and input.
`IR_TEST_WORKERS` selects the positive worker count (default: at most eight).
The C test binary without arguments retains the complete serial sweep;
`--cases-only` and `--fault-range begin end` support the checked scheduler.
Worker ranges must cover the exact interval without gaps or overlap. This
changes verification scheduling, not allocation coverage or runtime semantics.
