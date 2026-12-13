# IR Rewrite Semantic Contract

## Problem List

1. Preserve minimal Core while making semantic dependencies explicit.
2. Treat checking, simplification and execution as staged computation.
3. Specify A Program's higher equality and residual verification states.
4. Form nominal datatype schemas through existing typed computations.

Date: 2026-10-17
Status: historical rule/evidence reference. New implementation work and the
current readable-IR proposal are tracked in the
[2026-10-30 plan](2026-10-30-IR-PROGRESS-AND-PROOF-COMPLETION-PLAN.md).
Baseline: `35638830` plus the local edits preserved in
`archive/2026-10-17-pointer-core/snapshot.json` and the new
`src/ir_rewrite/` implementation (promoted by user request on 2026-10-25;
historical input manifests retain the former prototype path). This document
supplied rules/evidence to E1/E3/E4 of the
[historical epoch plan](2026-10-17-IR-REWRITE-IMPLEMENTATION-PLAN.md).
The 2026-10-30 successor is now the only implementation work list; dated
proposals below retain their provenance and are not independent work queues.

## 1. Minimal Core and Semantic Owners

### Subjective (User)

- 2026-10-17, English paraphrase: Core is minimal lambda calculus; CBPV/HOTT
  type structures are references to their local verification units. Keep one
  representation/algorithm for the same concept rather than compatibility fixes.
- 2026-10-17, English paraphrase: separately declared same-shaped families stay
  distinct. Name-preserving and name-swapping correspondences are distinct
  explicit choices; elaboration must not choose one automatically.

### Objective (Code)

- The new Core implements only Lambda, Application and Reference. Semantic
  objects are fresh nominal identities with opaque owner/payload references.
  Its exact-key table resolves collisions by comparing complete keys; hashing
  neither identifies different declarations nor validates an imported result.
- Substitution and alpha comparison use explicit scoped traversal stacks and
  memoization. Beta contraction calls that same simultaneous substitution.
  No type-owner source/header is required to build Core.
- Prior tests pass O2 and ASan/UBSan/leak checking. These establish tested
  structural properties, not conformance of unimplemented type owners.

### Assessment

**Term algebra.** With binders `x` and semantic references `r`:

```text
t ::= ref(x) | ref(r) | lambda(x,t) | app(t,t)
```

The two kinds of reference share one Core constructor. Binders and declarations
have identity; a printed label or a matching payload shape is not that identity.
Alpha equivalence renames bound variables only. Free references and semantic
declarations must agree exactly. Alpha equivalence is an operation, not an
interning or declaration-merging rule.

**Core dependency contract (agent decision, 2026-10-18).** Freeze this term
algebra for the restart. `core.h` requires only standard size declarations;
Core implementation may depend on the shared low-level allocator/tables and
the C library. These support units must not call type-owner implementations.
Pi, CBPV, HOTT, modules, checking requests and target realization remain above
Core. Surface typed binders lower to the owner-reference encoding below;
formation judgements do not add a Core term constructor. The optional borrowed
identity-supply hook creates nominal binder keys and transacts host allocation
events. Its governed trace checking belongs above Core; it cannot inspect a
type or establish equality. Structural substitution/alpha/beta never dispatch
semantic owners. Independent Core builds and symbol checks enforce this
dependency boundary; their success does not prove owner metatheory.

**Substitution.** `t[sigma]` is simultaneous capture-free substitution. The last
mapping for a binder wins; replacement terms are not recursively substituted.
Entering a lambda shadows its binder's mapping. If a replacement would capture
that lambda's binder, allocate a fresh binder and rename its bound occurrences.
Semantic references are inert under Core substitution. Owner metadata attached
to a freshened binder remains opaque; this operation establishes no typed rule.

**Natural universe levels, v10 decision (agent, 2026-10-19).**
The bounded v9 prototype's level ceiling is not adopted as a theory axiom.
The v10 owner profile uses finite canonical decimal naturals: zero is `0`;
every positive numeral begins with 1--9 and has only decimal digits. A scalar
view borrows bytes; graph-owned copies/successors retain immutable bytes. These
are inert owner payloads, not dependent terms or additional Core constructors.
Canonical level equality identifies the same numerical index, not separately
declared types or chosen families.

The natural unit implements length/lexicographic ordering, successor and maximum.
For canonical decimals, differing lengths order the numbers; equal lengths
order lexicographically. Successor increments the last non-nine digit and
zeroes its suffix, or prefixes one to an all-nine carry. Both cases preserve
canonical spelling and increase the represented natural by exactly one.
Maximum returns one supplied value. This argument concerns finite scalar
arithmetic, not higher equality, type preservation or normalization of programs.

The intended universe rule remains `Gamma ctx => Gamma |- U_i vtype U_succ(i)`.
For every finite index, successor has another finite index when allocation
succeeds. The old machine-maximum classifier therefore no longer lacks a
successor merely because of integer overflow. Resource exhaustion is an
operational fault, not a maximum universe, failed logical claim or self-typing
rule. Re-establish owner formation/phase guards after integration; arithmetic
alone does not prove regularity of all Pi/CBPV/HOTT judgements. Keep the native
rewrite API's explicit formation input, since it consumes a supplied derivation
rather than an assumed global theorem.

Fuel, saved-prefix lengths and versions remain bounded operational words.
Checked conversion from a canonical natural rejects values beyond UINT64_MAX
without changing output. Shared canonical natural records, scanning and bounded
conversion replace the duplicated Pi/scalar representations and loops. Distinct
semantic owners retain the universe/metadata roles; metadata bounds must not
limit logical universe indices. Native/source v10 commits to this changed
formation domain, even though the `#Udecimal` surface spelling stays the same.

The [isolated three-file foundation](evidence/2026-10-19-universe-levels-foundation/verification.json)
passes O2 and ASan/UBSan/leaks. It was outside the frozen v9 pin. Subsequent
v10 integration uses this same scalar representation in Pi/HOTT and bounded
metadata. Fresh focused tests derive the former ceiling's classifier formation,
exact 4,096-digit successor and mixed-level Pi bounds; self-type claims reject.
Large-level source actions and source-free native rewriting also pass. The
[complete v10 qualification](evidence/2026-10-19-restart-universes/verification.json)
pins 116 files and passes all 32 O2/ASan/UBSan/leak groups and 27,593 CLI
allocation points per configuration. These cases establish the stated numeric
and initial context/naming contract, not global regularity, substitution
preservation or higher coherence.

**Judgements, contexts and naming (agent specification, 2026-10-19).**
Use the following distinct judgements; U_i is the canonical Pi-owned universe
at natural i, not the similarly represented bounded metadata constant:

```text
Gamma ctx
Gamma |- A vtype U_i        Gamma |- C ctype U_i
Gamma |- a value A         Gamma |- m computation C
Gamma |- s local K         data(result, tag)
```

LOCAL classifiers describe their owner's checked family/map/boundary judgement;
they need not themselves be internal value types. DATA is outside these logical
judgements and carries no context regularity. A displayed context sequent uses
Gamma in both its context and subject fields, with no_classifier; this encoding
does not assume its own formation. The fresh context proof establishes it.

Context formation is epsilon ctx, then Gamma,x:A ctx from Gamma ctx and
Gamma |- A vtype U_i, with x an IR_BINDER key absent from Gamma. The domain
derivation must establish its declared scope; a new owner cannot smuggle a free
future binder inside a scalar payload. `context_extend Gamma A x` is descriptive
syntax, not its formation proof. Variable lookup returns the exact declared
key and its dependent type in the complete checked context. Types may refer to
earlier context keys; names and payload shape never select another key.

Weakening preserves a checked non-context, non-DATA judgement from Gamma into
a checked extension Delta whose prefix agrees with Gamma. Context encodings
keep their binder keys as explicit reference operands. Thus ordinary Core
alpha comparison renames Lambda-bound keys, not free context/declaration keys.
A similarly shaped separately allocated context is not an automatic renaming
of Gamma. An explicit checked context map sigma:Delta -> Gamma instead supplies
typed values for the formal telescope, checking each dependent domain after
the preceding substitutions. Reindexing substitutes both subject and classifier
through the same simultaneous capture-free Core operation; it excludes DATA
and context-formation conclusions. HOTT owner-local dependencies remain explicit
operands, including the selected family/center, so reindexing does not choose
a different correspondence.

For the initial rules, U_i vtype U_succ(i); a checked value at U_i can be viewed
as a value type, and a checked value type at U_i as a value. Computational Pi
has a value domain and computation codomain; formation uses max(i,j). This is
not universe cumulativity: no rule silently changes a classifier U_i to U_j
because i<j. U_i:U_i and a wraparound successor remain invalid. A computation
type's universe bound is not value inhabitance. Literal successor formation
removes v9's numeric-ceiling counterexample; general classifier regularity and
typed substitution still require the individual owners' preservation arguments.
The rewrite interface therefore retains an explicit checked formation input.

Source names resolve sequentially to graph terms; a later binding shadows lookup
without changing earlier edges. Lambda-local names shadow module aliases;
intrinsic names resolve in their separate namespace. An alias reuses its term.
A future declaration-form owner must create a fresh semantic declaration for
each independent declaration occurrence, even with identical schema, while
keeping the schema in ordinary operands. Existing #object transport already
preserves distinct records and shared uses; typed ADT declarations remain E6.
Consequently T1.one and T2.one stay tied to their chosen declarations; a selected
one-to-one or zero-to-one correspondence is additional explicit data/evidence.
Reading an artifact relocates reference records bijectively within that load;
independent loads are not merged by names, hashes or shape. Supplied modules
share references only through the explicit import contract below.

These rules map to verify.c's context/claim rules, context_map.c's typed maps,
pi_verify.c's formation/use rules and module.c's scoped name resolution at the
v10 source pin. They specify the initial language's scope/identity/level contract;
they do not constitute a general owner soundness or higher coherence proof.

**Dependencies belong in terms.** The selected architecture represents a typed
lambda and Pi former as owner references applied to ordinary Core operands:

```text
\x : A => b       represents lambda_owner A (lambda(x,b))
(x : A) -> B      represents pi_owner A (lambda(x,B))
```

These are descriptions of internal encoding, not new surface syntax. The raw
lambda binds the variable; its owner's ordinary application edges retain its
domain. Thus substitution traverses dependent annotations by the same algorithm
as executable code. Creating a second hidden annotation AST would defeat this
property. Source labels are diagnostic metadata, not semantic identity.

The same rule applies to F/U, Id/Act, declarations and proof constructors: term
dependencies are explicit operands. Opaque payloads contain inert scalar data
and nominal tokens, not a hidden mutable type/checking graph. A declaration's
schema/parameters must be explicit term dependencies rather than free variables
hidden inside an opaque payload.

Each semantic owner specifies reference identities, formation/use rules,
computation equations and inert literal/serialization handling. Owner registration
does not establish a term's type. Core does not inspect a CBPV/HOTT payload or
acquire an additional term tag when a module is added.

**Minimal owner interface, fixed for the initial profile (2026-10-18).** The
following C interfaces are implementations of one shared-IR contract. Their
borrowed state and temporary views are not another authoritative graph.

| Responsibility / interface | Owner obligation and admission boundary |
| --- | --- |
| Reference/literal registration in `language.h` | Allocate nominal identities; codecs validate kind/owner/version and canonical inert scalar payloads. Dependencies remain ordinary operands. No codec result supplies typing. |
| Computation `ir_rule` in `compute.h` | Return neutral, one rewrite, explicit operand demand or explicit blocking; distinguish invalid work from operational fault. No private recursive evaluator, host I/O or proof acceptance. |
| Checking `ir_proof_rule` in `verify.h` | Consume freshly checked leading premises, validate remaining untrusted parameters and every context/classifier condition, then return a conclusion or pending checking IR. Rejection and allocation fault remain distinct. Only a completed fresh verification handle admits the result. |
| Action `ir_action_owner` in `hott.h` | Define raw action separately from qualified fixed equations. `pure` declares the preserved fragment; `observe` supplies only explicitly qualified witness observations through the same scope decoder. Register before sealing; re-establish preservation when extending the typed domain. |
| Elaboration `ir_elaboration_owner` in `elaboration.h` | Plan ordinary IR requests by semantic reference/classifier for source compilation or native generation. Descriptors from callbacks are untrusted until native certificate/claim admission. Preserve invalid versus operational status; authored `::` supplies no synthesis hint. |
| Program `ir_verifier_program` in `verify.h` | Compute IR_DATA artifacts through the same engine; no immediate or pending logical conclusion is admissible as a program result. Freshly check expanded program-free certificates before publication. Data decoding alone grants no trust. |
| Persisted work `checkpoint.h` | Retain governed certificate/dependencies/profile/strategy/prefix/residual as IR. Reconstruct checking through the same driver; never deserialize callback pointers, C stacks or trusted memo flags. |

Rules and semantic state are immutable during a step; canonical literal
interning/allocation is allowed. Registry and graph lifetimes outlive borrowed
handles. The checking base consists of the registered native rules, qualified
equations and their documented local preservation/regularity obligations;
registration is not a proof of an owner's soundness. Unknown names, codecs and
unsupported rules fail explicitly at their documented loading/checking boundary.

The initial payload API uses canonical identifier bytes plus a versioned codec
name. A later binary view must encode those same identities/versions/scalars
and explicit graph references, preserving the relocation bijection; it may not
introduce hidden dependent terms or extra acceptance authority. No separate
binary wire format is required by the initial text-artifact milestone. Per-owner
rules and future owner-specific theory remain the main Plan's open obligations.

**Fresh reference transport, agent implementation decision.** An artifact may
declare `#object name #codec_version payload;`, where the payload is a canonical
identifier literal decoded by that owner. The codec fixes the reference kind
and owner and produces only inert scalar metadata. The shared language layer
allocates the reference identity afresh; the decoder cannot return an existing
declaration. The record's label preserves sharing within the loaded artifact.
Equal owner/payload records remain distinct, including owned binders. Loading
the same artifact twice creates two independent identity spaces unless an
explicit supplied module shares its references. This is not content-addressed
global linkage or proof acceptance.

Codec names are versioned and must be unambiguous by owner/name. Unknown codecs,
invalid literals and duplicate identity labels reject without replacing the
prior module. Loading allocates/describes only; no checking or Solve occurs.
Schema, context, type and term dependencies remain explicit ordinary edges.
The identifier-literal transport can encode scalar bytes but is not permission
to hide a term graph or process pointers in a payload. Existing canonical
intrinsics retain their registered identities and are serialized by name.

The structural preservation argument is a relocation bijection on reachable
reference objects: allocate one fresh object per record, reuse that allocation
for every occurrence of its label, and retain different allocations for
different labels. Lambda/Application/Reference reconstruction then preserves
binding and sharing under that bijection. Owner-specific encode/decode fidelity
is a separate premise, not established by the generic allocator. Nominal tokens
have no scalar fields; the strict declaration_v1/v1 codec satisfies this premise
without shape interning. Cross-load comparison of free nominal references is
not ordinary alpha comparison, because each load has fresh identities.

Fresh local tests at the source manifest cover separate equal-payload tokens,
two different correspondence terms, shared aliases, owned binder metadata and
capture avoidance, rejection of bad/unknown codecs, and inert CLI nominal
round trips in fresh processes. All seven focused groups pass O2 and
ASan/UBSan/leak checks. [Inputs/results](evidence/2026-10-17-restart-foundation/verification.json).
These tests do not prove that the correspondence terms are typed isomorphisms.

### Plan

Completion criterion: E1/E3/E4 must check exact sharing, free/bound distinction,
nominal separation, simultaneous capture-free substitution and explicit type
dependencies. The executable Core is an initial result; owner implementations
and full term/module round trips remain required by the main Plan.

## 2. One Computation Framework, Explicit Staging

### Subjective (User)

- 2026-10-29, latest design hypothesis, English paraphrase: consider correctly
  persisted equality/HOTT evidence as sufficient reusable compilation progress
  before proposing additional persistent state. This does not choose a new
  equality rule or approve a concrete representation.
- 2026-10-29, latest request, English paraphrase: propose the information that
  genuinely needs to be retained in the intended readable IR, with inferred
  contexts and a concrete explanation of reuse.
- 2026-10-29, superseding design clarification, English paraphrase: the intended
  IR is human-writable and does not declare contexts as separate data; contexts
  should be inferred. Distinguish this syntax from internal checking controls.
- 2026-10-29, latest design concern, English paraphrase: demonstrate how to
  write contexts as IR data; the earlier textual example left `gamma` undefined.
- 2026-10-29, latest historical question, English paraphrase: establish what
  the preceding implementation actually stored in `.a` or `.ao` artifacts.
- 2026-10-29, latest clarification question, English paraphrase: illustrate
  the actual text data needed to record verification progress and reuse it.
- 2026-10-29, latest design question, English paraphrase: determine whether IR
  needs additional information recording completed verification work.
- 2026-10-29, latest instruction, English paraphrase: fix repeated structural
  inspection within a single run before further proof-stage work. This does
  not authorize trusting serialized proof results without their evidence.
- 2026-10-29, current status question, English paraphrase: investigate whether
  repeated analysis of the same data cannot retain its intermediate results in
  IR, and explain whether this challenges IR rewriting or the implementation.
- 2026-10-17, English translation/paraphrase: compilation and type checking are
  computation preceding runtime; the distinction is their staging. Consistent
  philosophy and elegant shared algorithms take priority over migration size.
- 2026-10-17, later user correction and planning follow-up, English paraphrase:
  distinguish authored `a :: A` expectations from compiler-assured `a ::: A`
  statements, with `:::` provisional. Record the review corrections in the Plan;
  R1 specified this distinction before changing its implementation.
- 2026-10-17, English paraphrase: .p/.a have almost the same syntax, and Solve
  advances an artifact to another artifact by rewriting code.

### Objective (Code)

- At `35638830` plus the current prototype edits, Core, parser/artifact I/O and
  the common owner-dispatched computation driver and Pi/CBPV certificate
  verification and initial source synthesis are implemented. General source
  conversion and typed HOTT remain unfinished. The staged archive's old Core/Identity
  tests and four seed programs pass; those results do not qualify new owners.
- Historical source-action verification passes twenty-one O2 and ASan/UBSan/leak groups at
  [81 pinned inputs](evidence/2026-10-17-restart-source-action/verification.json).
  Initial source/native Pi/CBPV/HOTT checking covers independent ::, chosen
  families/transport/lift, == formation, pure confirmations and compiled-provider
  use. Native I/O/admission link no source processor; Core links no type owners.
  General source/theory/scoped/graded/higher rules remain unfinished.
- Canonical quotation qualification, 2026-10-18: all 27 O2 and ASan/UBSan/leak groups pass
  at the [99-input quotation pin](evidence/2026-10-18-restart-quotation/verification.json).
  Canonical total-F/U observations and selected EXTRACT compose existing native
  certificates; direct pure-driver depth-1/2/3 and closed/iterated confirmations
  establish computational progress. Eight profiles cover 25,825 transient
  allocation points per configuration. Core/compute bytes match the earlier
  source-stage pin, all 626 baseline files remain intact, and native clients
  link no source processor. Full E1/E4/E6-E8 and the general U/higher/runtime
  obligations remain unfinished; policy v4 qualifies only this stated profile.
- Current chosen returning/quoted qualification, 2026-10-18: all 28 O2 and
  ASan/UBSan/leak groups pass at the
  [100-input pin](evidence/2026-10-18-restart-returning/verification.json).
  Exact S/R quality, four fields, canonical typed substitution and prescribed
  scoped U/THUNK/FORCE pass with phase/choice/witness/grade negatives. Whole/
  split native and dependent/nested source work agrees after input deletion;
  an exported native family is consumed after provider/source removal. CLI
  faults cover 25,832 allocation points per configuration, with separate direct
  observation fault checks. Core/common compute and the 626 baseline files are
  unchanged. This v5 returning fragment does not close non-returning/graded U,
  full E1/E4/E6-E8, higher coherence or general runtime/target realization.
- Checked dependent maps and reindexing preserve source telescope binding,
  free nominal types and HOTT local descriptors. Composition reuses typed
  substitution. Wrong phases/domains, forged maps and nominal conflation reject;
  capture avoidance and fresh native reconstruction pass. Initial checked
  selected-boundary construction/projection and scoped variable/constant action
  now pass, including reducible annotations and distinct centers. General
  dependent former/computation action and higher coherence remain unfinished.
- CBPV-owned TOTAL/empty F/RETURN preservation now passes with selected value
  families/witnesses, source/destination capture, contextual reindexing and
  fresh native reconstruction. Partial F and dependent THUNK action remain
  unqualified. Source F-identity and explicit extracted evidence pass without
  original sources. Obtaining HOTT conversion seals owner registration; pure
  qualification and raw action share one scope decoder/owner lookup/algorithm.
- Pi-owned chosen computational families now check endpoint independence and
  the exact two-argument/selected-witness context. Their pure instance equation
  uses the same telescope constructor as raw Pi action and ordinary Core beta.
  Native lambda witnesses, distinct same-endpoint family choices, maximal
  bounds, forged descriptors and source/provider deletion pass. This is typed
  Pi correspondence infrastructure, not completed canonical scoped Pi Act.
- A follow-up neutral dependent-type probe failed at the historical conversion
  manifest: `main := \u:(#U (#F #TOTAL #empty_effects #U1)) =>
  \x:(#EXTRACT (#FORCE u)) => x;`. Strong normalization treated a neutral strict
  operand as blocked. The common driver correction and source regression now
  pass; this was a verified limitation of the prototype, not an old-code bug.

### Assessment

**Computation.** One driver performs explicit root beta contractions and the
fixed computation equations of selected owners. Checking requests, pure
normalization and execution use this driver with their stated demands and
capabilities. There is no independent checkpoint replay interpreter or separate
runtime beta/substitution implementation.

**Readable context representation, user clarification and agent correction
(2026-10-29).** The intended readable IR derives contexts from lexical scopes,
declared or inferred binder classifiers, and referenced declarations. The
current native verifier's explicit context terms are an implementation format,
not a requirement to add Gamma records to that syntax. Reusable open facts must
keep their binding scope or abstract their dependencies as ordinary parameters;
they cannot lose binder identity when moved or shared. Internal contexts may be
retained or indexed to avoid repeated work. The exact readable encoding of
cross-request progress is still a proposal, not an approved wire protocol.

**Equality-first refinement, agent recommendation following the user's
hypothesis (2026-10-29).** Completed semantic progress can be represented by
ordinary scoped definitions, existing typed assurances and named equality
witnesses connecting original expressions to materialized results. Make this
the primary readable representation; the broader inventory below does not
require a separate serialized verifier database. Reuse a saved result directly,
and use the retained witness with checked congruence/Act or transport where a
dependent consumer requires it. Endpoint agreement does not identify distinct
correspondences, and adding a witness does not extend fixed conversion.
Contexts follow lexical scope as above. A suspended stage may start from its
last saved semantic boundary; exact resumption inside an unfinished stage
additionally uses residual computation. Equality facts alone do not encode its
control position. Preserve existing exact-resume and budget/replay gates;
no new persistent continuation format is a prerequisite for the measured
same-run repair. Persisted facts still need validation under the artifact's
fixed dependencies; share that validated work across requests in one run.
Storing equality proofs alone does not eliminate repeated checking of those
same proofs. The existing original/reduced/confirmation path is the starting
point, not a demand to finish all higher HOTT rules first.

**Persistent contents proposal, agent recommendation (2026-10-29; read with the
equality-first refinement above).** Keep the
readable artifact as a scoped program containing completed products and their
justifications, plus residual computations only when suspension is required:

| Persistent content | Representation and purpose |
| --- | --- |
| Resolved definitions and bindings | Ordinary definitions, explicit parameters and declaration/import references; preserve elaboration choices that cannot be reconstructed uniquely. Reachable dependency definitions must be embedded or available at a fixed revision without the original `.p`. File-local names suffice where they already preserve identity. |
| Materialized products | Named inferred types, reduced terms, elaborated declarations and reusable proof helpers. Consumers reference these products directly rather than invoke the original producer again. |
| Assured facts and justification | Preserve authored `::` separately from completed `:::`. Logical proofs remain ordinary terms. Keep a checkable compiler derivation where a reusable compilation result needs it; its rule/premise references encode dependencies. A full derivation for every incidental check is not mandatory readable syntax. |
| Remaining work, if suspended | The target, exact residual computation/continuation and references to completed inputs, including unresolved obligations needed by that continuation. A work counter alone cannot resume an interrupted inference or reduction. Owner state must be expressible through ordinary terms, not a second execution engine. |
| Artifact compatibility | One profile/version for the relevant checker/equations and fixed imported dependencies. Fingerprints may identify compatible inputs; they neither validate a proof nor identify distinct nominal declarations. |

For example, the readable *shape* of a completed reduction is:

```text
before := original_term;
after := reduced_term;
after ::: ResultType;
witness := equality_evidence;
witness ::: before == after;
```

The identifiers on the right stand for actual scoped terms, not new intrinsic
constructors. This is an explanatory proposal, not a complete executable input.
The equality evidence must retain the chosen family/path/Act witness when
applicable. A definitional reduction can instead retain its typed reduction
derivation; producing a new higher equality is not required for every compiler
operation. Neither form extends global conversion merely by being present.
References from the continuation or exported program must select `after` to
avoid re-running its producer. Open products stay in their lexical scope or
abstract their dependencies into ordinary parameters.

Do not persist duplicate Gamma tables as a readable-IR requirement, host hash
tables, a separate list of dependencies already expressed by references,
percent-complete flags or every obsolete intermediate version. Retain the
closure needed by exports, reusable products and pending work. Restoring the
syntax does not by itself restore checked authority: within one run, share
each validated derivation/result across requests under its fixed assumptions.
Validation after reload is a separate contract; the current native checkpoint
replays its prefix. A faster persistent validation cache is deferred until a
specific need and trust boundary are established. The immediate measured
same-run duplication does not require adopting a new persistent format.

Current-code comparison, fresh source inspection at `35638830` plus scan79
local edits: `rewrite.c` already retains original/reduced/confirmation
descriptors and `inferred.h` pairs a derivation with a descriptive judgement;
`checkpoint.h` retains a registry, strategy, certificate, prefix and residual.
Those native structures are not yet the readable presentation above. The
single implementation work list remains restoration plan P4; this proposal
does not qualify a new wire format or complete the general theorem.

**Fixed conversion, agent implementation decision (2026-10-17).** Definitional
conversion uses only the explicitly configured pure equations of Core and
qualified semantic owners. For the initial fragment these are beta, annotated
lambda exposure, FORCE/THUNK, EXTRACT/RETURN and BIND/RETURN, structural scoped
HOTT laws and diagonal fields, and the owner-qualified TOTAL/empty F/RETURN
action, chosen/prescribed computation-Pi instances, annotated lambda action and
formed annotated-lambda application action described below. Host realization,
source inference, checking controls and unqualified HOTT actions are excluded from the
pure equation registry. Internal HOTT equality witnesses do not extend it.

The dated native77 extension in section 4 additionally admits total/pure
`EXTRACT(BIND M k) -> EXTRACT(k (EXTRACT M))`. Its typed quality contract and
preservation argument are explicit there; it is not an unqualified monadic law
or a consequence attributed to this initial beta-only fragment.

The initial preservation obligations reduce to value substitution and context
conversion for the shared judgements. Annotated-lambda exposure followed by
Core beta substitutes a checked value of A into a computation of C(x), yielding
C(a). FORCE/THUNK preserves C directly. EXTRACT/RETURN preserves A and is admitted
only at TOTAL with empty effects. BIND/RETURN becomes application of its checked
continuation to that value; the initial independent-codomain condition makes
the result type unchanged. Congruence requires these arguments under binders
and in type operands, using capture-free Core substitution and conversion of
context entries. This is the working preservation argument for the initial
rules, not a proof for effects, general dependent BIND or future HOTT owners.

A normalization request advances one contraction with the same
`ir_compute_step` implementation used by execution, stores the current term as
ordinary IR and repeats under the caller's budget. Completion yields a
descriptive normal-form wrapper. A conversion check freshly constructs two
requests from checked premises and accepts only alpha-equal completed results.
Each successful check therefore has finite reduction paths to a common reduct;
this is sound for the congruence generated by the fixed equations. General
confluence/completeness and termination for future owner extensions remain
separate obligations; divergence or a blocked demand is not equality.
Agent correction following the neutral dependent-type probe: a strict demand
whose operand is neutral remains blocked for weak-head execution, but strong
pure normalization retains that neutral elimination and normalizes its other
operands. An owner's explicit unsupported/blocked response remains blocked in
either mode. A neutral normal form is a symbolic expression, not a returned
value, effect realization or termination proof. Implement this distinction in
the common driver rather than a CBPV-specific normalization workaround.
Emitting the normal-form wrapper is an explicit charged transition; observing
a terminal computation thereafter is uncharged. Zero fuel never invokes a
rule. A saved normalization request retains its current term and resumes the
same deterministic contractions without a private traversal stack.

Local certificate rules may return either an immediate sequent or an explicit
checking computation. The common verifier commits that certificate's conclusion
only after the latter computes a sequent; its work list and memo do not advance
early. The opaque fresh handle runs a fixed, explicitly registered computation
registry. Stored normal-form wrappers or continuations supplied as certificates
are rejected as before. This unifies computational rule checking with the
existing certificate DAG instead of calling an unbounded C evaluator inside a
rule callback.

**Initial intrinsic import contract (agent decision, 2026-10-18).** The
supported directive is `#import name;`, where name is one ordinary identifier.
It is recognized only in statement position; `import` itself is an ordinary
name, including a definition or lambda binder. A directive supplies no typing
evidence and is not a runtime effect/function merely because it has a # prefix.

The caller explicitly supplies already loaded provider modules in the same
language/reference namespace. The CLI supplies them through ordered
`--imports path` arguments; each provider can use earlier providers. Relative
paths use the invocation's working directory through ordinary file loading.
There is no implicit source-directory lookup, package search or network load.
Each directive scans those providers for their most recent definition with
that export name. No match reports a missing supplied import. Multiple matches
are accepted only when their exact term reference agrees; separate loads or
same-shaped declarations do not become the same export. Otherwise resolution
reports ambiguity. Repeat supply of one module preserves that module's sharing.

The imported alias becomes available after its directive, in the ordinary
sequential module namespace. Later source definitions/imports can shadow names;
existing terms retain their earlier references. Lambda locals shadow module
names, and intrinsic references resolve separately. Source shadowing does not
merge nominal declarations. Artifact object/alias labels have the stricter
unique-label rules of the artifact format.

Every matching provider is retained as a dependency, with repeated module
pointers deduplicated. Saving/compilation traverses the full dependency closure
in postorder, checks required sibling obligations, and rejects cycles before
publication. Output contains the relocated shared references and required
statements rather than a request to reload the provider. Native consumption
and governed source-task continuation consequently need no original paths.
`tests/module.c`, `tests/reference.c`, `tests/frontend.py` and source/module
CLI cases exercise these boundaries. This specifies the implemented explicit
supply mechanism; general module linkage and the rest of the source grammar
remain required by the main Plan and capability manifest.

**Local verification contracts, agent examples (2026-10-17).** The following
are contracts of the current prototype operations, not a universal Oracle API.
Both operations are semantic References applied to ordinary IR arguments;
their owners can return a conclusion or pending checking IR through the same
certificate DAG.

| Owner operation | Checked inputs and local conditions | Conclusion and pending work |
| --- | --- | --- |
| CBPV `#proof_bind_v1 pm pk` | Same-context computations `m : F TOTAL empty A` and `k : Pi(x:B,C)`; `x` is absent from `C` | Computation `BIND m k : C`, guarded by fixed conversion of `A` and `B` |
| HOTT `#proof_boundary_extend_v1 pb pl pr pf pp` | Checked prefix boundary, two one-entry extended endpoint maps with matching source domains/prefixes, value family and selected value witness in the destination context | Extended local boundary; guards check family endpoints against substituted source type, the family against its prescribed scoped action, and the witness classifier against that family's instance at the mapped values |

For BIND, a nontrivial guard is the ordinary IR computation
`#fixed_equal_v1 result (#normalize_v1 B) (#normalize_v1 A)`, where `result`
is the descriptive conclusion sequent. The HOTT operation composes the same
guard constructor for its obligations. Alpha-equal inputs need no normalization;
otherwise each normalization advances through the common pure driver. A
successful guard returns its supplied sequent, and the fresh verifier's commit
transition records that result for the original certificate. Mismatch rejects;
fuel exhaustion leaves the explicit guard/normalization request pending and
admits no conclusion. Neither owner runs a private recursive evaluator.

The selected boundary's source annotation may itself contain a checked CBPV
EXTRACT of an annotated-lambda computation. In the boundary regression it
mentions a source variable but reduces to U1. CBPV/Pi pure rules normalize that
annotation; HOTT then checks the prescribed family through the same guard.
This composes local contracts without a CBPV branch in boundary extension or
any type branch in Core. Saving those certificates and freshly checking them
after reconstruction passes at the boundary input manifest. This example does
not qualify general HOTT action on F/U or computation Pi. Saved requests and
sequent displays remain descriptive; trusted cross-process verification-progress
reuse is still an E5 obligation.

Conversion of a value/computation requires its derivation and formation of the
target value/computation type in the same context. It preserves the program
subject and changes only its classifier after fixed conversion succeeds.
Normalization of a checked formation judgement reduces its subject;
normalization of a checked value/computation reduces its classifier and leaves
runtime code untouched. Context formation is retained. These rules require
reduction preservation for the registered pure equations; they do not introduce
equality reflection, eta, a universe collapse or an assumed isomorphism.

Checking is not permission to execute arbitrary effects. Runtime realization of
an external request is an explicit capability; pure checking can inspect the
request's type and computation description without performing it. A request
left neutral is not an empty effect row or a termination proof.

**Fuel.** The new operational contract counts completed public primitive
transitions: a beta contraction, an owner computation/checking-rule transition,
or a documented driver transition. It does not claim a wall-clock bound for a
finite substitution, allocation or primitive rule. The deterministic demand
strategy and every charged transition must be specified before cross-process
fuel comparisons. A save/load does not advance computation implicitly.

At a public stopping boundary, persist the residual expression and unfinished
demands in governed IR forms. A private stack may optimize computation between
boundaries, but exact resumption cannot depend on unstated private state. A new
budget definition must preserve the required split/whole behavior; matching old
and new internal step numbers is not assumed by this architecture rewrite.

**Expectations and assurances, R1 agent decision (2026-10-17).** Statements
above Core have distinct expectation and assurance kinds. Source `t :: T`
requests a judgement; artifact `d ::: A` records a producer's assurance. A
supplied assurance is descriptive until its evidence is freshly admitted.
`:::` is accepted only inside the explicit artifact envelope; a source file
cannot turn an unchecked assertion into a compiler result by changing colons.
Both forms use the same inert term grammar and preserve their kind on load/save.

In a compiled artifact, d is an inferred descriptor containing a certificate
and its complete context/subject/classifier judgement. A is the explicit native
classifier term, including the phase adaptation required by the source check.
The original expected type is independently synthesized and lowered; it is
not discarded in favor of the left term's independently inferred classifier.
The conversion certificate retains both the original left derivation and the
expected-type formation derivation. Native consumers need neither source
elaboration nor the original source text to check the resulting judgement.

A successfully compiled authored expectation emits `d :: A` and `d ::: A`
as distinct records sharing the exact same descriptor and classifier graph
nodes. That pair is the origin association: an assurance discharges that exact
native obligation, including its context and nominal references. Statement
occurrences keep their order; identical obligations may share evidence, without
inventing a semantic identity for source locations or merging declarations.
Original spelling/locations are not an authoritative second AST. Definitions
also receive assurances of their inferred judgements, without inventing an
authored expectation. Existing native assurances can be reused after fresh
checking; duplicate assurances of the same graph pair need no duplicate record.

Example: `main := @; main :: #U1;` compiles to a definition descriptor d plus
an expectation `e :: #U1` and assurance `e ::: #U1`. e has value phase and a
conversion derivation; d may retain its formation phase. Each assurance's
judgement phase is carried by its descriptor; formation and owner-local judgements may also
be assured, rather than being silently reclassified as values. The expectation
has already passed source term/annotation phase adaptation, and native authored
expectations require value/computation descriptor phase. A computation's source
annotation A can therefore appear as F(TOTAL,empty,A) in the explicit native
obligation, while a value's computation-type annotation is quoted with U.

Failure example: `main := @; main :: @;` publishes no replacement output and
no assurance. A pending/unproved `::` record can be loaded/resaved inertly,
retaining its kind and no generated assurance. The blocking compiler publishes
only after its checks finish; resumable pending publication remains R3/E5 work.
Native checking of either form requires a descriptor/certificate for the stated
judgement and an exact alpha match to the supplied classifier. Displayed
sequents, private continuations, mismatched fields and bare program terms do
not satisfy that contract. Fresh verification checks required siblings as well.
Reader/resave never converts an expectation into an assurance or vice versa.

R1 field/change map:

| Unit | Change |
| --- | --- |
| `module.h` / `module.c` | Replace the shared check kind with expectation/assurance; tokenize `:::` explicitly, reject malformed colon runs and source assurances; retain each statement's source/artifact stage in the temporary dependency view |
| `text.c` | Preserve the two statement kinds and their shared term references, including required imported statements; perform no admission |
| `compile.c` | Independently synthesize/check source expectations; retain lowered `::` and emit checked `:::`; verify native obligations directly, preserve shared evidence and publish atomically |
| `inferred.c` / `cert_main.c` | Share native statement-to-certificate obligation construction; validate descriptor fields, classifier and required dependencies through the existing DAG |
| Tests | Cover lexing, inert round trips, origin sharing, altered claims, source/native providers, failure/pending behavior and false supplied assurances |

This contract is implemented by the blocking prototype and freshly qualified
at the statement manifest above. Both statement kinds round-trip inertly;
false supplied assurances, forged descriptor fields and unused invalid imported
assurances reject. Native recompilation is byte-identical. Explicitly blocked
checking preserves all prior output bytes, and inert unproved expectations do
not acquire assurances. These checks do not establish resumable publication or
reuse of imported verification progress; R3/E5 still specify those operations.

**Source checks.** `t :: T` checks independently synthesized `t` and `T`; it is
not expected-type elaboration or a command that makes `t` have type `T`.
Contexts and rule premises are explicit inputs to checking computations. A
result is accepted only through the specified local verification rules, not
because a generic callback returned a success integer.

**Certificate verification, agent implementation decision.** Introduce explicit
derivation constructors whose first operands are premise certificates and whose
remaining operands are inert rule parameters. A generic verification owner
advances `check certificate` by exposing its shared certificate DAG as an IR
work list and result memo, then invokes each constructor's registered local
formation/use rule after its premises. Each shared certificate is checked once
per fresh computation; repeated context premises do not unfold exponentially. Pi,
universes and CBPV rule checks stay in their respective verification modules.
There is no recursive private evaluator or separate proof graph: work lists,
premise results, sequents and contexts are shared Core terms. Structural DAG
preparation is one public primitive transition, each local rule check another,
and final result selection another; this is not a wall-clock bound. Result memo
indices are derived temporary views, not an independently trusted proof store.

The initial sequents distinguish context formation, value-type formation,
computation-type formation, values and computations. Formation sequents carry a
universe bound; a computation-type bound is not a claim that C inhabits a value
universe. Computational Pi requires a value domain and computation codomain.
RETURN/THUNK/FORCE/EXTRACT have the preceding rules; initial BIND requires TOTAL,
empty effects and a result computation type independent of its bound value.
Source inference/elaboration and general conversion are subsequent clients of
these rules, not shortcuts using the expected right side of ::.

**Source synthesis, agent implementation decision.** Source processing is an
explicit IR request with a context certificate, declaration environment and
source term. Its results pair a certificate with a descriptive sequent. Pi and
CBPV source adapters construct derivations through the same checking requests;
there is no recursive C type evaluator or separate authoritative source AST.
The public descriptor is inert, and native consumers must freshly verify its
certificate and match every sequent field before admitting its program term.

Source lambdas return value bodies, retain computational bodies and quote a
computation-type object when it is used as a value. Source Pi wraps a value-type
codomain with F(TOTAL,{},A), retaining computation codomains. Computation-type
domains are quoted with U. Pure-total returned values may be exposed with
EXTRACT; function values are forced when used as callees. All adaptations follow
the independently synthesized phase/kind, not an expected type supplied by ::.
The initial source milestone reported non-alpha conversion as unsupported;
the fixed beta/Pi/CBPV conversion implementation above supersedes that restriction.
Partial/effectful argument sequencing, general source/family correspondence and
conversion for future owner extensions remain E4/E6 work, not waivers.

Both sides of :: are synthesized independently. Its checking boundary then
quotes a computation-type annotation for a value, or embeds a value-type
annotation with total/empty F for a computation. Type formation of the right
side remains a required certificate guard. Typed source declarations are
explicit environment entries, and reuse/import validates their descriptors
before weakening into the requested context. Source binders are freshened using
Core substitution; free and nominal declarations are not renamed or merged.

Syntax synthesis dispatches by semantic-reference owner, while application
dispatches by the synthesized classifier's owner. The latter can differ from
the syntax owner's identity; the common source driver does not decide that
every callable is a computational Pi. A local extension supplies its use rule
and certificate constructor, with explicit premises. Adding a callback cannot
waive fresh certificate admission of the resulting descriptor.

The native descriptor is `#inferred_v1 certificate sequent`. Source compilation
emits this inert pair for each definition/required root and compiled check. A
native consumer verifies the certificate, matches the stored judgement kind,
context, subject and classifier, and checks every required sibling and compiled
annotation. These obligations use one guarded certificate DAG. Loading or
resaving the descriptor performs none of these computations. Source requests,
their environments and source-adapter registrations are unnecessary for native
admission of completed descriptors. This is source-free revalidation, not
trusted resumption of an imported private checking memo.

A displayed/saved sequent is descriptive data. Admission is available only
through an opaque fresh verification computation started from its certificate;
it rejects a saved sequent or internal continuation offered as a certificate.
Every premise is requested afresh through its certificate, so an imported
completion flag or fabricated intermediate result cannot discharge it. Rule
registration declares a local module part of the checking base and is frozen
while verification handles are active. Raw beta/owner/action callbacks are not
automatically checking rules. Loaded residual verification continuations remain
untrusted until a revalidation protocol is specified; this initial API admits
fresh certificate verification, not arbitrary restored private progress.

The certificate command guards the selected derivation with every certificate
root and required dependency using the same proof_require constructor/DAG.
A guard retains the second derivation's sequent; the first derivation's
assumptions never discharge a premise of the second. Compiled-descriptor `::`
expectations and `:::` assurances are checked through their derivations and
stored native classifier;
raw source/program checks require source compilation first and are not skipped.
Context-bearing conclusions remain conditional sequents, not closed theorems.

Its acceptance invariant is induction over the prepared certificate DAG:
initial memo is empty; every added conclusion comes from its registered local
rule with previously verified premise certificates, or the checking computation
freshly constructed by that rule. Pending computations are not committed early;
their fixed registry and fresh inputs are part of the local rule's checking base.
Final selection returns
the original root's derived sequent. A displayed sequent or private progress
operation is not a registered derivation constructor, so supplying it as a
certificate fails preparation. The public raw computation driver can still
manipulate such descriptive data; it is not the admission accessor. Local rule
soundness/regularity and the typed substitution lemma are separate premises of
this invariant, with the initial Pi/CBPV rule correspondence tested below.

General HOTT checking still requires a graded identity/formation contract. In particular,
the totality of an equality witness must not be inferred from the totality (or
partiality) of its observed computation by merely commuting constructor names.
This is an unresolved preservation obligation, not an established bug in the
old implementation. Initial typed chosen-family/reflexivity/field rules are
now implemented under the restricted contract in section 3. General raw Act
probes are not admitted merely by their callback; scoped and graded preservation
still needs its own premises. This deferral does not waive E4/E6 or narrow the
replacement scope.

**CBPV rule integration under construction.** The initial lower-level calculus
must retain value-type/value and computation-type/computation judgements above
the shared Core. Its owner-local formation/elimination basis includes:

```text
A vtype                         C ctype
--------- F formation           -------- U formation
F(q,E,A) ctype                   U(C) vtype

Gamma,x:A |- C ctype             Gamma,x:A |- m :c C
--------------------            ----------------------
Gamma |- Pi(x:A,C) ctype         Gamma |- lambda(x,m) :c Pi(x:A,C)

Gamma |- v :v A                 Gamma |- m :c C
--------------------            ----------------
Gamma |- RETURN(v) :c F(total,{},A)  Gamma |- THUNK(m) :v U(C)

Gamma |- u :v U(C)              Gamma |- f :c Pi(x:A,C)   Gamma |- a :v A
------------------             ----------------------------------------
Gamma |- FORCE(u) :c C          Gamma |- app(f,a) :c C[a/x]
```

Universe formation remains stratified: U_i : U_(i+1), never U_i : U_i.
Both empty effects and TOTAL are needed for a value extraction rule from
F(total,{},A); emptiness alone does not establish termination. For an admitted
pure-total computation, extraction has type A and computes on RETURN(v) to v.
An open extraction may stay neutral while still having its checked type.

This suggests a common way to handle type-valued computations and functions:
source checking may compute/extract a universe-valued result, and source value
boundaries may use explicit THUNK/FORCE under the documented convention. Do not
build a second evaluator or infer a family merely from APP arity or spelling.
Whether that common rule can replace all old logical-family special handling
requires the dependent-source and higher-action tests; it is an agent candidate,
not an established equivalence or permission to erase a needed kind distinction.

Additional pinned baseline observation: `synthesis_function.c:98`'s
source_pi_step embeds every value-type codomain as F(TOTAL,{},A), retaining an
already computational codomain unchanged. Its logical-family predicate at
line 8 instead recognizes raw Pi spines ending in Universe, and application
selection at line 1299 distinguishes those from F(Universe). Thus a uniform
pure-total extraction proposal must account for both source arrows and that
separate family judgement. It must not assume ordinary source arrows default
to UNSPECIFIED, nor infer logical families from application arity. The proposed
replacement remains unqualified until the open-family/dependent tests and
HOTT/CBPV rules establish its correspondence.

The parsed #pi/#lambda annotation forms remain descriptive inputs. Checking
must classify and resolve their value/computation boundaries before executing
their code. It must not normalize away an annotation before checking it, use
the right side of :: as synthesis guidance, or present a raw syntax constructor
as a checked primitive rule. These obligations guide the next implementation.

**Initial CBPV owner, agent implementation decision.** Its explicit IR vocabulary
is `#F q E A`, `#U C`, `#RETURN v`, `#THUNK m`, `#FORCE u`, `#EXTRACT m` and
`#BIND m k`. `#TOTAL`, `#UNSPECIFIED` and `#empty_effects` are inert owner constants;
UNSPECIFIED does not assert divergence or termination. These are explicit IR
forms, not a replacement for the existing source quotation/boundary conventions.
All operands, including effect and quality descriptions, are ordinary term
edges. Constructors and views inspect descriptions only; they do not check them.

The initial computation equations are:

```text
FORCE (THUNK m)       --> m
EXTRACT (RETURN v)    --> v
BIND (RETURN v) k     --> app(k,v)
app(lambda_owner A b, v) --> app(b,v)     // b is a raw Core lambda
```

The last rule exposes the same Core beta computation; it does not implement a
second substitution algorithm. FORCE/EXTRACT/BIND demand their first operand
only, leaving a neutral demand blocked. THUNK and RETURN are weak-head values
of the computation description; they do not execute their operands merely by
being inspected. Strong pure normalization may traverse their operands. No
rule in this unit realizes a host effect. Each arrow counts one contraction,
with any subsequent Core beta contraction counted separately.

The local preservation obligations follow the corresponding introduction/use
premises: FORCE/THUNK share C; EXTRACT/RETURN share A under TOTAL and empty
effects; BIND/RETURN uses capture-free substitution into the continuation's
computation type. Initially, typed BIND is restricted to an independent result
computation type (or an explicitly specified dependent sequencing rule). Do not
infer a general dependent sequencing rule from the untyped equation alone.
Likewise EXTRACT's equation is not permission to extract an arbitrary neutral,
effectful or merely empty-effect computation. These premises belong to the
forthcoming local checker; raw reduction is never evidence that they held.

Fresh local evidence at the pinned baseline plus prototype manifest: six O2 and
ASan/UBSan/leak groups pass, including the combined CBPV/Pi contractions and
capture test, residual reconstruction in a new graph/language, and inert CLI
round trips in fresh processes. A missing CBPV decoder is rejected. Dimension
tests cover 224 maps and 21,544 composable pairs in dimensions 0-3, with sampled
associativity checks. [Exact inputs/results](evidence/2026-10-17-restart-foundation/verification.json).
These are operational/transport checks; typing, HOTT and complete Solve remain
unfinished.

**Module boundary.** .p parses into shared term/module data. Source name lookup
does not run Solve. `#import name;` requests an explicit supplied module binding;
`import` is an ordinary available identifier. Filesystem/module resolution is
an explicit driver operation, not a beta equation or hidden action of artifact
loading. Artifact roots retain the dependencies they actually need.

### Plan

Completion criterion: E3-E7 must demonstrate one transition engine across pure,
checking and runtime demands, independent inert artifact I/O, explicit import
resolution and documented fuel behavior. The driver must not erase a needed
source check merely because its subject has been simplified.

## 3. Higher Observational Equality and Confirmations

### Subjective (User)

- 2026-10-24, reiterated 2026-10-25, current conversation, English paraphrase:
  compilation in the current IR version advances, in a sense, by accumulating
  established Equality facts. This reaffirms the first-order Act prerequisite
  below.
- 2026-10-22, English paraphrase of two current user clarifications:
  first-order Act-derived Equality is required even before the full higher
  structure works, because compilation in the IR architecture advances by
  accumulating established Equality facts. Reiterated in the user's
  2026-10-23 message (English paraphrase).
- 2026-10-17, English paraphrase: start with the existing Narya-derived Act
  foundation; use HOTT-derived == and type-level :: confirmations for reductions.
- 2026-10-17, English paraphrase: develop the theoretical integration for
  A Program. No external paper is assumed directly applicable as a whole.
- Hash-based validation reuse is the user's tentative proposal, not an adopted
  axiom or substitute for the correctness of local verification rules.
- 2026-10-18, current review follow-up, English paraphrase: record the review's
  required corrections in the implementation Plan. The forward-rewrite and
  formation choices below are agent decisions, not newly user-approved axioms.

### Objective (Code)

- Existing `src/action.h`, `identity.h`, `prelude.h` and their tests are pinned
  reference material. The old implementation distinguishes chosen universe
  identities from homogeneous Id and derives symmetry/composition by transport.
- Core establishes none of those type-theoretic rules. The initial new HOTT
  verifier owns the checked chosen-family and homogeneous rules described below.
  Narya's
  observational/HOTT documentation supplies comparison material, not a proof
  that A Program's universes, indexed types, CBPV or effects satisfy its laws.
- At Plan creation the new Pi/lambda owner constructed descriptive annotations
  without a Pi checker. Initial computational Pi checking is now implemented;
  it must not silently
  replace A Program's computation Pi and logical type-family conventions with
  ordinary MLTT value functions merely because both use arrows. Reference
  evidence.c:3986 requires a computation-type codomain for raw Pi; source_pi_step
  embeds a value-type codomain using total empty-row F. Logical family contracts
  have separate formation/use rules. Their unified rewrite specification remains
  an E1/E4 obligation before accepting source code.

- R2/R3 specification checkpoint now records witness phase/quality, CF's
  instance-only boundary, the prescribed computational Pi bridge, the complete
  current pure-equation ledger, and governed verification-prefix admission.
  At the [77-input manifest](evidence/2026-10-17-restart-contracts/verification.json),
  nineteen O2/SAN groups pass; quotation promotion/phase/transport counterexamples
  and chosen Pi pointwise application have fresh native checks. The C code,
  headers and independent binaries are unchanged from R1. New scoped Pi/U
  admission and prefix resumption remain specified work, not implementation.
- Subsequent prescribed Pi implementation now passes twenty O2/SAN groups at
  [78 inputs](evidence/2026-10-17-restart-pi-action/verification.json): exact
  extended-boundary/selected-family checks, lambda body action and shared HOTT
  witness admission. Valid alternate centers and prefixes are distinguished,
  nontrivial substitution/capture and bounded pure reconstruction pass. The
  earlier R2/R3 manifest remains historical specification evidence; general
  source/neutral/U/graded/higher action and prefix resumption are unfinished.
- Source action planning subsequently passes twenty-one O2/SAN groups at
  [81 inputs](evidence/2026-10-17-restart-source-action/verification.json).
  Pi/CBPV/HOTT owner requests construct checked frames/diagonal boundaries and
  native proofs; body/classifier synthesis shares the existing driver. Context
  projections preserve checked context regularity. New dependent/ambient/body-
  application and rejection cases pass without source adapters in native
  consumers. U/neutral/graded/higher action and prefix resumption remain open.
- V6 forward-rewrite qualification: at `35638830` plus
  [103 pinned prototype inputs](evidence/2026-10-18-restart-rewrite/verification.json),
  all 29 O2 and ASan/UBSan/leak groups pass. Checked subjects normalize through
  the existing driver; supported HOTT confirmations and local publication
  records use the shared proof DAG. Original statement provenance, selector
  binding, capture-sensitive native replay, finite-universe formation limits
  and 26,248 transient CLI allocation failures per configuration are covered.
  This is evidence for the stated fragment, not a general preservation theorem
  or completion of the higher/graded/effectful contracts.
- Subsequent explicit-evidence qualification: at the
  [105-input pin](evidence/2026-10-18-restart-confirmation/verification.json),
  all 30 O2 and ASan/UBSan/leak groups pass, including 26,912 transient allocation
  failures per configuration across fourteen CLI profiles. Existing
  formation/instance/conversion proofs supply computation-Pi confirmation from
  an explicitly checked witness. Shared equality-frame/endpoint validation
  accepts derivations by their judgements rather than constructor spelling.
  All sixteen Core/common/pure-registry source/header files match the 103-input
  pin; no new pure equation or proof operation is registered. Dependent/ambient
  paths, direct variable proofs, foreign-family/phase/endpoints, source/provider
  deletion, fixed saved choices and maximal-bound formation are covered. This
  qualifies evidence consumption, not automatic general witnesses or coherence.

### Assessment

**Separate judgements.** Keep structural alpha equivalence, definitional
conversion by fixed computation, and inhabited internal identity separate.
`p : Id A t u` does not globally identify t/u or extend conversion. The spelling
`==` denotes a typed internal equality expression; its precise grammar/universe
arguments must be fixed with its formation rule. Confirmation has a witness
term, type/context and endpoints, not only a pair of endpoint hashes.

**Accumulating established equality (user clarification, 2026-10-22; agent
operational interpretation).** A compiled fact carries its checked context,
type, endpoints and witness. Later checking and semantic rewrites depend on
these certificate DAG nodes. The `:::` rendering identifies an assurance but
does not authorize it; reload freshly checks its evidence. A rewrite of checked
code must retain the corresponding typed equality and old obligations. Adding
unrelated equality assumptions must not require action on those proofs just
to act on an earlier, independent term. Full integration of this progress
account into the compiler remains a required E4 task; selected native Solve
rewrites and ordinary type-assurance accumulation alone do not establish it.
For example, a checked `p : x == y` can feed checked `Act f p` and discharge a
later obligation at `f x == f y`; absence of that selected dependency must not
silently discharge the obligation. Evidence growth can advance compilation
without reducing every retained term or completing all residual runtime work.

**Returning Equality witnesses (agent corrective decision, 2026-10-23;
supported fragment qualified).** If a checked computation e has
`F TOTAL empty_effects (Act U_i A B)`, the existing native EXTRACT rule gives
its value at that exact chosen identification type. Native value-family
reconstruction then supplies the local VF judgement used by trr/trl/liftr/
liftl. Apply the existing source `as_value` operation before reconstructing a
family from a non-VALUE operand; an already checked VF remains directly usable.
No new identity, conversion, field or extraction axiom is added. Partial or
effectful extraction must still be authorized by the CBPV owner and otherwise
reject. An arbitrary binary relation is not thereby a chosen VF.

For neutral e, this constructs the residual `EXTRACT e`; type checking does not
evaluate the witness or identify A and B by conversion. The selected expression
is retained as the family used in every field and its classifier. Hence a
function returning Act-derived evidence can feed a later transport inside the
same module computation, including under unrelated equality assumptions. The
compiler's existing native admission, proof dependencies and saved prefix own
the progress; a second Equality database or evaluator is unnecessary. Native
v25/source v27 retire the preceding generation schedules, with the same native
proof catalog and pure equations. At the
[174-input pin](evidence/2026-10-23-equality-compilation/verification.json), all
fourteen focused O2/exit-isolated sanitizer groups pass. The tests admit ap/ap2
before the consumer, replay a prefix certificate independently while retaining
the unfinished workspace, reject forged progress, and continue exactly after
source/provider deletion. Native normal forms retain selected p rather than
same-typed q; reflection and partial extraction reject. All 94 adapter faults
remain operational. The old consumer rejection, explicit fresh recovery from
old failed/pending work and prior native-v24 checking of new completed evidence
are verified. Higher/indexed action and the remaining full compiler/runtime
integration obligations remain required.

**Scope-localized source action (agent implementation decision, 2026-10-22).**
For explicit `#Act t`, inspect free keys in t and drop only an unused suffix
of the ambient context from the planning request. Re-infer t in that prefix,
construct its checked action there, and use existing native weakening to
return to the original context. Keep the ordinary request as an alternative
if explicit/environment dependencies reject the local candidate. This is
re-inference followed by weakening, not a strengthening axiom; logical failure
can choose the alternative, but allocation faults and blocked work cannot.
Neither endpoint identity nor an equality proof is inferred from this scope
choice. The source-free generator's general ambient locality and datatype/
Match action remain required owner work.

**Source HOTT integration, agent decision (2026-10-17).** Preserve intrinsic
`#Act` and field forms and route their synthesis, classifier-directed use and
phase adaptation through one semantic-owner registry. CBPV can delegate an
unhandled local judgement to that owner without inspecting HOTT descriptors.
A chosen value family can become its checked universe-identification value;
a computation family cannot. Native chosen-family application is curried by
an explicit checked local partial judgement retaining the family descriptor,
selected family and first endpoint, followed by checked second-endpoint use.
Full native instantiation and curried use share the same endpoint rules.

Inspected accepted reader.c at `35638830` (with the preserved baseline edits)
has no == token; syntax.c resolves intrinsic names through ordinary qualified
forms. Thus == is the user's proposed extension, not an already supported
spelling. The selected initial grammar is non-associative equality between
applications, tighter than ->; parentheses admit compound endpoints. It lowers
to the inert HOTT source marker `#equal_v1 left right` in the same Core graph.
Both operands use the established source term boundary independently; the
left classifier is then formed and checked against the right by the HOTT
instance rule. Its curried application uses the same phase boundary as explicit
family application: a value-classified left endpoint permits pure-total
extraction of a computed right endpoint, while a computation-classified left
endpoint embeds a value on the right with RETURN. This follows the left
endpoint's independently synthesized classifier, not the expected type of ::.
Equality formation supplies no inhabitant or correspondence.
The first native-provider partial-family application probe exposed an overly
restrictive source-head check. Resolve this by decomposing any otherwise
unrecognized Core Application through the common source driver, then validating
use through the synthesized classifier owner. Remove owner-specific prefix/
arity scans that merely grant application permission; unknown/invalid function
heads still fail independent synthesis. This is a generic application rule,
not a special case for imported HOTT descriptors.
Source computation-type objects follow the existing U quotation boundary;
running computations retain their computation phase. `::` remains post-synthesis.
Typed scoped Act, general graded action and full logical-family correspondence
remain separate required work.

**Initial typed HOTT contract, agent decision (2026-10-17).** Introduce one
generic local judgement above Core. Its classifier is an owner reference with
explicit operands; the shared verifier does not interpret its theory. Local
owners must justify context weakening. Generic normalization retains such a
judgement unchanged until its owner supplies a rule.

HOTT uses it for chosen value families `R : family_v(A,B,U_i)` and computation
families `R : family_c(C,D,U_i)`. A checked A value type gives the diagonal
family Act(A); a checked C computation type gives Act(C). Family instantiation
requires independently checked endpoints of the indicated phase/types and
produces a value/computation formation judgement at U_i. A computation family's
bound is not value-universe inhabitance or a witness termination guarantee.

A chosen value `R : Id(U_i,A,B)` yields the value-family judgement for R.
Conversely a chosen value family is a universe identification with those
endpoints. Its transport/lift rules are part of that checked family contract;
an arbitrary binary relation cannot obtain it. Diagonal families, checked
universe identifications and their contextual variables are the initial sources
of this judgement. Keep endpoints and universe levels explicit and nominal.

Reflexivity produces Act(t) at Id(A,t,t) from checked type/term premises.
An explicit confirmation at t,u additionally checks their fixed conversion
and classifiers, retaining u as the chosen endpoint. Initially computation
reflexivity/confirmation requires TOTAL and empty effects and remains a
computation judgement at the computation identity type. It does not assert that
this identity type is F(TOTAL,{},...) by commuting constructor names. Partial
or effectful computation reflexivity and its action preservation remain E4/E6
obligations; computation-family formation alone never supplies that witness.

The first qualified HOTT conversion equations are only canonical diagonal
transport/lift, delegated to the existing action implementation. The qualified Pi/CBPV equations are listed in the ledger below. Other raw
Act equations remain outside fixed conversion pending their typed preservation
arguments. Chosen non-diagonal identifications, even those
with matching endpoints, retain their transport/lift terms.

At the initial 2026-10-17 checkpoint, the raw U-instance equation was not
qualified for typed conversion. The total-returning derivations below now
discharge that restriction for their stated canonical/chosen fragment.
A derivation of Id(U(C),u,v) as U(Id(C,FORCE(u),FORCE(v))) must account
for the admissibility and quality of a quoted identity computation: quoting
can retain diverging/effectful code without executing it. Merely forcing a
quoted reflexivity term does not prove a pure-total logical witness. This is
an outstanding integration obligation, not a demonstrated inconsistency of the
old implementation. The initial value identity at U(C) stays abstract; its
formation does not authorize that raw computation equation.

The implemented rule correspondence is:

```text
A vtype [U_i]                  C ctype [U_i]
---------------------------    ----------------------------
Act(A) family_v(A,A,U_i)        Act(C) family_c(C,C,U_i)

R :v Id(U_i,A,B)                R family_v(A,B,U_i)
---------------------------    ------------------------------
R family_v(A,B,U_i)             R :v Id(U_i,A,B)

R family_v(A,B,U_i)   a:v A   b:v B
-----------------------------------
R a b vtype [U_i]

R family_c(C,D,U_i)   m:c C   n:c D
-----------------------------------
R m n ctype [U_i]
```

Every rule uses one checked context and fixed conversion of the independently
derived endpoint classifiers. Universe formation of U_i itself is at U_(i+1),
so a value identification between types has the appropriately higher bound;
turning that identification into a family retains the endpoint level U_i.
Its substitution/weakening argument substitutes the same explicit operands
and context on both sides. Initial reflexivity is diagonal action in the
ambient context; it does not construct a general selected boundary telescope.
For qualified diagonal transport the result retains A; diagonal lifting's
classifier reduces to Id(A,a,a), exactly the checked reflexivity classifier.
These are the initial local preservation arguments, not a higher coherence
theorem or a qualification of arbitrary type-former actions.

**R2 owner and witness contract, agent decision (2026-10-17).** The
following requirements govern qualification of additional equations. They do
not enable those equations merely by documenting their intended shape.

There are two independent questions: which judgement phase a term inhabits,
and which observations its evidence justifies. `VF(A,B,i)` includes checked
value transport/lifting operations. `CF(C,D,i)` currently licenses computation
instance formation only; it includes no computation transport/lifting or
termination certificate. Its bound i controls formation, not runtime quality.
A value containing quoted computation is well formed without running it.
Neither its value phase nor a successful typing assurance establishes that the
quoted computation terminates or is pure. `:::` assures its precise judgement;
it does not add a hidden stronger logical interpretation.

| Operation | Required checked premises | Result and quality limit |
| --- | --- | --- |
| Diagonal family | Same-context value/computation formation at i | VF/CF at the same bound; no witness is supplied |
| Universe identification / VF | Chosen value identification between checked value types, or a checked VF at a canonical finite universe index; v10 supplies an unbounded natural successor | Retains the chosen family and endpoints; VF carries the four value field contracts below; CF cannot use this bridge |
| Family instance / curried use | Checked family and independently derived endpoints of its phase, same context, classifiers convertible to the prescribed endpoints | Value/computation type at i; partial application retains the original family and first endpoint |
| Reflexivity / fixed confirmation | Checked type and endpoints; confirmation additionally checks fixed conversion | Value witness for a value type; current computation witness requires F TOTAL empty and remains a computation |
| Selected context extension | Checked endpoint maps, exact prefix agreement, prescribed acted value family and a checked value center at its actual endpoints | A boundary; a computation witness cannot fill a value context entry |
| Scoped value variable / constant | Checked source derivation, matching boundary; a constant's classifier is also independent of the source context | Value witness or local formation family; a selected variable returns its exact center |
| Scoped F / RETURN | TOTAL/empty F, prescribed value family, actual endpoint maps; RETURN additionally requires the selected acted value witness | CF for F; computation witness for RETURN. EXTRACT is a separate typed operation |
| Chosen computation Pi family | VF domain and CF codomain in the exact three-entry frame, endpoint independence and bounds | CF and a computational triple-Pi instance; neither value Pi nor CF transport is implied |
| THUNK / FORCE | Checked computation / checked value at U(C) | Changes phase as prescribed by CBPV; does not improve the computation's grade or provide identity evidence |

The four VF contracts are `trr R a :v B`, `trl R b :v A`,
`liftr R a :v R a (trr R a)` and `liftl R b :v R (trl R b) b`.
Here the displayed arrows in informal function notation are not computation
Pi inhabitants or a source inference rule. The dedicated HOTT field rules
check their operands directly. All operations commute with checked context
substitution and preserve free nominal references. A chosen R with equal
endpoints is still that R, not the canonical diagonal.

**U/THUNK qualification conditions.** For a checked CF S between C0 and C1,
the raw candidate is `Q u0 u1 = U(S (FORCE u0) (FORCE u1))`. Formation of this
value type follows from CF instantiation and U formation. This proves only a
binary type family, and does not prove `Q : VF(U(C0),U(C1),i)`. Such a promotion
must supply all of the following, as checked IR derivations or an explicitly
specified owner rule with its preservation argument:

1. Computation transport in both directions, with result types C1/C0 at the
   actual source observations. These operations cannot be obtained from CF
   instance formation. A callback returning a term is not this derivation.
2. Computation lifting at S's exact chosen endpoints. Quoting those lift terms
   must give Q's two value lifts, with the declared witness-quality obligations.
   No relation/path may be replaced by another with matching endpoints.
3. A precise logical interpretation of the quoted witness: either its checked
   computation type guarantees the demanded pure/total observations, or a
   separate owner-local derivation supplies that guarantee. Quotation alone
   supplies neither. Any such derivation is explicit shared IR and is freshly
   checked; it is not a Core tag, payload flag or trusted cached bit.
4. Substitution and reduction preservation, including FORCE/THUNK and the
   claimed interaction with Q. If computation transports are denoted T0/T1,
   the proposed value transports are THUNK(T0(FORCE u0)) and
   THUNK(T1(FORCE u1)). Their lift classifiers must be derived, with each
   endpoint substitution shown, rather than accepted by commuting names.

For a source computation m with selected witness p, a candidate THUNK-action
rule would require p at the prescribed CF instance on m0,m1, an independently
checked promoted Q satisfying the preceding contract, and the required quality
derivation. Its candidate witness is THUNK p. FORCE-action would recover the
specified computation witness at the two FORCE endpoints and retain its quality
requirements. The corresponding EXTRACT-action additionally requires an
identity computation with the exact TOTAL/empty F shape and its selected value
family; TOTAL on the observed program alone is insufficient.

These are general admission conditions; canonical/chosen total-returning
fragments are derived separately below. Unrestricted U promotion and the raw
THUNK commuting equation remain outside conversion. FORCE/EXTRACT observations
are qualified only with the stated typed premises. The
unqualified raw equations remain useful descriptions and cannot discharge an
assurance. In particular, a neutral `u :v U(F UNSPECIFIED empty A)` has a valid
value reflexivity witness at the opaque identity of U, while FORCE u does not
obtain computation reflexivity from that value witness. An arbitrary quoted
inhabitant of U of a computation-family instance likewise cannot be converted
into a value identity at U. This is an explicit boundary to test, not a new
restriction on ordinary CBPV quotation or an exclusion of U from the goal.

**Act.** For a context entry x:A, its acted context has endpoints x0:A0,
x1:A1 and a selected path x01:A01 x0 x1. A checked term t is translated with
its context and classifier; source endpoints are the corresponding substitutions.

**Total-returning observation foundation (agent decision, 2026-10-18).** For
checked `C = F TOTAL empty A` and independently checked `m,n :c C`, existing
EXTRACT yields `obs(m),obs(n) :v A`. Qualify the F instance equation for neutral
as well as returned endpoints, using explicit observations:

```text
Act_B(F TOTAL empty A) m n
  --> F TOTAL empty ((Act_B A) (EXTRACT m) (EXTRACT n))

Act(U(F TOTAL empty A)) u v
  --> U((Act(F TOTAL empty A)) (FORCE u) (FORCE v))
```

The F rule also applies to an already checked selected boundary B, retaining
its exact acted value family. Its right type is formed by EXTRACT at each F
endpoint, the checked VF instance, then F formation. Grade/effect premises are
essential. The U equation initially applies only to canonical action with no
acted source telescope. It is not promotion of a freely supplied CF.

For canonical CF `S = Act(C)`, its two transports are identity on a checked
computation at C. Its lifts are the existing computation reflexivity witnesses
`Act(m) :c S m m`, with classifier now explicitly F TOTAL empty of the value
identity on observations. This supplies R2's computation transport/lift and
quality premises. Quoting a lift gives a value at U of that exact instance.
For `u :v U(C)`, FORCE is at C, so the proposed quoted identity is well formed;
its canonical value transports remain u, and its canonical lifts remain Act(u).
All four field types normalize to the new instance through the same rules.
FORCE followed by EXTRACT observes a checked witness at this identity as a
value proof at `Id(A, obs(FORCE u), obs(FORCE v))`. Quotation of a partial
computation supplies no such derivation. Nested U values keep inner partial
identities opaque.

These equations do not identify u with `THUNK(RETURN(EXTRACT(FORCE u)))` as
terms, equate different chosen families, or reduce arbitrary THUNK/FORCE/EXTRACT
action. The neutral F rule introduces explicit EXTRACT contractions; source
and native trial policy v3 introduced these changed instance boundaries; v4
adds the computational observations below. The two-sided
RETURN overlap joins by EXTRACT/RETURN, and FORCE/THUNK joins by ordinary CBPV
reduction. Substitution applies to the same explicit context/type/endpoint
operands on both sides. Higher coherence and general chosen/scoped U promotion
remain open; this foundation is not their completion.

**Computational observation of canonical quotation (agent decision,
2026-10-18).** Add the following owner equations, without a new proof axiom:

```text
FORCE(Act u) --> Act(FORCE u)
Act_B(EXTRACT m) --> EXTRACT(Act_B m)
```

The first applies to the exact unary Act syntax. In the 2026-10-18 checked
fragment, FORCE of this value is admitted through the preceding canonical
U(F TOTAL empty A) identity equation. With `u :v U(C)`, its left classifier
is `Act(C) (FORCE u) (FORCE u)`. Existing computation reflexivity at
`C = F TOTAL empty A` derives the right subject at that same classifier.
Confirmation also permits definitionally equal endpoints; its fixed conversion
guard preserves this calculation. This is conditional preservation for the
registered profile, not a new U law for arbitrary computation types. Extending
that profile must re-establish the premise, rather than infer it from FORCE's
spelling. At that historical profile, partial U identities stay opaque and
cannot type the left operation. The 2026-10-23 derivation below supersedes this
restriction on diagonal instances, retaining partial computation phase.

For the second equation, independently checked EXTRACT already requires
`m :c F TOTAL empty A`. A checked prescribed computation witness
`p :c Act_B(F TOTAL empty A) m0 m1` has classifier convertible to
`F TOTAL empty ((Act_B A) (EXTRACT m0) (EXTRACT m1))`. Ordinary EXTRACT of p
therefore supplies exactly the prescribed value witness. The native scoped
witness rule checks its subject, selected family, context and endpoints.
Source planning composes these existing certificates; it adds no checking
rule, trusted descriptor or recursive evaluator.

Orient unscoped `Act(FORCE u)` by demanding the source computation's weak
head through the common driver. Do not rewrite it back to FORCE(Act u).
For `u = THUNK m`, both the FORCE/THUNK overlap and the observation equation
then reach Act(m). For nested identities, each FORCE observation moves inward;
source demand never creates an inverse commuting edge. EXTRACT/RETURN and
RETURN action join at the acted returned value. A neutral FORCE source stays
neutral under strong normalization; demanding it does not fabricate a return.
All displayed constructors use the same explicit operands and capture-free
substitution. Tests must check actual closed and iterated witness computation,
not only classifier conversion. Distinct value witnesses still need their own
conversion/proof; this does not add eta or proof irrelevance. General scoped
FORCE, selected U promotion, THUNK action and higher coherence remain open.

**General diagonal quotation and CF reflexivity (agent decision, 2026-10-23;
native v26/source v28, focused qualification 2026-10-24).** The
[176-input evidence](evidence/2026-10-23-indexed-action/verification.json)
combines 25 unchanged-input groups with three freshly revised groups in each
O2/SAN configuration; it is not whole replacement qualification. This supersedes the
preceding TOTAL-only restriction on an *instantiated diagonal* of U(C).
For independently checked `C ctype i`, `u,v :v U(C)`, form both the diagonal
VF instance and `E = Act C (FORCE u) (FORCE v)` as CF at i. Existing U formation
then forms U(E) as VT at i. Qualify the existing raw instance equation:

```text
Act (U C) u v  -->  U(Act C (FORCE u) (FORCE v))
```

This includes Pi and partial F. It does not form a value of C's bound, grant
total/empty F quality to E, or admit a chosen cross-CF quotation family. The
four-field chosen-family quality guards remain separate. FORCE observes a
VALUE witness at U(E) as a COMPUTATION witness at E; partial EXTRACT rejects.
No THUNK eta, proof irrelevance or equality reflection is added.

Expose `proof_step_v1(pc)` only for an independently checked VALUE/COMPUTATION
premise. One weak-head contraction in the fixed pure registry supplies its
new subject; the context, phase and classifier remain exact. A normal input
rejects, a blocked contraction retains blocking, faults propagate, and no
caller-supplied replacement is accepted. General CF reflexivity is admissible:
THUNK c:C; use VALUE reflexivity at U(C); convert its classifier to U(E);
FORCE the witness; apply one typed step to `FORCE (Act (THUNK c))`, obtaining
Act c at E. Fixed endpoint conversion is additionally required for canonical
confirmation. A general supplied equality still cannot certify a replacement
without the forward-reduction and endpoint checks.

Fixed conversion compares alpha-identical pairs before evaluation, alternates
single common-driver head steps, then tries application and Lambda congruence.
Logical failure retains full normalization as fallback; blocking and resource
faults do not select that fallback. These controls are ordinary conversion IR.
The derived proof compares `U(Act C (FORCE(THUNK c)) (FORCE(THUNK c)))` with
`U(Act C c c)` without evaluating the shared residual c, including a partial
or divergent c. This is fixed conversion, not consumption of a user equality
as a judgemental rewrite rule.

Declared constructor action now derives that same CF-reflexivity proof after
checking the exact constructor, its CF type and context. Fixed indexed families
expand through the existing Pi/CBPV action telescope, preserving each selected
index/field triple and the actual result indices. Scoped action removes only
unused *trailing* source binders with their matching boundary entries; this is
weakening naturality. Unscoped indexed VALUE action remains opaque pending a
fiber-diagonal coherence derivation. Unary canonical action first exposes an
ordinary application's head; general application congruence uses an explicit
boundary. These cases do not silently equate a chosen fiber relation with
homogeneous identity. Varying captures, fiber transport computation, induction
action and higher coherence remain required work.

Prefix recovery now reuses an independently checked callee after argument
failure. Other spine heads use the same binding/owner synthesis dispatch with
generic application recursion disabled, avoiding repeated reopening of failed
partial applications. Native Pi/F/U still check every proposed application;
later missing prefixes of returned functions remain supported. The source
profile retires the prior schedule and adds two inert controls (123 total).

**Canonical boundary units (agent decision, 2026-10-24; native v27/source
v29, focused qualification).** All 31 O2/SAN groups pass at the
[178-input pin](evidence/2026-10-24-canonical-unit/verification.json), including
first/interior capture, all seven source positions, chosen-prefix preservation,
partial phases and exact replay. General higher coherence remains open.
Supersede eager unscoped datatype-value action and the
unscoped `Act(EXTRACT c)` commuting orientation. Retain VALUE reflexivity at
`Act a` until observation; scoped congruence still retains chosen witnesses.
Use these orientations through the same pure driver:

```text
Act f a a (Act a)                         --> Act(f a)
Act_scope [B; a,a,Act a; rest] (lambda B. lambda x. lambda rest. t)
    --> Act_scope [B; rest] (capture-free x:=a in the remaining abstraction)
EXTRACT(Act c)                           --> Act(EXTRACT c)
constructor_path(F,k,[a,a,Act a; ...])    --> Act(constructor_value(F,k,[a; ...]))
```

The scoped rule removes any canonical source binder, reconstructing all other
boundary entries in order and preserving explicit instance endpoints. Permute
only the administrative Core abstraction to expose that binder to existing
beta; typed Pi domains are not permuted. Beta freshens remaining binders if a
destination endpoint mentions their source keys;
the source telescope and destination context must not be conflated. Both
endpoint comparisons and the `Act a` payload comparison use structural alpha
equality only. A same-endpoint variable p or different chosen correspondence
does not qualify. Canonical path collapse requires *every* triple canonical;
partial canonical prefixes leave other stored field witnesses intact.

For preservation, a checked canonical triple is at the source domain's
diagonal family; substituting a removes that context-map entry. The acted
classifier contracts by the same substitution, retaining phase and bound.
For application, the residual common first-order unit is oriented from
applied function reflexivity to reflexivity of its application. Lambda/Pi
expansion joins by beta and the same prefix contraction. RETURN/EXTRACT joins
at `Act a`; neither orientation runs backward. Scoped EXTRACT congruence can
contract its canonical prefix before commuting, while the alternative commutes
then contracts the canonical entry under EXTRACT. For ordinary application,
substitution distributes over its source function/argument; with remaining
selected entries, existing congruence re-expands a destination constant's action
to `Act a`. The unscoped application-unit rule joins the empty-boundary case.
Canonical stored paths contract toward
retained reflexivity, eliminating the previous competing normal form. These
claims have the focused typed and raw critical-pair tests, including
capture/permutation, neutral functions and partial computations; they are not
a completed higher coherence proof. No equality reflection, origin metadata, extra Core kind,
native proof axiom or separate conversion evaluator is introduced.

**Canonical source admission (agent implementation decision, 2026-10-24;
native v28/source v30, focused qualification complete).** With the default HOTT
adapter installed, unscoped source Act delegates directly to native diagonal
formation or native VALUE/CF reflexivity. Its subject remains exactly
`Act operand`. Source-specific pointwise construction and the ambient diagonal
builder are unnecessary; unrelated hypotheses need no Act of their own.
Selected-boundary planners remain explicit, and minimal clients without the
default adapter retain their semantic-owner dispatch/fault contract. Retired
diagonal stage names stay inert for old artifact reading. Native v28 retires
the generator schedule using this same planner; the native logical rules and
pure equations are unchanged from v27.

This admits a checked `f(u) = THUNK(FORCE u)` at a partial quoted domain through
the existing derived CF rule. Observing its action along a chosen u/v/p returns
FORCE p in computation phase, without VALUE extraction or a returning-quality
assertion. The identity type can observationally identify such quotations:
their FORCE observations agree. That propositional Equality does not add
judgemental THUNK eta. A dependent index conversion and canonical confirmation
of different endpoint terms still require fixed conversion; they reject even
when a separately checked observational Equality inhabitant exists. Canonical
reflexivity of an induction function may remain opaque; admitting it does not
implement that function's induction/path-action computation rules.

The [179-input qualification](evidence/2026-10-24-canonical-source/verification.json)
passes all seventeen focused O2/SAN groups, actual prior-policy source and
native checking/generation recovery, and source/provider-free exact replay.
The completed new certificate checks with the prior v27 verifier. This
qualifies the source consolidation above; general path elimination, induction
action and the full replacement remain unfinished.

**Native premise discovery (agent implementation decision, 2026-10-24;
native v29/source v31, focused qualification complete).** A source binding may
propose a schema premise from its native producer DAG. The structural query
follows registered logical premise edges only, visits each shared node once,
and excludes programs and raw rule parameters. Discovery establishes no
judgement. The resulting certificate independently checks the original producer,
weakens the selected premise by a native context proof, and claims the exact
requested context, schemas, bound and signature. It grants no general inversion
axiom. If substitution rather than weakening would be needed, that proposal
fails and the common logical alternative reconstructs the schemas; blocked work
and resource faults retain their outcomes. The checking rules, conversion
equations and three Core constructors are unchanged. The schedule versions
change because compilation and native evidence generation share this planner.

The native-v52/source-v54 trial (agent, 2026-10-27) extends this same discovery
to the context certificate when no source code binding supplies schemas. A
constructor field's checked domain can already contain the exact family
formation. Keep the original context claim as a required dependency and use
the existing weakening/exact-claim/reconstruction alternative. Matching a seal
only selects a proposal; different captures, schemas or unrelated contexts do
not become interchangeable. A forged displayed context may produce candidate
data, but fresh native admission must reject it. Blocked premises and allocator
faults cannot select a success fallback. The checking rules are unchanged;
qualification and workload measurements belong to the active restoration plan.

The [final 182-input qualification](evidence/2026-10-24-proof-dependency/verification.json)
contains 32 groups per O2/SAN configuration: 31 successful groups with unchanged
inputs plus one corrected CLI test freshly executed. The original failed run
remains explicit. Discovery/reuse/blocked/fallback allocation sweeps,
source/provider-free replay and actual prior-policy reconstruction pass. No
whole-system or general path-elimination completion follows from these checks.

Ordinary recursive indexed relations are useful inputs to derive and test
the eventual datatype Equality representation, but their formation alone
does not identify a nominal relation with HOTT Equality. The declaration,
selected correspondences, recursive IH quality and full index telescope must
be retained by a separately justified path-family construction.

**Chosen returning and quoted families (agent decision, 2026-10-18).** For
`R : VF(A0,A1,i)`, form `FR(R) : CF(F TOTAL empty A0,F TOTAL empty A1,i)`.
Its instance is `F TOTAL empty (R (EXTRACT m0) (EXTRACT m1))`. A quoted family
`Q(S)` is admitted as VF(U(C0),U(C1),i) only from checked S and checked R with
the explicit guard `S == FR(R)` in fixed conversion. Its instance is
`U(S (FORCE u0) (FORCE u1))`. Matching endpoint computation types alone is
insufficient. All arguments, bounds and contexts are checked independently.

FR has four computation operations, denoted fr/trr, fr/trl, fr/liftr and
fr/liftl. Transports return C1/C0; lifts have S instances at the actual
transported endpoints. They compute on RETURN a by RETURN of the corresponding
R field. EXTRACT of each operation computes to that R field at EXTRACT m.
For canonical `S = Act(F TOTAL empty A)`, transports preserve m and lifts are
Act(m). Their extraction overlap joins by the qualified EXTRACT action law.
FR(Act A) reduces to this canonical S; no independently chosen R is discarded.

Q's value fields remain the existing HOTT field syntax. FORCE of a field at
Q(S) computes to the corresponding FR operation at FORCE u. Canonical
Q(Act C) reduces to Act(U C) only for C = F TOTAL empty A. Diagonal transport
then remains the original u; lifting remains Act(u). Both routes of observing
a canonical field join by FORCE/Act and FR's canonical equations. These
operations commute with substitution because their S/R operands remain until
the relevant observation; no test for an unknown R being "non-canonical"
licenses an eager reconstruction. In particular u is not definitionally
THUNK(RETURN(EXTRACT(FORCE u))).

Prescribed scoped F reduces to FR of its exact acted value family; prescribed
scoped U of that F reduces to Q of the prescribed computation family. The
formation checker guards both families against the actual selected boundary.
From checked action of m at S m0 m1, scoped action of THUNK m is a value at
Q(S) (THUNK m0) (THUNK m1), with FORCE observation equal to the prescribed
action of m. The witness is not identified with every other quote at this type.
Keep raw THUNK commuting outside fixed conversion; no untyped rule may presume
the type of a neutral computation. Scoped FORCE action observes a checked
quoted value witness and retains the exact S and endpoints through the shared
boundary rule. New owner observation dispatch decodes the same scoped IR and
invokes only explicitly registered qualified observation equations.

These are local preservation obligations for the returning fragment. Ordinary
THUNK/force certificates justify phase changes; R's four checked VF contracts,
F/RETURN and explicit observations justify the derived field types and quality.
General non-returning/graded CF transport, U promotion and higher coherence
remain required extensions, not consequences of this construction.

The executable spellings of FR/Q are `#returning_family_v1 R` and
`#quoted_family_v1 S`. Native formation uses
`#proof_returning_family_v1 pR` and `#proof_quoted_family_v1 pS pR`.
The four computation fields use `#returning_{trr,trl,liftr,liftl}_v1 S m`,
checked by matching `#proof_returning_{field}_v1 pS pR pm` certificates.
Scoped U formation is `#proof_scoped_u_v1 pU pB pR pS`; checked THUNK action
is `#proof_scoped_thunk_v1 pThunk pB pQ pComputationAction`. The latter guards
the computation witness's prescribed subject and exact S instance as well as
the Q family and all contexts. An arbitrary witness at the same type cannot
replace it. Scoped FORCE/EXTRACT use ordinary native elimination and the shared
`#proof_scoped_witness_v1` rule. Native/source policy v5 introduced these additions;
older v4 canonical results remain historical evidence, not imported authority.

**Checked contextual substitution, agent decision (2026-10-17).** Before
admitting selected scoped action, introduce explicit typed substitutions
sigma : Delta -> Gamma. A local judgement in Delta has an ordered value chain
as its subject and a map classifier containing Gamma abstracted under its
complete raw Lambda telescope. Source keys are bound; destination values stay
free ordinary operands. Reindexing a map therefore changes its values without
rewriting formal source keys or hiding a binding graph in opaque payloads.

Empty and identity maps come from checked destination/source contexts. Extension
requires a checked Gamma,x:A, a checked prefix map and an independently checked
value v in Delta whose classifier converts to A[sigma]. Values only, including
checked type objects, can instantiate context entries; computations do not
become values through substitution. A checked derivation under Gamma then
reindexes to Delta by the same simultaneous capture-free Core substitution in
its subject and classifier. Context formation itself is not a substitutable
term judgement. Owner-local judgements must satisfy contextual substitution
admissibility; chosen families/partial families and these maps retain all their
dependencies in correctly scoped operands. Reindexing one map by another is
composition, with no second composition evaluator.

Domain matching compares the closed context telescopes up to bound-variable
alpha equivalence, aligning entries by their explicit order. This formal
renaming does not rename free semantic declarations, infer a correspondence
between nominal types or identify chosen witnesses. The substituted derivation
and every map premise are freshly verified; a displayed map is not authority.
The initial admissibility argument is induction over the checked rules: value
substitution preserves variables, universes, Pi/CBPV formation/use and the
explicit HOTT family/field premises; fixed pure equations commute with that
substitution. Bound domain telescopes protect the source of maps themselves.
General scoped action, graded identities and future owners retain their own
additional preservation obligations.

Initial selected-boundary implementation decision: a local boundary judgement
retains its protected source telescope, two checked map value chains and
the existing ordered boundary environment. Extension consumes explicit checked
extended maps, validates their prefix agreement, then checks the selected
center against the acted source type and actual two endpoints. Projection back
to each endpoint map reuses the context-map rules, not another substitution
engine. A source type variable's acted family is its already selected center;
a constant source type uses its diagonal family. No arbitrary relation may
replace that prescribed family. General dependent Pi/CBPV/datatype action still
needs its owner-local preservation rule. Initially scoped variable action can
return the selected center with its checked classifier; qualifying its fixed
variable equation must delegate the existing raw action implementation and
leave other unqualified action equations neutral.
Concrete initial boundary contract: extension consumes a prefix boundary,
two checked extended endpoint maps, the chosen value-family derivation and
the selected value witness. Map domains agree up to formal telescope alpha;
their parent value chains must agree with the prefix. Family endpoints convert
to the substituted declaration type. Its family is prescribed by that source
type: a source type variable selects its earlier center, while an expression
independent of all source entries selects Act of that expression. Other dependent
formers remain unsupported until their owner rule is qualified. The selected
witness must have that family's instance type at the actual mapped values.
The implementation compares the supplied family's subject with the explicit
scoped action of the source declaration type. Its checked family derivation is
required independently. Constant/variable laws establish the initial cases;
boundary extension contains no Pi/CBPV/datatype classification switch. Future
owned family-action proofs can use the same extension rule. This also admits a
definitionally constant source type without a syntactic free-variable shortcut.

Scoped variable/constant checking consumes a source derivation and the checked
boundary; it preserves the source abstraction rather than accepting an untyped
environment as evidence. Source value variables yield checked value witnesses;
type variables yield chosen value families; closed formation judgements yield
diagonal value/computation families. Initial constant value action requires
its classifier also independent of the source context. General computation
action is not inferred. Qualify only the existing variable-selection, empty/
unused-scope and diagonal-field equations for conversion, by delegating their
current implementation. General raw term/former action remains excluded.

Historical follow-up at `35638830` plus the prior context-map manifest:
family-value promotion accepts a family bounded by U_UINT64_MAX, although
formation of that universe requires an unrepresentable next level. This is
a verified prototype regularity gap, not an old-code claim. The finite-level
implementation then rejected that value promotion (and corresponding value
family recovery), while retaining a valid local family/instance at the bound.
The historical boundary manifest pins those regressions. This restriction is
superseded by v10's arbitrary-length natural levels: every finite bound has a
successor, and the former maximum family-value/recovery cases now admit through
the same phase/formation rules. Wrong phases and unrelated chosen families
still reject; no computation-family-to-value-family bridge is introduced.

**CBPV F/RETURN action, agent rule decision (2026-10-17).** Let B be a checked
selected boundary from source Gamma
to destination Delta, with endpoint maps sigma0 and sigma1. Write Act_B(t)
for the existing scoped action with Gamma abstracted under raw Lambdas. From
checked formation `Gamma |- F TOTAL empty A` and a checked family
`Delta |- A01 : VF(A[sigma0], A[sigma1], Ui)`, require fixed conversion
`A01 = Act_B(A)` and agreement of the universe bound. The CBPV owner then
forms `Act_B(F TOTAL empty A)` as a computation family between the two
substituted F types, with that same bound. This is local family formation,
not value-universe inhabitance or an assertion about an arbitrary computation.

For a checked source `RETURN v : F TOTAL empty A`, independently check that
the chosen computation family is the prescribed action of its classifier
and has the substituted endpoint types. A checked value witness must have
subject `Act_B(v)` and classifier `Act_B(A) v[sigma0] v[sigma1]`, up to fixed
conversion. The result is a computation witness with subject `Act_B(RETURN v)`
at that computation family's instance on the two substituted RETURN terms.
Wrong families, boundaries, values or classifiers reject through ordinary
pending conversion guards, rather than inferred correspondence.

The preservation argument uses precisely two existing raw equations:

```text
Act_B(F TOTAL empty A) (RETURN a0) (RETURN a1)
  = F TOTAL empty (Act_B(A) a0 a1)
Act_B(RETURN v) = RETURN (Act_B(v))
```

The selected value witness inhabits the inner value identity type; CBPV RETURN
therefore produces a computation of the displayed F type. Endpoints and the
chosen relation remain explicit. These equations commute with contextual
substitution by the existing scoped Core substitution law. Qualify them through
the CBPV owner's explicit pure predicate and run the existing action algorithm;
there is no second rewrite implementation. Freeze owner registration when its
conversion rule is obtained, so the pure equations cannot change during a
verification. This is an agent-designed extension of A Program's initial
fragment, not a claim inherited from a paper or approved as a new user axiom.
The implementation exposes `#proof_scoped_f_v1 pF pB pA01` and
`#proof_scoped_return_v1 pRETURN pB pF01 pVALUE01`; all arguments are freshly
checked certificates. HOTT owns the shared prescribed-family/endpoint guard;
the CBPV checking unit owns these two preservation rules. Native serialization
and source F-identity/extraction regressions pass at the current input manifest.
It does not qualify partial/effectful F, THUNK/U/FORCE/EXTRACT action, general
computation Pi or higher coherence. Those remain required subsequent work.

**Chosen computational Pi families, agent rule decision (2026-10-17).** A
checked value family `R : VF(A0,A1,Ua)` lives in Delta. A checked computation
family `S : CF(C0,C1,Uc)` lives in exactly
`Delta,x0:A0,x1:A1,p:R x0 x1`. Require that C0 contains neither x1 nor p freely,
and C1 contains neither x0 nor p freely. Their well-formedness then strengthens
to the respective one-argument contexts; family formation already supplies
their computation phase. Bind only x0 in C0 and x1 in C1 to construct the two
computational Pi endpoints, with universe bound max(Ua,Uc). These checks do not
rename free declarations or infer a correspondence from matching shapes.

The Pi owner constructs the explicit family term
`#pi_family_v1 A0 A1 R (lambda(x0,lambda(x1,lambda(p,S))))`. Its chosen R and S
remain ordinary dependencies. At independently checked computation endpoints
f0 and f1, its pure instance equation is:

```text
PiFamily(A0,A1,R,S) f0 f1
  = Pi(x0:A0, Pi(x1:A1, Pi(p:R x0 x1,
      (S x0 x1 p) (f0 x0) (f1 x1))))
```

S in this equation denotes the protected three-Lambda abstraction. Fresh
binders avoid capture, and ordinary Core application/beta instantiates it.
Checked R gives the third value-domain formation. Checked S gives the final
computation-type formation after application to the two typed computation
endpoints; three existing Pi formations produce the result. A witness is an
ordinary computational lambda taking x0, x1 and p and producing that selected
codomain witness. No value Pi, quotation or termination assumption is added.

This is a Pi-owned chosen-family constructor and local preservation equation,
not automatic identification with canonical Act(Pi). Canonical scoped Pi Act
still needs prescribed component action and its boundary-extension theorem;
general graded/higher action remains required. The constructor permits that
work to use checked family structure rather than trusting the raw Pi callback.
The implemented certificate is `#proof_pi_family_v1 pDomainFamily
pCodomainFamily`. Its explicit term is independently instantiated through the
generic HOTT computation-family rules, then normalized by the Pi-owned pure
rule. The current input manifest pins fresh-process and source-consumer checks;
source consumes a verified inferred descriptor, rather than a bare certificate.

**Prescribed computation Pi bridge, R2 specification.** Let a checked
boundary B have source Gamma and destination Delta, with maps sigma0/sigma1.
For `Gamma |- Pi(x:A,C) ctype`, set Aj = A[sigmaj]. A prescribed domain family
R must be checked as VF(A0,A1,ia) and convert to Act_B(A). Construct the frame
`Delta* = Delta,x0:A0,x1:A1,p:R x0 x1`. In that frame, weaken B and R, extend
the two checked maps by x0/x1, and use the existing checked boundary-extension
rule with center p. Denote that exact extension Bx. Its source is Gamma,x:A;
its prefix, endpoint maps and selected center are part of the contract.

A checked `S : CF(C[sigma0,x:=x0],C[sigma1,x:=x1],ic)` in Delta* must convert
to Act_Bx(C), not merely have the same endpoints. The chosen Pi-family
constructor above then gives P between the two substituted Pi types. The
Pi-owned bridge concludes `Act_B(Pi(x:A,C)) : CF(...)` and qualify its
instance equation by identifying it with this prescribed P. It must validate
B, R, Bx and S, including source-domain alignment, exact triple frame, prefix
maps, selected p, endpoint independence, and the max bound. These checks can
reuse boundary extension, context maps, the chosen-family constructor and fixed
conversion. They must not reconstruct another evaluator or choose R/S by shape.
The registered bridge checks those premises; it does not accept a symbolic
family/endpoint display in place of its derivations.

The substitution/action premise used here is
`Act_B(t[a/x]) = Act_Bx(t)[x0:=a0,x1:=a1,p:=Act_B(a)]`, with a0/a1 the two
checked endpoint substitutions and capture-free simultaneous substitution on
the right. It is conditional on each participating owner's equations commuting
with substitution. For a selected variable it is exactly lookup of its center;
for a source-independent reference it is unchanged; under a binder use a fresh
triple and extend the same maps. Owner former cases require their explicitly
qualified preservation rule. This is an induction obligation for each newly
admitted former, not a generic consequence of raw Reference registration.

For lambda introduction, assume the checked source body m:C and its selected
computation witness `m01 :c S m0 m1` under Bx. The triple lambda
`lambda x0. lambda x1. lambda p. m01` has the chosen Pi-instance type: apply
three computational Pi introductions, then use beta for the two endpoint
lambdas in S. It is a computation witness, and cannot fill the value slot p.
For application, independently checked `f01 :c P f0 f1`, `a0 :v A0`,
`a1 :v A1`, and `a01 :v R a0 a1` yield
`f01 a0 a1 a01 :c (S a0 a1 a01) (f0 a0) (f1 a1)` by three existing
computation applications and the same Core substitution. Reindexing Bx by the
map assigning x0/a0, x1/a1 and p/a01 identifies this with the prescribed action
of C[a/x]. This uses the explicit substitution/action law, not equality
reflection. A source-level action rule additionally checks that the given
witness subjects are the prescribed Act terms.

These arguments establish the required shapes and reduce local preservation
to existing Pi formation/use, checked substitution and the boundary-extension
premises. They do not prove every source body has such a witness. The registered
lambda rule carries the checked source, family, extended boundary and body
witness derivations; application witnesses use ordinary Pi checking and the
shared HOTT admission rule below. Both use the existing action algorithm. The beta square commutes
because simultaneous substitution maps the selected triple to a0/a1/a01 on
both sides, with fresh binders preventing capture. General higher interchange,
computation transport, and U/graded bodies require their own rules; they are
not consequences of this chosen-family instance equation.

**Executable prescribed Pi rules, 2026-10-17.** The Pi owner registers
`#proof_scoped_pi_v1 pPi pB pR pBx pS` and
`#proof_scoped_lambda_v1 pLambda pB pPi01 pBx pBody01`. The bridge and chosen
family formation share one triple-frame decoder and formation guard. For Bx,
check its protected source telescope against Gamma,x:A and its destination
against the frame. Its environment must convert to B extended by exactly
x0,x1,p. Source endpoint substitutions prescribe the frame domains; R's
instance prescribes its last domain. Independently checked boundary data
also ties the endpoint-map prefixes to that environment. The same scope/frame
guards serve lambda introduction. Lambda checks the body witness's prescribed
subject and instance classifier before returning the canonical acted lambda
as a computation witness.

HOTT's shared boundary rule
`#proof_scoped_witness_v1 pSource pB pFamily pWitness` checks an independently
derived candidate at its prescribed scoped subject and classifier. It requires
source/witness value or computation phase to agree, checks all destination
contexts, and guards the family's prescribed action and actual endpoints.
Three ordinary computation applications can supply the Pi-application witness;
there is no second application elaborator or proof inferred from term arity.
The rule also serves value and RETURN witnesses. It neither constructs a
witness from a displayed type nor upgrades quotation/phase/quality.

The qualified Pi predicate admits only observed Pi instances, annotated lambda
action and formed annotated-lambda application action. It delegates the one
existing scope decoder/action algorithm and shared Pi telescope constructor.
Unobserved Pi family objects remain explicit; neutral/unknown function action,
U/THUNK/FORCE/EXTRACT action, grades and higher interchange remain unqualified.
Native CLI registries install these actions before obtaining sealed conversion.
Source consumes independently admitted native action descriptors through the
existing classifier-owner dispatch. The source planner below also generates
the supported scoped proofs; general scoped translation still needs further work. No new Core term or source-owner switch is introduced.

At the [Pi-action manifest](evidence/2026-10-17-restart-pi-action/verification.json),
fresh-process checks cover constant/dependent
codomains, ordinary and maximal-bound lambda witnesses, beta confirmation,
separately chosen relations with identical endpoints, changed valid boundary
prefixes, wrong phases/frames and nontrivial contextual reindexing. The same
source formal and free destination identity can coincide without capture.
A source consumer still verifies after its source/provider are deleted. Pure
lambda action preserves zero/split work boundaries and resumes its serialized
residual in a fresh graph through the common driver. These tests qualify the
stated executable fragment, not general scoped source synthesis or higher laws.

**Owner-dispatched source action planning, 2026-10-17.** A source action
request contains the checked source context descriptor, declaration environment,
inferred operand and either a checked selected boundary or the explicit ambient
unary-Act mode. Value/computation operands independently synthesize their native
classifier's formation through the existing source driver. No expected `::`
annotation participates. The owner registry tries the operand's semantic owner,
its classifier's owner, then the HOTT structural fallback. A NULL registry key
is permitted only for this action fallback, not source synthesis/application/
adaptation. There is no Pi/CBPV/HOTT switch in the generic source driver.
Owner callbacks receive the inferred native subject as their input term,
plus operand/classifier/boundary descriptors. An independent test type owner
adds an action method by registration and produces a freshly admitted diagonal
without changing the generic driver.

Pi plans the existing scoped Pi/lambda proofs: synthesize its native domain,
obtain the domain action, construct three fresh binders and their checked
contexts, and extend the checked endpoint maps/boundary with that exact center.
Source body/classifier premises use the same IR synthesis/formation operations;
recursive action is another explicit request, not a recursive C evaluator.
Application plans the function action, two argument substitutions and value
argument action, then uses three ordinary application certificates and the
shared HOTT witness rule. CBPV owns the analogous F/RETURN planning and its
value-phase adaptation. Every generated proof is admitted by the existing native
kernel before its descriptor is used. Pending context/boundary/type requests
must be demanded before an owner callback inspects their descriptive results.

**Context regularity projections.** The new native rules are:

```text
p derives a judgement in Gamma       p derives Gamma,x:A context
-----------------------------       ---------------------------
context_of(p) derives Gamma context  context_parent(p) derives Gamma context
```

Every registered local rule already has the obligation that its conclusion's
context is well formed. Context-of exposes that invariant; it does not create
classifier-formation evidence or grant trust to a displayed sequent. Parent
projection uses inversion of a checked context extension and rejects empty or
non-context premises. Fresh proof verification still checks the original full
derivation, including required siblings. Context/variable/weakening, Pi/CBPV,
conversion and the current HOTT/map/boundary rules preserve this invariant
through their checked context premises. Future owners must establish the same
context regularity before using this interface; no stronger universal
classifier/universe-regularity theorem is inferred here.

For ambient unary function action, HOTT constructs a diagonal context boundary.
It processes one checked source prefix per IR stage, keeps the full destination
context fixed, extends both endpoint maps by the actual variable, and checks the
type's selected action together with native value reflexivity as its center.
Thus the boundary is admitted by the same extension rule as a user-selected
one. Pi action then uses that boundary; diagonal cases reduce by the qualified
rules without erasing the actual selected centers. Types needing unqualified
U/higher action can still block this construction. Existing value and TOTAL/
empty computation reflexivity remain native rules; no guessed totality or
source-level relation matching is introduced.

The executable fragment now includes closed/dependent/nested lambda action,
formed lambda application in bodies, ambient type/value dependencies, shadowing,
computed domains and the finite maximal bound. Independent `::` checks include
ambient reflexivity; wrong functions, arguments and paths preserve the previous
output. Generated artifacts contain native certificates and code, with no source
action/synthesis controls; a native checker needs neither source adapters nor
the deleted source/provider files. Private control names are not implicitly
accepted as source programs. General neutral, U/THUNK/FORCE/EXTRACT, effectful
and higher action remain required open work. This is compiler planning over
shared IR, not completed cross-process verification-progress resumption.

**Qualified equation ledger (R2).** These entries exhaust the current pure
registry; a descriptive raw equation does not appear here unless qualified.
All rows are conditional on checked premises when used for a typing conclusion.
The existing tests provide finite executable evidence, not a full soundness or
coherence theorem.

| Equations | Owner and preservation reason | Current evidence / remaining obligation |
| --- | --- | --- |
| Core beta; annotated lambda application exposes a raw beta redex | `core.c`, `pi.c`; checked value substitution into the computation body and its dependent classifier | `tests/core.c`, `tests/verify.c`, `tests/conversion.c`; general metatheory remains E1 |
| FORCE(THUNK m), EXTRACT(RETURN a), BIND(RETURN a,k) | `cbpv.c`; C preserved; extraction requires F TOTAL empty; BIND uses the checked continuation and its initial independent result type | `tests/cbpv.c`, `tests/verify.c`, `tests/conversion.c`; graded/dependent BIND still open |
| Empty/unused scoped action; selected variable action | `hott.c`; remove only an unused source scope or select its exact checked center | `tests/hott.c`, `tests/hott_boundary.c`; general scoped structural action still open |
| Diagonal trr/trl; diagonal liftr/liftl | `hott.c`; endpoint A is unchanged; lift has the reflexivity classifier | `tests/hott_verify.c`, `tests/hott_boundary.c`; no equation for arbitrary chosen loops |
| F TOTAL empty instance at explicit EXTRACT observations; RETURN action | `cbpv.c` qualified predicate delegates the one raw action algorithm; selected value family/witness determines the inner type | `tests/hott_boundary.c`, `tests/source.py`, `tests/quotation.py`; neutral endpoints included, partial/effectful identities still open |
| Canonical U(C) instance; FORCE(Act u); total EXTRACT action | `cbpv.c`; all independently formed diagonal instances quote their CF identity; selected cross-CF family quality is separate; Act(FORCE u) only demands source WHNF | `tests/quoted_identity.c`, `tests/quoted_identity.py`, `tests/quotation.py`, direct pure-driver tests/hott.c; partial extraction rejects, general chosen/graded U and higher coherence remain open |
| Chosen returning/quoted instances and four field observations; prescribed scoped F/U; FORCE of checked THUNK action; scoped FORCE | `cbpv.c` and `cbpv_hott.c`; exact S = returning_family(R) quality and prescribed-boundary guards; existing HOTT decoder/owner observation dispatch | `tests/returning.py`, `tests/hott_boundary.c`, `tests/quotation.py`, `tests/hott.c`; no raw THUNK commuting, quote eta or witness collapse |
| Chosen Pi-family instance | `pi_family.c`; checked triple frame yields three computation Pis with max bound and exact R/S | `tests/pi_family.py`, `tests/pi_action.py`; no automatic equality of arbitrary chosen families |
| Prescribed Pi instance; annotated lambda action; formed annotated-lambda application | `pi.c` delegates existing action; `pi_family.c` checks selected components/frame/boundary and body; `hott_boundary.c` checks independently derived witnesses | `tests/pi_action.py`, bounded/fresh-graph `tests/hott.c`; neutral/general function action and scoped source synthesis remain open |

Normalization requests and checker transitions are staged computations, not
additional equalities of program terms. Congruence uses the same equations
under binders/operands with context conversion. No eta, arbitrary application
Act, general U-instance or graded action law is silently added. The upstream comparison
inputs remain pinned in the Narya reference manifest; no upstream theorem is
adopted as a proof of these A Program contracts.

The shared term equations have the following structure:

```text
Act(x)        = x01
Act(f a)      = Act(f) a0 a1 Act(a)
Act(lambda(x,b)) = lambda(x0,lambda(x1,lambda(x01,Act(b))))
```

These schemas require the dependent boundary telescope and the acted domain;
they are not untyped arity heuristics. Semantic-reference action is supplied by
its owner under that contract. An unknown owner remains unsupported/neutral,
not reflexive by default. Iterating Act retains the selected higher boundaries
and witness terms; matching endpoints does not collapse different paths.

**Executable Act representation, agent implementation decision.** Use unary
`#Act t` for a closed/ambient symbolic action. Residual scoped action is
`#act_scope environment abstraction`, where the abstraction binds every source
variable whose selected boundary appears in the environment. The environment
is `#boundary_empty` or `#boundary previous left right witness`; its entries are
ordered by the abstraction's binder telescope. Source identities stay bound
inside ordinary Core lambdas, rather than becoming substitutable free keys in
an owner-private map. Endpoint projection uses Core simultaneous substitution;
the environment and source abstraction are ordinary shared IR operands.

An action owner supplies fixed equations for its formers. HOTT owns scoped
variable/Lambda/Application structure; Pi/CBPV own their annotation/type and
computation equations. An owner may explicitly permit the ordinary application
equation for a formed function application; an unknown semantic head is not
assumed to be a function by counting its arguments. The operational registry
does not establish any typing premise. Each step decodes temporary scope views
from IR, destroys those views and leaves a complete residual expression.

Type-family action is observed by applying its two explicit endpoints. In
particular, bare Act(Pi/F/U) is retained as a chosen family rather than erased
to an unannotated binary lambda that loses its transport/lift structure. Pi
instance action builds the dependent triple Pi telescope. U instance action
builds U of the computation identity at the two FORCE observations without
executing them. F instance action simplifies for rigid TOTAL and empty effects,
yielding F of the selected acted value type at the two explicit EXTRACT
observations, including neutral endpoints. Other grades/effects and general BIND action remain
explicitly unsupported obligations, not assumed equal by returned values.

The raw RETURN/THUNK/EXTRACT action equations commute the constructor
with its operand's scoped action; nonempty-scope raw FORCE retains that
description. Unscoped Act(FORCE u) demands the source computation instead of
commuting back against FORCE(Act u). Their preservation requires the corresponding
CBPV formation/use premises (especially TOTAL/empty effects for EXTRACT).
Annotated lambda action retains endpoint domains and the selected domain-path
type on its three binders. Raw Core lambda action is administrative syntax,
not a newly synthesized unannotated source function.

For the canonical diagonal family Act(A), transport returns its operand and
lifting produces Act of that operand. A different witness with coincident
endpoints is not this diagonal family. Scoped nonconstant families retain their
selected witnesses, and iterated Act remains distinct. These executable equations
are E1 probes; local typing, general substitution/reindexing preservation and
higher coherence must still be established before accepting their results.

The local preservation argument has explicit premises: checked boundary maps
give endpoint terms the substituted source classifier; a selected variable's
center has the acted classifier at those endpoints. Lambda extends that
telescope by two domain values and their domain witness; application uses the
function identity's dependent triple Pi. RETURN/F formation require a checked
value identity, and U formation requires the computation identity at its FORCE
observations to be a computation type. This derives the shapes of the implemented
equations while leaving their premises to the forthcoming local verifiers.
It does not infer a general coherence theorem from the operational tests.

Universe identification elimination also needs its own owner contract: a
checked R : Id(U_i,A,B) is a chosen identification whose binary instance at
a:A and b:B is a value type. It is not an ordinary CBPV function inferred from
two application arguments. Computational Pi identity instead supplies the
computation-family judgement used by its triple telescope. The checker must
distinguish those classifier-directed eliminations, including universe levels,
from runtime function application and retain any necessary family judgement.
The proposed common total-pure extraction rule does not erase this distinction.

Boundary environments are canonical data chains, and their source abstraction
exposes the corresponding raw lambda prefix. Malformed prefixes fail; unknown
environment data remains blocked. Dynamic computations inside an environment
tail and general higher action/transport require further specified demands.

**Universe identification.** A chosen `R : Id U_i A B` has checked operations
with contracts corresponding to:

```text
trr R : A -> B                 trl R : B -> A
liftr R x : R x (trr R x)      liftl R y : R (trl R y) y
```

These contracts are obligations on the HOTT implementation, not automatic
operations of any arbitrary binary relation. Pi/CBPV/datatype computations must
be derived from their specified formers and selected boundaries. Particular
diagonal computations can simplify by fixed rules; arbitrary loops stay distinct.

**Reduction confirmation.** For accepted pure t:A and a fixed typed reduction
to u, retain or construct the evidence needed to check an internal equality
witness. Where conversion establishes t and u definitionally equal, reflexivity
can be checked at the corresponding endpoint type. General paths require the
appropriate explicit congruence/transport; they are not blanket code-replacement
permissions. Effectful contextual equivalence requires an observation model.

**Forward subject reduction and confirmed rewriting (agent decision,
2026-10-18).** `#proof_reduce_v1 pt` checks pt as a value/computation judgement
`Gamma |- t : A`, then normalizes only t with the fixed pure registry. It
concludes `Gamma |- nf(t) : A`. Each forward contraction uses its registered
owner's preservation contract and the same common capture-free driver under
binders. Context/classifier stay fixed. This does not type arbitrary expansions
or turn an untrusted normal-form wrapper into evidence. `proof_normalize_v1`
retains its existing classifier/formation behavior.

A native confirmed rewrite has four checked premises: explicit formation pA,
original term pt, exact `proof_reduce(pt)` pn, and checked equality peq at
`Act(A) t nf(t)`. V6 required the exact `proof_confirmation(pA,pt,pn)`
constructor; v7 supersedes that restriction with HOTT-owned phase, context,
canonical-family and endpoint checks on the freshly admitted judgement. The six-argument form
`#proof_rewrite_v1 pA pt pn peq root_label type_label` verifies
these exact associations and produces three inferred descriptors for old/new/
equality. Its local result is publication metadata, not a new property proof.
The shared verifier DAG checks common premises once. Explicit formation avoids
assuming classifier regularity at the finite universe boundary. Existing HOTT
phase/quality restrictions remain authoritative; no Pi/graded witness is
invented. Forward reduction itself supports checked term phases.

**Explicit equality input (agent decision, 2026-10-18).** Let pW freshly prove
`Gamma |- w : Id_A(t,t)` or an identity convertible to the required endpoints.
The following existing rules derive the desired certificate without a new axiom:

```text
pR = proof_diagonal_family(pA)
pI = proof_family_instance(pR, pt, pn)
peq = proof_convert(pW, pI)
```

This preserves w and its proof; only its classifier changes. In particular,
a supported scoped computation-Pi action can supply pW. The rewriter need not
reconstruct that action or depend on source synthesis. `ir_hott_confirmation_proof`
constructs this certificate DAG; it does not admit it. `ir_hott_confirmation_check`
consumes already checked premises, reuses the ordinary HOTT equality frame and
endpoint guards, and queues fixed conversion before the local record commits.
It checks the canonical family itself, not just its endpoint types. Two distinct
paths at that same canonical identity remain distinct; a chosen alternative R
with the same endpoint types does not become Act(A). The record's equality proof
may have any checked derivation satisfying these conditions. Direct record tests
cover variable proofs and reject foreign families/non-equalities.

This is evidence consumption. The native automatic-confirmation primitive
retains its VALUE/TOTAL-empty-F scope; v9 separately plans supported Pi witnesses
through the shared elaborator as described below. General computation
reflexivity is subsequently derived in native v26 as specified below; quotation
eta, equality reflection and coherence do not follow from this interface. Endpoints still
must have the fixed conversion justified by forward reduction; arbitrary paths
cannot authorize a different program replacement. Formation at the universe
boundary remains an explicit prerequisite. The shared normalizer and proof DAG
perform all checking; there is no second replay/evaluation algorithm.
A computation witness remains an IR_COMPUTATION judgement at the canonical CF
instance. Its typing does not establish value inhabitance or termination and
does not promote CF to VF. Publication records that exact phase; forward pure
reduction, rather than executing or reflecting the supplied witness, justifies
the replacement. General effectful observation/totality remains separate.

The last two arguments are canonical `#rewrite_label_v1_NAME` metadata
references, not proof premises. They bind the requested definition/type names
even if two aliases have identical certificates. Shared scalar metadata owns
both these labels and existing `#compile_label_v1_NAME` labels in distinct
namespaces. Their common allocation/resolution algorithm does not give either
namespace proof authority; native admission still rejects source-stage proof
operations. This factors one concept rather than adding a second label codec.

`ir-solve [--fresh] [--reduce type-root [--confirm witness-root]] input.a root output.a V W` supplies
the selected term and explicit type certificate. A raw type root must prove
formation; an inferred value-type root supplies its claim directly. An inferred
value root is converted to formation only through the existing checked
`proof_value_type_v1` rule. Other phases cannot be guessed from syntax. In
particular computation-Pi terms admit forward reduction and can consume an
explicit typed confirmation. V9 automatic generation also handles the supported
Pi/lambda/application fragment, including dependent and ambient contexts;
unsupported actions still require evidence or fail explicitly.
No failed confirmation publishes replacement code or an equality root.

The saved Solve request binds the operation and selected code/type to every
required module obligation, including both selector labels and the exact explicit
witness certificate when supplied. Two aliases of identical evidence are the
same chosen proof input; changing the evidence requires an explicit fresh task.
No changed root or assurance is published before
fresh success. Replace only the selected definition and add a named typed
equality witness. Original expectation/assurance records retain their old
descriptors/provenance; the new proof retains its input certificate. Other
aliases keep their references; nominal declarations are not renamed by shape.
If the subject already agrees, fresh checking still occurs but publication
retains its root/history. The selected definition is the latest occurrence of
its name; earlier shadowed definitions stay separate required obligations.
Whole and partitioned work on one request give the
same artifact. Operational failure/corruption preserves prior output; failed
confirmation adds no replacement or assurance. Effects and general runtime/
HOTT realization remain requirements of the main Plan. Native/source v6 introduced
forward rewriting; v7 records evidence consumption and its changed checking steps.

**Saved verification, R3 agent decision (2026-10-17).** The initial
cross-process policy is fresh deterministic prefix validation. It is a
reference admission semantics, not a source reload, stored-success flag,
trusted hash cache or a second replay evaluator. Existing native certificates
remain the authority inputs; a saved internal memo is never an input premise.
The same common computation engine and frozen owner registry perform both
validation and subsequent work.

A governed verification request is an ordinary versioned owner term reachable
from a module root. Its logical fields are:

```text
verification_request(registry, demand, certificate, prefix_length, residual)
```

The native prototype implements these fields as:

```text
#verification_request_v1 registry #verification_strategy_v1 certificate #u64_K residual
#verification_registry_v1 #native_verification_policy #u64_16 #u64_computation_count catalog
#verification_rule_v2 proof_operation #u64_arity #u64_premise_count #u64_kind tail
#verification_rules_empty_v1
```

`scalar.c` owns canonical `#u64_0` through `#u64_18446744073709551615`.
Signs, leading zeroes and overflow reject; these are metadata, not universes or
new Core constructors. `runtime.c` composes the native semantic owners once
for the native parser, checker, Solve client and compiler's native foundation.
Its policy/version commits to native engine, pure equations and demand semantics;
the exact proof operation/arity/premise/kind catalog and computation count are also
recorded. Catalog shape cannot identify callback meaning. A change in checking,
equations or strategy requires a policy-version bump even if names/counts stay
unchanged. This is a trusted native profile contract, not an inferred code hash
or automatic version validation for arbitrary dynamically supplied owners.
Kind 0 is a native checking rule; generic claim/require rules may preserve DATA
without converting it into logic. Kind 1 is a certificate/module program whose
result must be IR_DATA. Catalog v1 is historical and lacks that field. Inert
staging names and data sorts are vocabulary, not activated proof constructors.

The registry operand describes the required proof constructors, pure equations,
checking controls and their semantic versions. The demand is the fixed native
verification strategy. The certificate includes all required root/sibling
obligations through the existing require constructor. The natural-number prefix
length is an unsigned 64-bit count of completed public contractions from
`check certificate`; overflow on parsing or advancement rejects rather than
wrapping. The residual
is the exact shared IR after those contractions. Numeric encoding is a governed
scalar literal, not a universe level or pointer. All fields are untrusted until
validation; neither a large count nor a displayed sequent grants authority.
Existing graph aliases, #root/#require and ordinary owner applications suffice;
no second serialized C graph or source AST is required.

A request retains context, phase, source certificate, descriptor fields, chosen
witnesses, actual declaration references and its complete dependency closure.
Owner-private stacks/indices may be rebuilt as temporary views. The governed
residual can contain the existing topological work/result IR, including a
pending local guard, but only as a candidate state. It is not accepted directly
by the current private verification handle. The initial public state is
`check certificate` at prefix zero. A terminal error retains the failed request
and diagnostic provenance; it does not manufacture a certificate of failure.
A terminal result still requires the root's admitted sequent and statement
obligations before publication of an assurance.

**Validation algorithm.** Check the envelope, dependency closure, request
shape, count encoding, demanded strategy and supported registry versions.
Then freshly start from `check certificate`, advance exactly prefix_length
contractions with the same engine, and compare the obtained residual with the
candidate by scoped alpha equality. The terminal observation at that exact
boundary is allowed; a trace that stopped or failed before the declared count,
a changed candidate or a changed sequent rejects. Only the freshly reconstructed
state becomes the resume handle. A displayed final sequent, supplied result
memo, altered work list or bypassed sibling cannot enter that handle directly.
No callback can turn an unchecked candidate state into admitted premises.

Freshly loaded free references must be shared by the certificate and residual;
matching payloads or labels from separately loaded declarations do not match.
Replay can allocate fresh bound variables, compared under alpha. For this
initial native-checking contract an owner may allocate canonical intrinsic
literals and bound variables, but cannot silently allocate new free nominal
declarations during a resumable step. Any future operation requiring that must
make its creation/provenance an explicit governed input/event and extend this
contract before qualification. This does not merge generated declarations by
shape or impose that restriction on inert artifact reference allocation.

The supported registry is fixed while validating/advancing a handle. A changed
or unavailable semantic version rejects that saved request before admission;
there is no silent fallback to a new theory. One may explicitly create a new
request from the retained native certificate under the new registry, at prefix
zero, with full fresh checking. That is a new validation run, not continuation
of the old budget. All dependency operands remain reachable and freshly checked;
there is no implicit original-source lookup. Current canonical intrinsic names
end in version tags where applicable, but those names alone are not the complete
registry-version manifest; the native prototype additionally checks the policy,
separate semantic version and exact proof catalog described above.

**Budgets and observations.** Record useful work and revalidation cost
separately and expose both; do not hide replay work in artifact loading.
A public work boundary has a canonical observation: completed sequent,
checking error, explicit blocked demand, or work remaining. Observing a terminal
boundary consumes no additional useful contraction. If a probe of the next
common step would rewrite, leave the request at its pre-probe residual and
report work remaining; account for this observation effort as admission/driver
cost rather than hiding it in the useful prefix. Exported status is descriptive
and must be reconstructed. This avoids making an exact last-contraction budget
look different merely because one caller performed terminal observation before
saving. Zero/zero I/O does not perform this observation or change the file.

The interface must accept bounded validation and work budgets. Initial creation
has a zero-length prefix; a resumed request first validates its saved prefix.
After validation, work budget n advances at most n further common transitions
and increments only the request's work prefix. Validation budget consumes the
same engine's replay attempts, plus documented structural admission transitions.
The native API charges one credit for initial metadata/closure admission, one
per replay attempt, one for residual matching, and one for canonical observation
after a work quantum. That observation credit is reserved before advancing new
work; without it no useful work advances. A new prefix-zero request therefore
needs three validation credits before it can observe or perform useful work.
Logical credits do not bound wall time or memory: manifest traversal, closure
and alpha comparison, a common contraction and I/O have size-dependent cost.
Reading, writing and zero/zero inspection do not validate or advance anything
and do not change persisted counters. An existing canonical checkpoint resaves
byte-identically with zero budgets. Creating a first request adds its metadata
root, without implying any validation or completed work.

If validation exhausts its budget, no work starts and no assurance is admitted.
Its current progress may be retained in the live process; exporting it remains
an untrusted request requiring prefix validation in the next process. It is
not an imported trusted checkpoint. The first implementation must report this
case distinctly from semantic rejection and from a validated-but-pending work
request. An explicit blocked owner demand also stays pending, not false/done.
Invalid saved state or unavailable rules/dependencies rejects continuation.
A freshly reconstructed genuine checking error is a failed proof, distinct
from corrupted-state rejection; neither admits its unfinished claim.
Required publication behavior on allocation/I/O failure is to preserve the
previous output. Earlier inspection found that `IR_COMPUTE_ERROR` conflated
invalid work with some allocation failures. The 2026-10-18 operational-error
implementation supersedes that interface gap: invalid work remains ERROR,
explicit owner waiting remains BLOCKED, and operational failure is FAULT.
`failed` therefore describes an invalid checking request, not a proof that the
request's proposition is false. Native policy version 2 introduced this changed
stopping contract. Native v19 introduced shared logical-failure recovery and
source v19 introduced scoped structural-preimage candidate search. Source v20
added derived returning families and dependency-localized explicit action,
without changing the native-v19 checking/pure engine. Native v20/source
v21 added declared constructor action, typed equality-node introduction and
classifier-directed application action. They retire the preceding policies;
native v21/source v22 add checked dependent index signatures and code-kind
projection. Native v22/source v23 retain complete signatures in schema lists
and introduce declared value codes through `proof_data_code_v1`. Native indexed
constructors use protected self cursors in `data_constructor_build_v2`; the old
v1 builder remains inert. Source indexed reconstruction/syntax, indexed
elimination, varying-family and induction action remain required.
Frozen v18 adds uniform source Match lowering and changed
branch/source freshening events; it introduces no native proof rule or pure
equation. V17 retains explicit typed nominal captures in source
literals and native families. It supersedes the unqualified v16 schema-only
parameterization; v16 added literal/member planning and projected field contexts.
V15 added the shared native-rule join
and raw induction producer, changing saved producer steps and fresh-key events.
The structural result-list index is scoped to each opaque verification handle;
it caches no proof validity and changes no logical callback, fuel or replay
contract. Unscoped low-level steps retain temporary indexes. Native v14 added
the five uniform-induction rules,
pure field/IH application and fresh branch-type keys. V13 added uniform constructor introduction,
typed head reduction and shared constructor/value reconstruction. V12 added
shared datatype formation planning and its fresh row keys/stopping steps.
V11 added the native nominal datatype
schema rules in section 4 and installed declaration codecs in the common runtime.
V10 introduced arbitrary-length universe levels and shared their scalar
representation with checked bounded metadata. V9 bound
shared elaboration, program kind, data-result isolation and governed native
freshening. V8 was the preceding
program-kind trial, including its LOCAL-result contract; v7 added explicit equality consumption;
v6 introduced forward subject-reduction and selected-root publication. Native v5 introduced chosen returning/quoted
families and owner observations; v4 qualified canonical observations and trial
v3 had only the U/F instance equations. Decodable older/future candidates reject
until explicitly restarted from their native certificates under the current profile.
Retired producer names/catalogs may fail parsing first; --fresh cannot reset an
undecodable file. Its matching retained source snapshot is the recovery path,
without a compatibility interpreter. Finished native logical vocabulary is retained.

**Operational failure boundary.** `memory.c` owns the common allocation API
for Core, storage, local owners and publication support. A nested thread-local
scope records any failed allocation and propagates it to enclosing scopes.
Scopes are host diagnostics, never IR assumptions, memo authority or serialized
continuations. They permit one chosen allocation to fail for deterministic tests;
subsequent allocations succeed normally, so a faulty publisher cannot rely on
continuing resource exhaustion to prevent an overwrite. Owners using another
allocator must explicitly return an operational failure instead of invalidity.
Source-owner synthesis, classifier-directed application, phase adaptation and
Act dispatch also preserve -2, including owners that use an external allocator.
An extension test returning that status directly exposed an intermediate loss
of the status in three source dispatch paths; the paths now forward it intact.
No new type-specific driver branch is required. Raw/pure HOTT action owner
callbacks likewise retain their explicit invalidity/fault distinction.

The common `ir_compute_step` reports -1 for invalid work and -2 for operational
failure, including shared allocation failure. Neither commits a contraction or
changes its output argument. An explicit owner -2 and a proof callback's -1
operational outcome propagate through the same driver; nested pure conversion
does not erase the distinction. Bounded execution retains prior committed
contractions/term and reports `IR_COMPUTE_FAULT`. Counter exhaustion is also an
operational failure, not a rewrite or certificate rejection. Temporary graph
allocations may remain unreachable after a failed attempt; graph lifetime still
owns them, and no semantic rollback or extra useful fuel is inferred.

Prefix admission scopes metadata matching as well as replay/work/observation.
Any operational failure yields `IR_RESUME_FAULT`; result and snapshot accessors
grant no publication. Native Solve returns exit 1 and keeps the previous output.
A client retries from its original governed request in a fresh handle; a faulted
private handle cannot be saved as a failed-proof checkpoint. The blocking
compiler likewise preserves output and identifies operational versus invalid
checking in its common-computation/admission diagnostics. Allocation tests wrap
the actual CLI entries, with no production environment switch or second checking
algorithm. This qualifies the tested native/source profiles, not arbitrary
external allocator or device behavior.

For a successfully validated request, splitting a work budget n into a and b
with a+b=n must produce the same residual, prefix length, result/failure and
required obligations as one n-step run, modulo bound-variable alpha and fresh
artifact relocation. Saving/loading between a and b introduces validation cost;
it does not count as useful work or justify claiming equal total runtime cost.
The exact displayed diagnostic and wall-clock duration are not semantic fuel.
An exported validation attempt is not itself proof of validation progress.
This initial policy can replay an arbitrarily large prefix and may cost
quadratically over many restarts. Report that cost; no performance improvement
is claimed. Later proof/certificate-based reuse must refine this admission
contract with its own evidence rather than weakening it for convenience.

| Saved input / operation | Required outcome |
| --- | --- |
| Prefix zero and zero validation/work budgets | Inert load/resave, no admission or new assurance |
| Valid prefix k, enough validation, work zero | Reconstruct and admit the candidate state only; persist the same work boundary |
| Valid pending prefix k, then work a and fresh-resume work b | After sufficient validation, same logical state as work a+b; report both validation costs |
| Valid completed prefix | Fresh validation may admit its sequent and the matching ::: after all siblings; stored completion alone cannot |
| Valid error/blocked boundary | Preserve error/blocked status; no assurance of the unfinished claim; arbitrary further steps cannot be claimed |
| Prefix count beyond actual terminal step | Reject; there is no invented padding computation |
| Changed context, classifier, selected witness, free declaration or saved memo | Reject a residual that is not the exact reconstructed state; a changed source certificate must be checked as its own request |
| Changed dependency or unsupported registry version | Reject continuation; an explicit new request starts fresh at zero |
| Insufficient validation budget | Report validation pending; consume no useful-work budget and grant no assurance |
| Invalid/unknown request representation or I/O/allocation failure | No admitted result; preserve the previous output on publication failure |

R3 implementation map: `checkpoint.c` owns the request/count/version view and
opaque prefix-admission handle beside `verify.c`. Both replay and work use the
common engine; `ir_verification_observe` probes its next step without committing
a contraction. Semantic owner callbacks remain pure except for canonical graph
allocation. `ir_resume_start_bound` compares the saved certificate to the
rebuilt current closure inside initial budgeted admission, before any useful
work. `inferred.c` shares R1's statement-to-obligation constructor, and
`ir_module_emit` shares descriptive statement/assurance-pair construction with
the blocking compiler. Neither helper admits a result.

The native `ir-solve input.a root output.a validation-fuel work-fuel` client
preserves original statements, and appends/replaces one ordinary named request
root without reserving its spelling. All original statements, including unused
siblings and supplied assurances, participate in the guarded certificate.
Multiple checkpoint roots and selecting the checkpoint as the program root
reject. A successful fresh result removes the checkpoint, wraps the selected
bare certificate in a native descriptor when necessary, and emits the eligible
original descriptor/expectation/assurance pairs without replacing their native
classifier metadata. `validating`, `pending` and `blocked` retain the workspace;
`failed` retains a genuinely failed request and returns exit 2. No new assurance
is generated in these cases. Supplied untrusted assurances remain input records
even after failure and continue to fail native admission. A rejected checkpoint,
invalid selection or failed publication returns exit 1 without replacing an
existing output. `--fresh` explicitly starts over from the current guarded
native certificate and policy at prefix zero. Reported costs cover this
invocation; the request prefix retains cumulative useful contractions.

This native checking profile alone does not implement source scheduling.
Unfinished source expectations use the governed module stage below and cannot
be misread as native inferred descriptors. Both blocking and bounded compilers
are clients of those same module rules. Full source grammar, generic runtime
requests and reuse beyond fresh prefix validation remain explicit epoch work.

**Source-module stage, implementation decision (2026-10-18).** Compilation is
an earlier computation in the same framework. The governed input is an ordered
list of statement records `(kind, name, origin_flags, term, annotation)`, with
kind retaining definition/expectation/assurance/required and flags retaining
source versus native and dependency-required provenance. Identifier labels are
canonical inert metadata; they do not identify declarations or create a typing
rule. Terms/annotations retain their actual shared references and binders.
The full supplied dependency closure is flattened in its existing postorder;
no source path or source-file lookup is required on continuation.

`proof_compile_module(input)` is a source-profile certificate with no imported
premises. It starts `next(input, input, empty_environment, empty_output)`.
For each statement, `next` builds the same independent synthesis/expectation or
native-obligation request used by compilation. `synth` demands its descriptor;
`admit` then demands a fresh `check(claim(descriptor))`, before extending the
environment/output. Both demands are public common-engine contractions, not
recursive C checking. A finished request yields a local module-result judgement
whose subject is the accumulated native statement list and whose classifier
retains the original input task. This local judgement is not a term/type theorem.
Compilation-stage certificate authority must be excluded from each emitted
native descriptor, so a source-profile result cannot smuggle staging authority
into a native consumer's proof.

The blocking compiler and bounded source client share these rules and the same
publication decoder. The source profile registers its computation rules in the
existing verifier and uses a distinct policy/version; it does not extend pure
definitional conversion with source operations. Owner registration is frozen
while verification handles exist. Pending artifacts retain a governed checkpoint
root with the entire task and intermediate source/native IR. They require the
source profile for inert decoding/advancement; native consumers explicitly reject
unfinished stage controls. A completed artifact strips the staging task and
contains only the native descriptors/expectations/assurances. Validation/work
credits, zero/split/whole boundaries and operational-fault publication behavior
use the existing prefix-admission contract. This stage covers the supported
language fragment; full source grammar and generic runtime Solve remain open.

Source scheduling additionally governs generative binders. A prefix-17 probe
exposed source elaboration's fresh context key becoming free in residual IR.
Rather than merge input keys or disable freshening, a source strategy records
the ordered binder-creation events of committed common contractions. Each
recorded binder must be distinct and absent from all binder occurrences in the
original certificate, including Lambda binders. Requested owner/payload must
match the recorded object's inert codec contract. Replay supplies those exact
fresh identities and must consume the whole saved log at the declared prefix.
Subsequent work extends it. Input declarations/free references are never renamed
or matched by shape. This is explicit generation provenance, not trusted memo
admission or an equality-reflection rule.

Core's identity-allocation hook exposes only fresh binder allocation and a
transaction mark/finish interface. The common step commits events only with
a contraction; nested conversion uses the same boundary. Canonical observation
rolls event position back, since it commits no useful contraction. Allocation
failures likewise cannot advance the log. Schema/freshness/payload validation
belongs to a local profile above Core. Native checkpoints without this strategy
retain their semantics. Future generative semantic declarations need their own
governed creation contract before qualification.

The implemented source profile uses this versioned owner syntax (ordinary
Application/Reference terms, with existing Lambda/#binder/#object transport):

```text
#compilation_statement_v1 kind label flags source_or_native_term annotation
#compilation_entry_v1 row tail
#proof_compile_module_v1 input_rows
#compiled_statement_v1 kind label descriptor classifier
#compiled_module_v1 input_rows
#verification_fresh_v1 creation_events
#fresh_binder_v1 binder_reference tail
#fresh_binders_empty_v1
```

`kind` is `#u64_0/1/2/3` for definition/expectation/assurance/required. `flags`
uses bit 0 for native provenance and bit 1 for dependency-required. An absent
name/annotation/list tail uses `#elaboration_empty_v1`; names use canonical
`#compile_label_v1_IDENTIFIER` metadata and never participate in type identity.
The compiled accumulator is reversed; publication restores original order and
shares R1's exact assurance-pair deduplication. The source registry uses
`#source_compilation_policy #u64_25`, separately from native policy v23. Source
v2 introduced the creation trace; trial v3 added U/F instances, v4 qualified
canonical observations and v5 added chosen returning/quoted families and scoped
U/THUNK/FORCE. V6 added native forward-reduction/rewrite rules and the shared
metadata label codec; v7 added explicit equality consumption and its checking
guards. V8 introduced the shared-planner/program-kind trial; v9 fixes the final
DATA result semantics instead of reusing that trial's LOCAL contract. V10
integrates unbounded natural universe indices and shared scalar payloads; it
requires fresh checking rather than inheriting saved v9 checking progress.
V11 adds native nominal schema formation and rejects saved v10 progress until
explicit fresh checking. The completed v10 qualification remains historical;
it does not qualify these expanded native rules or their residual controls.
V12 adds shared datatype reconstruction and requires fresh checking of decodable
v11 progress. It introduces no datatype pure equation or new logical proof rule.
V13 adds the uniform constructor and typed head rules, the datatype pure owner
and explicit constructor/value planning stages. Saved v12 progress rejects
until explicit fresh checking under this expanded profile. V12's completed
qualification remains scoped to its own source/fixture pin.
V14 adds native uniform induction and the datatype field/IH pure stages, using
the same five-entry pure registry and unchanged 72-symbol source stage catalog.
It requires fresh checking of decodable v13 progress; source block/Match grammar
is not added by these native rules.
V15 adds the generic native-rule join and five induction planning stages,
bringing the inert catalog to 78 symbols in the same eight domains. Three old
datatype joins remain readable but have no activated producer callback. Saved
v14 progress requires explicit fresh checking; no compatibility evaluator is
adopted. The frozen v15 producer is now qualified at its own 143-input pin.
The unqualified V16 trial added five declaration planning stages (83 symbols),
but lost phantom parameters. V17 adds the capture planning stage (84 symbols
in eight domains), a three-operand literal and three native capture rules.
Decodable saved v15 progress requires fresh checking. Retired V16 literals stay
inert and cannot silently reconstruct absent captures. The v15 qualification
does not qualify the expanded v17 rules or source inference recipe.
V18 adds five Match planning stages (89 total in the same eight domains),
paired inert source pattern templates and a shared descriptive branch builder.
The existing induction producer and native rules check the complete lowering.
Saved v17 progress requires fresh checking; no legacy producer is activated.
Decodable older/future profiles reject
unless explicitly reset; unsupported old vocabulary requires its matching snapshot.

**Computed artifacts and native generation (agent decision, 2026-10-19).**
The initial LOCAL-data program design is superseded. IR_LOCAL remains the sort
of checked owner-local judgements, including chosen families, context maps,
boundaries and native rewrite records. IR_DATA describes computed artifacts:

```text
data(result, tag) = #sequent_v1 #data_judgement_v1 #context_empty_v1 result tag
```

This is an owner-level result sort, not a Core constructor, CBPV value judgement,
new universe or termination theorem. A payload may describe open code/context
without establishing context regularity. Both immediate and pending PROGRAM
commits require DATA with empty context. `proof_context_of` and weakening reject
DATA; contextual substitution cannot reindex it as a logical premise. Exact
`proof_claim` preserves the sort; `proof_normalize` leaves data unchanged;
`proof_reduce` requires an actual value/computation. HOTT family/map/boundary
views continue to require LOCAL. An independent proof may be guarded by a
successfully computed data prerequisite through `proof_require`, but its full
certificate still depends on that program and fails native exportability.

The compiler program returns DATA with its reversed compiled rows as result
and `#compiled_module_v1 input_rows` as tag. Its publication decoder restores
statement order only after fresh successful execution. Native automatic
generation uses:

```text
#proof_generate_rewrite_v1 pA pt root_label type_label
data(native_rewrite_sequent, #generated_rewrite_v1)
```

The derivation pipeline consumes freshly checked formation pA and term pt with
the same context and matching value/computation phases. A fixed-conversion guard
checks their classifier/type agreement. The shared expression/action elaborator
plans the canonical action from native descriptors and a checked context, using
an empty source-name environment. It supplies candidate native certificates;
the planner's descriptive output is never an admitted judgement by itself.
Before use, reject program dependencies in the complete witness descriptor and
freshly check its exact native claim. Check its subject against Act(t), then
compose the existing forward reduction, diagonal-instance/conversion equality
proofs and native rewrite record. That record is checked again before wrapping
its displayed result as DATA. The final decoder checks data/tag/record shape;
it does not validate arbitrary supplied envelopes. Solve invokes it only on
the fresh successful result of its bound generation request. Completed output
contains expanded native proofs, without the generating program, action plans
or data envelope. The independent checker needs no executable elaborator.

This is a derived producer over existing native proof rules, not a new equality
axiom or pure computation law. Its supported Pi/lambda/application fragment
includes dependent/ambient cases. Explicit --confirm retains the selected
checked witness and direct native record path; canonical automatic construction
does not erase distinct user-selected correspondences. Unsupported action
generation fails without an assurance. Computation witnesses remain computations;
there is no CF-to-VF promotion or inferred totality. General higher, graded and
effectful preservation obligations remain the main Plan's open work.

`elaboration.c`, its Pi/CBPV/HOTT/action units and `elaborator.c` implement the
one shared planning algorithm. Source compilation adds `compile.c`; native
generation adds `generate.c`, with no module compiler or source-file reload.
The finite `stage_symbols.def` vocabulary has 123 symbols across eight distinct
owner domains in live source v28 (67 at the historical v9 checkpoint below).
Inert registration enables read/write of pending source/native
IR without activating reducers or proof rules. Runtime clients activate only
their required planners. Registered borrowed state must outlive all handles;
teardown destroys elaboration immediately before its runtime. Native/source
freshness uses the existing common creation trace, transactional allocation
hook and prefix validator, not another evaluator or a hidden result cache.

The pre-correction review is pinned separately at
[113 inputs and three focused O2 groups](evidence/2026-10-19-ir-review/verification.json).
It does not qualify this changed data contract. The producer milestone requires
fresh complete O2/SAN/fault qualification at its own source manifest; historical
105-input v7 results retain only their stated scope.
The subsequent [final v9 113-input qualification](evidence/2026-10-19-restart-producer-v9/verification.json)
passes all 31 O2 and ASan/UBSan/leak groups and 27,516 CLI allocation points per
configuration. Actual v8 workspaces reject normal continuation and recheck only
under explicit fresh work; no compatibility alias was added. This qualifies
the stated shared producer/data boundary, not general HOTT coherence or whole
E1-E8. The new isolated natural arithmetic unit is outside the v9 input pin.

`ir-compile --fuel validation work [--fresh] [--imports provider] input output`
creates or resumes a single source workspace. The envelope has one ordinary
checkpoint root, with every program statement and dependency in the task. Extra
workspace roots reject rather than bypass required obligations. Zero/zero
resaves a canonical workspace unchanged. A completed result publishes the native
module; a failed checking request retains its original task and returns 2,
without generating an assurance. Corrupted state or operational failure returns
1 and preserves the existing output. `--fresh` starts from the retained task,
not a file reload or an unverified saved result. Blocking compilation is a
convenience client of the same module rules; its native output matches completed
bounded compilation, including cross-process work partitions.

A residual proof continuation Q -> P is not a closed proof of P. Pending
premises remain demanded explicitly; saved assumptions do not become facts.
Automatic hash-based skipping is deferred. A digest may index candidate evidence
but cannot establish prior validation, context identity or semantic versions.

### Plan

Completion criterion: E1/E4/E6 must provide the type/operand/reduction rules and
their correspondence tests, substitution/reindexing arguments, dependent
transport and required symmetry/lifting behavior. Full metatheoretic coherence,
normalization/canonicity and indexed fibrancy must not be inferred from a finite
dimension test. These remain explicit obligations until established.

References: [Narya observational dimensions](https://narya.readthedocs.io/en/latest/observational.html),
[Narya HOTT](https://narya.readthedocs.io/en/latest/hott.html). The local comparison
checkout is pinned at `7bf7fb88d626b432dcfa1519985a1a604c1b477d`; seven documentation,
implementation and Pi/J example inputs match their committed blobs exactly.
[Reference pins](evidence/2026-10-17-narya-reference/reference.json). Rule-by-rule
comparison and the A Program-specific theoretical integration remain unfinished.

Agent assessment after inspecting those pinned HOTT/Pi inputs: retain Narya's
distinction between universe identifications with transport/lifting structure
and arbitrary binary relations. Its Pi computation examples use value function
types; A Program's Pi codomain is a computation type. Their translation must
therefore specify F/U, quotation and demanded computation explicitly. The
upstream examples and dimension geometry do not discharge those obligations.
In particular, do not obtain an A Program transport rule by simply renaming
Narya's Pi or treating an arbitrary relation as a universe identification.

## 4. Nominal Datatype Schema Foundation

### Subjective (User)

- 2026-10-29 goal continuation, English paraphrase: complete the restoration
  with compilation/type checking and runtime as one IR computation framework;
  develop A Program's local theory consistently, rather than using migration
  shortcuts. Verify the full implementation before the scoped main push.
- 2026-10-25, latest sequencing instruction, English paraphrase: first restore
  practical Acc/QuickSort through the archived supported source/IR scope, then
  add remaining HOTT and e-graph-like rewrite machinery. Ordinary sound typing
  and shared computation remain required; general HOTT is not a prerequisite
  for first running these examples.
- 2026-10-17 conversation, English paraphrase: same-shaped independent
  declarations and their selected correspondences remain distinct. Core stays
  minimal and references local verification owners. Type checking/compilation
  are preceding computations in the same framework as execution.
- The following concrete schema representation/rules are agent decisions within
  the implementation goal, not newly user-approved syntax or scope reductions.

### Objective (Code)

- 2026-10-24, HEAD `35638830` plus the
  [186-input finite-relation qualification](evidence/2026-10-24-datatype-relation/verification.json):
  all 22 focused O2/SAN groups and 9/272/163/124 construction allocation faults
  per configuration pass. Full dependent/code/value/changed indices, exact
  witnesses, original nominal/capture identity, empty schemas, native formation
  and partial IHs are checked. Source ordinary induction computes to the Unit
  constructor, while witness swaps and implicit HOTT coercion reject. Exported
  artifacts use only existing native terms, check with the prior v29 verifier,
  and replay without the construction helper or providers. The Pi pairing
  extraction preserves whole output bytes and cross-build old checkpoints;
  native/source profiles stay v29/v31. This is not a completed HOTT bridge.
- The v10 116-input pin has Pi/CBPV formation, nominal declaration-token codecs,
  typed contexts, fixed conversion and governed verification replay. It has no
  datatype owner. Existing Bool/Nat/Prod/Vec source examples supply reference
  requirements, including `*` recursion, explicit indices and `*k` induction.
- `ir_declaration` creates a fresh opaque seal; schema dependencies must remain
  ordinary terms. Existing compute/verify APIs support pending normalization
  without another evaluator. The completed v10 qualification is historical input
  to the next profile, not proof of these new rules.
- The v11 prototype implements the five native formation rules below.
  Focused tests admit direct recursion, reject a negative thunked function field
  at the same universe, and reject forged saved schema controls before explicit
  fresh reconstruction. Full qualification is recorded separately in the main
  Plan at its frozen source pin. V11 installs no datatype elaboration owner.
- V12 adds shared formation reconstruction from explicit operands.
  Initial C/CLI checks retain nominal seals and ambient parameters, reject
  malformed scopes/bounds/indices/labels, cover 1,568 reconstruction allocation
  failures, and pass the retained closed-domain Act/generated-rewrite probes.
  Its completed 36-group O2/exit-isolated sanitizer qualification is linked in
  the main Plan; it does not qualify the subsequent constructor/head profile.
- V13 implements the uniform constructor/head contract below, including
  source-free native replay and shared dependent application. Its separate
  [130-input qualification](evidence/2026-10-20-restart-constructors/verification.json)
  passes all 38 O2 and exit-isolated sanitizer groups; this does not implement
  induction or varying datatype-field action.
- 2026-10-21: the live descriptive branch-type helper independently checks
  dependent, partial and computation-Pi motives through existing native rules;
  [focused O2/SAN evidence](evidence/2026-10-21-induction-branch-foundation/verification.json)
  includes every one of its 23 builder allocation failures. This separate
  133-input pin adds no native induction rule or pure Match equation.
- The frozen v14 implements the five uniform-induction rules and pure field/IH
  application specified below. Its [138-input qualification](evidence/2026-10-21-restart-native-induction/verification.json)
  passes all 41 O2 and exit-isolated ASan/UBSan/leak groups, including exact-key
  saved replay, residual forgery rejection and complete fault profiles. Live
  v15 adds the shared native-rule join and raw induction reconstruction described
  below; its final changed-tree qualification remains separate. Source block/
  Match grammar, indexed elimination and varying-field HOTT laws remain open.

### Assessment

**Motive-instance formation (agent implementation, 2026-10-28).**
The local datatype verifier admits `proof_data_motive_instance_type_v1` from
three checked premises: a motive formed over the nominal family and its full
index/scrutinee telescope; a fully applied fiber TYPE in the same context; and
a VALUE whose classifier converts to that exact fiber. Typed substitution then
forms the instantiated computation TYPE at the motive's original universe.
This shares the existing induction's context, family and complete-index checks.
It supplies formation only: branch coverage, branch bodies, computation quality
and any Equality witness remain separate obligations. Partial quality and the
selected value are preserved; no Core equation or varying-field law is added.

The source producer uses that evidence instead of reconstructing computations
inside the result TYPE. Metadata can propose the result, but its certificate
retains all three original producers. Native tests compare ordinary formation,
higher universes and indexed fibers, reject changed family/index/context/phase,
and preserve error/blocked results for each producer slot. A still-deferred
context makes schema reuse inapplicable while ordinary checked reconstruction
remains available. The [native68/source70 pin](evidence/2026-10-28-motive-instance-formation/verification.json)
records the exact original helper result and focused O2/SAN evidence; complete
program/proof qualification remains with the active restoration plan.

**Constructor-type formation (agent implementation, 2026-10-29).**
Checked rows at universe `U_m` and signature `Sigma` entail, for each selected
label, a computation-type body `B` at `U_m` under
`Gamma, Self : kind(Sigma, U_m)`. The existing family-code formation rule gives
the owned code `code_kappa` at that same kind in `Gamma`. Typed substitution
therefore derives `Gamma |- B[code_kappa/Self] CTYPE : U_m`.
`proof_data_constructor_type_v1(rows, kappa, label)` records this admissible
formation lemma. It checks the complete rows premise and declaration/label;
lookup and self substitution are shared with constructor introduction. Indexed
signatures, captures, constructor-field quality and the nominal seal remain
explicit; the rule changes no value or Equality equation.

Source construction uses this formed TYPE instead of re-elaborating the schema
body. Constructor introduction retains its two native premises and uses the
common conversion guard to compare that TYPE with the selected substituted
body. A displayed row judgement is conditional data; a false producer rejects
and a blocked producer blocks at fresh admission. Ordinary formation and an
explicit native context-map derivation are comparison controls. Complete
program/theorem qualification remains the active restoration plan's gate.

**Literal family congruence (agent implementation, 2026-10-29).**
For an already checked `Gamma |- value(F, label, fields) : D(G, indices)`,
`proof_data_value_family_v1` can conclude
`Gamma |- value(G, label, fields) : D(G, indices)` only when `F` and `G` have
the same nominal seal and complete definitional family conversion succeeds.
The VALUE premise entails the well-formed classifier; congruence transports
the same constructor layout and dependent field types. This is a typed,
local congruence lemma over existing conversion, not arbitrary subject
replacement by an untyped convertible term. It preserves the precise fields,
context, classifier and result indices; it does not reduce quoted fields or
identify witnesses. A false premise rejects and a blocked premise blocks.
The source adapter uses the lemma between outer constructor reduction and
its exact claim, where family captures may have different reduction states.
The [native76 pin](evidence/2026-10-29-family-capture-congruence/verification.json)
checks the exact prior stopped VALUE judgement and focused O2/SAN controls.
Complete original-source acceptance remains with the active restoration plan.

**Total/pure bind observation (agent design decision, 2026-10-29).**
The native BIND rule requires `Gamma |- M : F(TOTAL, {}, A)` and
`Gamma |- k : Pi(x:A). C(x)`; its classifier is `C(EXTRACT M)`.
When the resulting BIND is observed, native EXTRACT additionally requires
`C(EXTRACT M) = F(TOTAL, {}, B(EXTRACT M))`. The CBPV owner then uses
`EXTRACT(BIND M k) -> EXTRACT(k (EXTRACT M))`. Both sides are values of
`B(EXTRACT M)`. On a closed total/pure M returning a, both reduce to the
observation of `k a`; no observable effect is discarded. The equation extends
definitional conversion for open total/pure observations; it is not a theorem
of the old beta-only presentation. It changes neither ordinary strict BIND
execution nor extraction's native quality requirements. There is no equation
for arbitrary effectful monadic observations, thunk eta or proof irrelevance.
The same owner reduction is used during preceding and runtime computation;
future generalization of BIND typing must preserve this quality contract.
Qualification belongs to the active restoration plan's native77 packet.

**Structural exportability (withdrawn agent candidate, 2026-10-29).**
Native78 uses the shared `ir_term_any` immutable-DAG query for both ordinary
free-occurrence inspection and native exportability. Free-occurrence queries
prune a Lambda binding the selected object. Exportability instead rejects any
reference in the current proof-program operation set. Those named operations
are semantic objects (`ir_language_register` rejects binders), so Lambda cannot
shadow one; a single forbidden-set traversal is equivalent to the preceding
per-operation free-occurrence queries. The set and traversal memo are derived
and discarded on every call. Registry extensions are re-read, allocation
failure remains operational, and no result caches proof validity or establishes
a judgement. Core term kinds, equations, typed rules and final native admission
are unchanged. The whole-task comparison did not establish improvement: the
compiler registers only one proof program, so the old query already scans once.
The trial was withdrawn and its prototype patch and measurements are retained.
The user's later instruction to fix within-run repetition is implemented in
performance build scan79: a derived volatile index stores only completed
structural exportability results for this graph's immutable nodes. It is
invalidated on successful proof-program registration and destroyed with the
verifier. Foreign addresses use per-call scratch and are never retained as
keys. Allocation failure is operational, not a false logical conclusion. No
entry establishes proof validity or crosses artifact I/O; native77/source79
semantic profiles, ordinary occurrence queries and full native admission are
unchanged. Existing verification premise results and residual work already
have IR representations. Persistent structural-analysis progress and replay
reuse remain separate work; P4 owns whole-task qualification of this repair.

**Ordinary source forms (agent implementation, 2026-10-25).**
The native-v41/source-v43 trial lowers `&M` through a CBPV source owner: a
computation is checked and THUNKed, while an existing U-typed value is retained.
A scalar variable is not silently changed into a thunk. Local blocks elaborate
the left statement, derive its value domain, check a continuation in the
extended context, then apply native BIND. Function-valued definitions are
quoted before RETURN; TOTAL/empty returning computations retain their original
computation. The existing bind rule now allows a dependent continuation type
C(x), with result C(EXTRACT M). This uses the checked TOTAL/empty left premise;
partial/effectful extraction is not admitted.

When a synthesized function argument has different CBPV currying boundaries
from its parameter, source application first tries ordinary native application.
On logical failure only, it may build typed lambdas over the parameter's Pi
spine and apply the original checked argument at those inputs. The same source
owners and native rules check this generated term and final call. This is an
explicit IR adapter, not function eta conversion or a classifier equality;
nominal datatype codes and selected witnesses are never merged. Blocking and
operational faults do not select this alternative. The raw native certificate
checker validates the resulting ordinary proof, without source-owner linkage.

**Positive function positions (agent implementation, 2026-10-25).**
The native-v40/source-v42 trial extends ordinary recursive fields by the grammar
`P = Self(indices) | U(C)` and `C = Pi(x:A).C | F TOTAL empty P`.
Every input domain A and every self index is self-free; the existing native
signature/schema rules still check contexts, universe bounds, phases and index
types. This does not admit self in an input domain, double-negative occurrences,
or extraction through partial/effectful returning computations.

`datatype_position.c` traverses this grammar for schema shape checking and the
shared branch/IH/reduction description. For a field value f, it constructs a
leaf observation using ordinary FORCE, fresh-binder application and EXTRACT.
It never evaluates that observation. A motive M yields the pointwise CF
`Pi(fresh inputs). M(leaf indices, leaf observation)` and the branch receives its
U-quoted IH. Constructor induction supplies THUNK of the corresponding typed
lambdas and the existing induction operation on that leaf. Direct positions
retain their previous IH shape. Function binders and dependent input domains
use Core substitution and the common creation trace; no private evaluator or
persistent C continuation is introduced.

This extends ordinary formation/induction and its pure constructor equation;
it adds no HOTT Equality equation or family axiom. The older relation/action
builders still reject unsupported function-recursive positions. Required HOTT
extensions follow the practical Acc/QuickSort milestone per the user's latest
instruction. Focused tests and their current-input pins must qualify this trial;
a build alone does not establish full datatype or QuickSort support.

**Finite relational descriptions (agent implementation decision, 2026-10-24).**
For a fixed checked family `D` with dependent index telescope `Delta`, construct
an ordinary indexed datatype over `Delta*`, then `x:D(left Delta)` and
`y:D(right Delta)`. Each index contributes its left value, right value and
selected witness in order. Constructor fields use the same three-column
pairing operation as Pi action. An ordinary field's witness domain is the
prescribed action of its type at the preceding ordinary columns. A direct
recursive field instead uses the new schema's abstract self code at its full
index triples and two field values. Constructor results use the acted result
indices and the actual original constructor applications on both sides.

Rebinding recursive witnesses makes the description finite without recursively
expanding its own metadata. Original declaration/capture identity remains in
the endpoint family terms, including empty schemas and phantom captures. The
fiber bound stays the original bound and all constructor returns remain
TOTAL/empty. Each resulting signature/schema is separately formed by the
existing native rules. Existing ordinary induction then introduces the quoted
IH only for the recursive witness column, with the original motive's quality.
This is construction of IR data, not a new typing or elimination oracle.

The finite descriptions above are now qualified at the linked 186-input pin.
The construction client is separate from the default inert reader and native
checker; both consume ordinary declarations, signatures and native evidence.
No new intrinsic, logical rule or conversion equation is registered. Original
Pi action now calls the same pairing helper, with byte-identical compiled and
generated artifacts and ordinary resume from the previous v29/v31 checkpoint
in both current O2 and SAN builds. This establishes the tested schedule
compatibility, rather than silently changing a saved strategy's version.

The initial construction rejects ordinary domains/result indices mentioning
preceding recursive field keys; further positivity/dependency cases remain
owner work. It does not identify this nominal relation with HOTT Equality,
infer a mapping between independent declarations, or provide varying-capture
transport/higher coherence. Before an Equality-instance equation is adopted,
derive formation/preservation, canonical reflexivity through original
induction, observation of stored/canonical paths, index-unit coherence and
the action of motives/branches/IHs. The E4/E6 work list retains those tasks.

**Derived relational reflexivity (agent implementation decision, 2026-10-25).**
For the formed finite relation above, construct an ordinary function over all
original indices and `z:D(indices)`, returning a TOTAL/empty computation of
`RelD(indices_left=indices, indices_right=indices, witnesses=Act indices, z,z)`.
Its motive and branches are checked by existing original-family induction.
Each ordinary field contributes `(v,v,Act v)`; a direct recursive field
contributes `(v,v,EXTRACT(FORCE ih))`. The existing branch descriptor supplies
that IH's domain. Extraction requires exactly a quoted TOTAL/empty F result;
a partial user motive cannot satisfy this guard. Reuse the same field/IH
classification and telescope construction as ordinary induction.

Fresh function-index and motive-index binders keep substitution capture-free.
The function's CF universe bound accounts for index domains independently of
the original fiber bound. A high index universe therefore grants no universe
inhabitance to the function's CF classifier. Empty families and fixed phantom
captures still retain their original nominal endpoints.

The construction function is an untrusted term builder. Native checking of its
motive, branches and final certificate establishes its result. Exported proof
functions contain only existing ordinary IR; later consumers need neither this
builder nor a new typing rule. Source use under additional `p:a==a` and
`q:a==a` assumptions must preserve those premises without identifying them.
The [186-input reflexivity qualification](evidence/2026-10-25-relation-reflexivity/verification.json)
passes 26 fresh O2/SAN groups and all 226/2263/2534/1462 construction faults.
Prior native checking and prior source use under p/q pass, with source/provider
deletion and exact cross-build checkpoint recovery. The snapshot changes no
native rule or pure equation. Later live bridge edits are separately
unqualified; this result does not establish an Equality-instance equation.

**Next Equality bridge obligations (agent proposal, 2026-10-25).**
In an eliminator with motive `M(x,y,p)`, replacing canonical `Act x` by a
separately built relational witness does not by itself preserve
`M(x,x,Act x)`. Relational reflexivity proves inhabitance, not definitional
equality of arbitrary witnesses. Before registering observation/conversion
rules, derive the result classifier as well as the term. A candidate canonical
constructor fold toward `Act` and fused original-family elimination may meet
that obligation; ordinary user-motive IHs must retain their quotation, quality
and effects. Indexed changed-result constructors additionally require selected
index-family action: their recursive relation may be heterogeneous even when
the parent result is in one fixed fiber. Homogeneous endpoint matching alone
does not supply that law. These are open derivation obligations, not axioms or
permission to erase chosen witnesses or nominal declarations.

For the existing finite fragment, a broader candidate than the initial uniform
case is to couple three laws: fixed-family type-instance action to `RelD` at
the exact acted index triples; stored constructor-path observation as the
corresponding relational constructor; and canonical elimination fused to
original-family induction. For motive `M` on all relational indices/endpoints
and its witness, the fused original motive is its diagonal substitution
`N(indices,z) = M(diagonal indices,z,z,Act z)`. Its branches supply canonical
field triples and the quoted original IH directly. A canonical relational
constructor fold toward `Act(original constructor)` must make both branch
result classifiers agree, including motives depending on the witness.

This proposal must use one shared index-triple construction for the type and
constructor laws. In particular, recursive children retain their selected
heterogeneous index witnesses even when the parent result fiber is fixed.
Recognizing a derived relation must compare the entire reconstructed canonical
description, including its original endpoint family and seal, rather than
matching a row shape or labels. Native formation, dependent-motive/quality
preservation, canonical overlap joins and source-free replay remain acceptance
gates. No law from this proposal is implemented by the reflexivity helpers.

Exploratory bridge result, 2026-10-25, HEAD `35638830` plus subsequent prototype
edits (unqualified native v30/source v32): canonical Nat and selected recursive
paths compute; witness-dependent Bool and partial motives agree with separately
checked original-family induction after preserving branch order. The indexed
changed-result case remains stuck. Its relation description has raw canonical
alpha=0 but normalized canonical alpha=1, while origin recognition returns 0.
Thus direct raw reconstruction is not a conversion-stable recognition rule.
Canonical relational-value folding shares this gate, adding an overlap
obligation; the trial does not qualify those pure equations.

Superseding agent proposal: represent the canonical relation's schema recipe
by an ordinary semantic reference to its original family, preserving that
reference during normalization. A local native introduction must check the
original code and freshly formed ordinary expansion, including exact signature,
bound and rows, before admitting the recipe schema. Existing datatype formation,
constructors and induction then consume the same descriptive expansion.
Native checking may use the existing incremental conversion guards; pure
callbacks must not run a nested evaluator or trust an asserted origin bit.
This revisits the earlier deferred opaque-recipe alternative because the HOTT
connection has now exposed a normalization-stability problem. The representation
and its native admission rule were then implemented under the following
contract; the main E6 work list and full higher/varying-family requirements
remain unchanged.

**Scoped ordinary relation foundation (agent implementation decision,
2026-10-25).** The same descriptor builder may start from an explicit borrowed
action scope with source family D. Both endpoint families substitute the outer
capture boundary; existing index and constructor fields extend that scope via
the shared HOTT pairing helper. Direct recursive witness fields use the new
relation's self code with the complete acted index triples. No second schema
checker or action evaluator is introduced.

The resulting ordinary family's capture list retains both endpoint codes and
the left/right/selected-witness triples for source binders free in D. This
preserves phantom captures and distinguishes selected R/S even when the rows
are identical. Unrelated source binders add no capture, and normalizing their
unused action scope preserves the same description. Both endpoint declarations
retain the original seal; a different seal remains distinct. The existing
native capture rule must check each retained value, and ordinary indexed
formation must check every domain, signature and row. Constructing this
description asserts no typed boundary or Equality law. It has no canonical
recipe origin and cannot be coerced to the fixed-family Equality bridge.
Typed scoped Equality admission, canonical overlap and uniform higher
coherence remain separate open E6 obligations.

**Checked relational recipes (agent implementation decision, 2026-10-25).**
`data_relation_schemas_v1 D` is an ordinary IR operand that retains D and has
no pure expansion equation. Its descriptive row accessor constructs the finite
expansion above. `proof_data_relation_schemas_v1 code_p rows_p D` has two
premises in the same context. The code premise is TYPE for an empty signature
and VALUE at K(Delta) otherwise; CF universe bounds grant neither judgement.
The ordinary rows premise retains its own checked bound and signature. Existing
incremental conversion guards compare the exact original code/classifier and
the complete ordinary family (bound/signature/rows) with the prescribed
expansion. The result is LOCAL schema evidence for the recipe, with both
certificates retained. Ordinary list extension cannot append to a sealed recipe.

The scoped form is `data_scoped_relation_schemas_v1 T`, where T is the ordinary
HOTT action template over the source family metadata. The native introduction
`proof_data_scoped_relation_schemas_v1 code_p boundary_p rows_p D` retains three
checked premises. The source context of code_p must match boundary_p's protected
source telescope; boundary_p and rows_p share the destination context. The code
phase, exact original code and its K/signature bound use the same guards as the
fixed recipe. The complete ordinary destination family, including captures,
signature, rows and bound, must match the shared expansion of the prescribed
template. No displayed source context, raw boundary or recipe operand supplies
authority. Independent source/target contexts are intentional and remain
connected by the checked boundary certificate.

The template uses the existing HOTT decoder and canonical-unit computation.
Structural weakening erases a source binder absent from the complete body;
explicit captured values are body occurrences. The same capture-free Core beta
removes canonical and unused administrative entries, preserving every used
selected witness and the order of the retained boundaries. When T becomes
unary Act D, the scoped recipe contracts to `data_relation_schemas_v1 D`.
Native typed context substitution followed by subject reduction checks this
specialization, including indexed codes. This establishes schema formation
and its unit overlap; it adds no scoped datatype Equality-instance equation,
transport field or higher coherence axiom. Native/source profiles v38/v40
retire both the earlier v36/v38 schedules and the intermediate v37/v39 trial.
The latter trial's reconstruction could erase a bare phantom recipe into
ordinary rows. The shared source/native reconstruction owner now delegates
the recipe's LOCAL schema judgement to ordinary fact lookup/owner dispatch.
Checked code or schema producers preserve the exact recipe; missing/forged
evidence rejects instead of changing the requested nominal subject.

The family/code rules retain that recipe and its checked metadata. Canonical
origin recognition then reads D and checks its declaration seal; it does not
infer provenance from row labels or raw reconstruction. This recognition is
conditional on native formation: raw forged recipe data has no authority.
A family deliberately using the recipe with another declaration remains an
independently formed nominal family and receives no canonical origin.

The coupled instance/constructor/fold/elimination equations above now use this
origin. The all-canonical constructor fold makes the original constructor
branch result agree with `M(diagonal indices,z,z,Act z)`. Fused branches pass
the user motive's quoted IH unchanged; only the separate TOTAL relational
reflexivity construction extracts its IH. Input branch order is preserved.
Selected noncanonical R/S and p/q remain distinct, with complete index triples.
Independent witness-dependent and partial-motive comparisons, the changed-result
trial, malformed recipes and normalization/folding overlaps are recorded in
the implementation evidence; full preservation/bridge qualification remains
open until the broader indexed, replay and all-case regressions pass.

Conditional preservation in this finite fragment follows the checked row
telescope. The instance equation supplies its exact acted index triples and
original endpoints. A fully applied typed constructor path supplies the same
three arguments per field, so the corresponding checked relational constructor
has the same result classifier. With all triples `(v,v,Act v)`, canonical scoped
action reduces each result-index witness to its diagonal; the relational value
and `Act(original constructor)` therefore have the same fiber. Substituting this
fold into an arbitrary checked motive gives the diagonal motive above, including
its witness argument. A recursive original IH then has exactly the relational
branch's motive instance at `(v,v,Act v)`. Passing that quotation unchanged
preserves its quality/effects. This is a local argument conditional on existing
component action, substitution and induction preservation; it does not prove
global regularity, normalization or higher coherence.

Computed recipe rows/signatures and branch types normalize through explicit
common-engine work before source formation. Generated field/IH annotations use
the formed branch type; field-only motive-inference templates use the checked
constructor classifier. Authored motives and branch bodies are checked before
their computation can erase invalid arguments. Source/native producers share
the same native premise join. At the native-v34/source-v36 pin, nine O2/SAN
groups pass; this is not a full bridge or replacement qualification.

**Conditional producer results (agent implementation decision, 2026-10-25).**
Native-v35/source-v37 local joins use the registered native rule callback on
proposed premise sequents. For premise descriptor `(C_i,S_i)`, the emitted
certificate contains `proof_claim(C_i,S_i)`; it never treats S_i as authority.
The same callback's guards and the existing native normalization rule produce
the proposed result in ordinary pending IR. No new typing rule or independent
rule implementation is added. Opaque proof requests without such a descriptor
still run the native checker. A completed local descriptor is data: even a
false proposal may be passed to another locally applicable rule.

Authority remains at independent claim verification. Compiler `synth/admit`
checks the whole certificate before binding a statement into the environment
or emitting `:::`; the generator's existing gates do the same. Fresh native
checking must establish every retained C_i and its exact S_i, then the root
claim. Therefore a fabricated premise, even when wrapped by valid later rules,
cannot become a confirmed fact. Program-export checks and governed prefix
replay remain unchanged. This supersedes repeated whole-premise verification
at each producer micro-join, without adding a private validity cache. Full
O2/SAN qualification is required separately from the conditional argument.

**Dependent index-code telescope (agent implementation decision, 2026-10-23).**
A signature entry records a value-type domain A, its checked universe bound,
and a Core Lambda for the remaining signature. For fiber bound U_j define
K(empty)=U_j and K(A::S)=U(Pi i:A . F(TOTAL,empty,K(S))). Its universe bound is
the maximum of the checked domain bounds and U_(j+1). Extension checks A in
Gamma and the tail in Gamma,i:A; kind projection follows existing Pi/F/U
formation closure. Index application uses those existing native rules and
extracts an F TOTAL result at each step. A partial code still has a U/Pi
classifier, not universe inhabitance. Only a fully applied code can have
classifier U_j. No CF bound grants a value witness or totality. The v21
foundation rejected nonempty schema/list signatures; v22 supersedes that guard
with the signature-preserving indexed introduction contract below. Indexed
elimination and path elimination remain unfinished.

**Indexed family introduction (agent implementation contract, 2026-10-23).**
Schema collections retain their checked signature. Self has the value-code
kind K, so a fiber occurrence is a fully applied sequence of existing
FORCE/application/EXTRACT steps. Positive recursive occurrences and the final
TOTAL/empty result must have this form; additional self occurrences hidden in
index terms reject. A checked schema collection and nominal declaration key
introduce one value family code at K. Its operational expansion returns a
thunked typed Lambda for each remaining index and the actual fiber type at
the end. Existing Pi/F/U rules check every index; the shape of a stored vector
does not establish its validity. Value vectors retain the existing empty-index
sentinel and use the common argument-push representation. Constructor building
retains a Lambda protecting its schema self, substitutes ordinary fields, and
reads the final indices before replacing self by the actual family code. No
type evaluator, guessed declaration identification or CF-bound promotion is
introduced. Indexed action/elimination remain unqualified pending their rules.
Focused qualification at HEAD `35638830` plus the
[162-input native-v22/source-v23 pin](evidence/2026-10-23-indexed-introduction/verification.json)
passes thirteen O2/exit-isolated ASan/UBSan/leak groups, including dependent raw
reconstruction, wrong-index/seal/bound rejection, source-free exact split replay,
checked fiber import and actual prior-policy fresh reconstruction. This does
not complete indexed syntax/elimination/action or compiler-wide Equality use.

The shared expression producer reconstructs the signature by freshly checking
each domain and its stored bound, extends the native context for its tail, and
uses the same native self-code kind for schema checking. Applied codes use the
existing Pi/F/U application producer. Imported fibers have no separate trust
path. Five additional inert stages retain this work in the existing datatype
domain; they are not certificate authority. Source indexed declaration syntax
and indexed motive/IH/Act laws remain open.

**Canonical constructor action (agent derivation, 2026-10-22).** For native
evidence `Gamma |- c : C` of an actual declared constructor and independently
checked `Gamma |- C : CF`, the datatype owner may derive
`Gamma |- Act c : Act C c c` as a computation judgement. The constructor schema
has an ordinary dependent Pi prefix and a TOTAL/empty returning D base. Each
Pi action takes the two field values and their prescribed selected witness;
the base returns an equality constructor containing the original family/label
and all ordered field triples. These are the introduction rules of the fixed
datatype's canonical relation, not a claim about arbitrary binary relations or
arbitrary computations. Existing Pi/CBPV action equations provide the whole
dependent telescope. The universe bound of CF grants no VF inhabitance and
no totality upgrade. Scoped action is initially qualified only when the family
is independent of the selected ambient source binders. Native checking of a
stored equality constructor reconstructs the same constructor action, applies
all triples with the ordinary Pi checker and extracts the TOTAL result. A
datatype-owned introduction checks that exact application syntax and fixed
conversion to the stored node. Its fields were independently checked by the
application premise; this admits typed reducible fields without allowing
arbitrary beta expansion. The node's shape alone is inert. Existing constructor
head steps lift under the protected action telescope through the same local
datatype reducer; no second evaluator is added. No rule matches a different
family by schema/label, collapses field witnesses, reflects equality into
conversion or qualifies action on these equality proofs. Varying captured
families, explicit correspondences and induction/higher action remain required.

**Derived returning-family candidates (agent implementation, 2026-10-22).**
After constant and constructor-preimage candidates fail, independently check
each branch with its ordinary fields and without IH assumptions. Even a
recursive field has its checked D type; use of its IH slot rejects this probe.
For a returning classifier `Pi fields . F(q,e,A)`, reconstruct and independently
check the function `lambda fields . A`. Require a checked result
`Pi fields . F(TOTAL,empty,U_j)`, with the same j and original q/e across rows.
This is actual type-code evidence; a computation-type universe bound alone
cannot provide it. Reuse existing native induction at constant motive
`lambda z . F(TOTAL,empty,U_j)` to select the payload type code. Extract that
total computation and propose `lambda z . F(q,e,selected(z))` as the original
match's motive. The original motive and all original branches then undergo
the same native induction checking as an explicit motive. Ordinary field
order, dependent domains and unused IH binders come from one shared branch
description. No type-case axiom, effect upgrade, equality reflection or
shape-based correspondence is introduced. This supports inferred Nat/Bool
results and dependent Pack unpacking; general computational motives, indexed
refinement and IH-dependent result inference remain required.

The first owner stage forms uniform schemas. The family representation retains
an explicit index-signature operand for indexed rules; initially only its empty
signature is admitted. Proposed inert shapes are ordinary applications:

```text
data_family_v1 seal U_i indices schemas
data_type_v1 family index_values
data_indices_empty_v1
data_schemas_empty_v1
data_schemas_push_v1 row tail
data_schema_row_v1 constructor_label (lambda self C)
```

The authoritative family term includes the nominal seal, bound, signature and
schemas. Reusing a seal alone does not replace a schema or identify different
family descriptions. Source declaration occurrences will allocate independent
seals; aliases retain the same term. Labels select constructors within that
family and do not establish correspondences across declarations. No mutable
definition registry or opaque payload hides schemas/parameters. All dependencies
on an ambient context are ordinary operands and survive Core substitution.

**Source declaration allocation proposal (agent, 2026-10-21; the v16
schema-only parameter assumption is superseded by the capture correction
below).** Allocate one inert declaration key for each lexical
`@{...}` occurrence when reading its source module, just as lexical lambda
binders receive input keys. A declaration beneath a lambda retains that key;
beta substitutes captured parameters in its ordinary family/schema operands
and does not allocate another key. Two textual occurrences remain independent
although their bodies match. Aliases, repeated application of one definition
and save/load of one artifact retain the selected occurrence; separate source
readings or separately supplied object records grant no global cross-module
identity by spelling, payload or hash. Preserve explicit correspondence terms.

This proposal follows the current pure Core substitution model; dynamic fresh
allocation on each beta contraction would require its own semantic operation
and governed effect/replay contract. No such operation is inferred from the
user's datatype examples. Parsing the occurrence key makes it an explicit input
to later compilation; readers still execute no type checker or reduction.
Retain it in source workspaces as an ordinary codec-backed reference, so fresh
compilation from retained input reuses it rather than rediscovering a declaration
from structural similarity. This does not settle omitted-universe inference.
Do not hardcode U0, scan raw universe literals as if they were inferred bounds,
or treat the self universe's classifier U(i+1) as the family's U(i). The bound
must be justified through the existing local Pi/CBPV formation machinery and
fresh native schema checking; an adequate shared inference recipe remains open.

Before qualifying this source contract, check two same-shaped occurrences under one
lambda, alias/repeated application of one occurrence, parameter substitution,
source-free zero/split/fresh replay, independent provider records and both
explicit constructor mappings. The accepted source implementation keys its
initial declaration job by source scope and syntax (`synthesis_schema.c` at
HEAD 35638830 plus preserved local edits); this observation alone does not prove
that the proposed lexical contract reproduces all old allocation behavior.

**Nominal captures supersede schema-only parameterization (agent correction,
2026-10-21).** Fresh controls from a rebuilt archived compiler accept Box Nat
against Box Nat and reject Box Nat against Box Bool for
`Box := \A:@ => @{box:*;}`. The v16 prototype incorrectly accepts both.
The preceding lexical-key proposal and v16 first implementation therefore do
not qualify preservation of parameterized declarations. A lambda-bound value
may be a phantom nominal parameter even when absent from constructor fields.

The corrected source form must retain a lexical key, an ordered vector of
captured source values and raw schemas as ordinary operands. In particular the
elaborated body of Box contains A in that capture vector; beta is ordinary Core
substitution and cannot erase it. Equal instantiations retain identity, while
different unused arguments remain distinct. No fresh semantic token per beta,
field-label correspondence or proof irrelevance is assumed. Internal schema
self keys are not independently chosen source parameters; general nested/
recursive capture and positivity obligations remain explicit E6 work.

Use a native local judgement for a checked heterogeneous capture vector in
Gamma. Its empty rule consumes a checked Gamma; its push rule consumes a
checked value and checked tail in exactly Gamma. Formation grants no universe
witness or HOTT relation. A native captured-schema rule consumes checked rows
and that vector in the same Gamma, retaining the rows' checked bound/signature.
Store nonempty captures in a visible captured-schema wrapper in the existing
family description; an empty capture vector preserves the unparameterized
representation. A lexical seal alone never authorizes replacing schemas.
Constructor lookup, induction coverage and reconstruction must unwrap rows
through one descriptive accessor while keeping captures in family identity.
Never accept raw vector data or a displayed sequent instead of native premises.

The corrected source ABI/profile must keep captures during parsing and saved
work; the unaccepted v16 form that omitted them cannot silently acquire them
by guessing at reload. Keep its vocabulary inert for inspection/recovery with
its matched source snapshot. No compatibility evaluator or hash trust is
introduced. Qualify the phantom positive/negative controls, source/provider-
free replay, capture substitution/scope/phase negatives and independent native
checking before completing the declaration milestone. This supersedes the
schema-only parameter assumption below, not the user's original requirements.

**Typed capture ABI (agent implementation decision, 2026-10-21).**
V17 implemented `data_declaration_v2 seal raw_captures raw_schemas`. V24
supersedes that source recipe with the four-operand declaration described below;
the checked native capture representation/rules remain unchanged. The parser
records the ordered lexical locals before parsing constructor rows, including
unused/shadowed parameters, but excluding the internal schema-self key.
`data_captures_empty_v1`, `data_captures_push_v1 value tail` and
`data_captured_schemas_v1 captures rows` are ordinary descriptive operands.
`elaboration_declaration_captures_v1 context environment raw_captures` infers
each value through the shared source phase adaptations and generic native-rule
join; value types require TypeValue evidence, and computational formation alone
is never a value witness. No private closure table or new Core kind is added.

`proof_data_captures_empty_v1` has arity/premises 1/1 (checked context);
`proof_data_captures_push_v1` has 2/2 (strict VALUE and LOCAL capture tail in
exactly one context); `proof_data_capture_v1` has 2/2 (checked plain schemas and
checked LOCAL captures in one context). The owner-local classifier is
`data_captures_class_v1`. Wrapping retains the checked schema bound/signature.
Double wrapping and pushing a schema row into a wrapped list reject. Empty
captures preserve plain schemas; nonempty captures remain ordinary family
operands under checked context-map substitution, constructors and induction.
V17 qualification is complete at its frozen 147-input/42-fixture pin: all
45 O2/exit-isolated sanitizer groups and 162,865 CLI faults per configuration
pass. This does not qualify the expanded v18 source producer or full E1-E8.

**Unified source declarations (agent implementation decision, 2026-10-23).**
Source v24 uses `data_declaration_v3 seal raw_captures index_template rows` for
both uniform and indexed declarations. An empty template is `indices_empty`;
each source index is an ordinary Pi/Lambda domain template, not CF formation
evidence. The shared signature producer freshly checks its domains and builds
native signature extension proofs. The existing `@\n:A => @\m:B n => {...}`
syntax scopes those binders over the rows. A constructor generalizes only free
index binders; reverse traversal includes dependencies of later used domains.
Exact binder objects preserve shadowing. Lexical captures exclude these indices
and schema self, while retaining every enclosing parameter, including phantoms.

The uniform/indexed bound algorithm is one common-driver recipe. Start with
candidate U0, construct its checked signature and native self-code kind, and
infer each full schema body using the shared body producer. Raise the candidate
to an observed checked body bound and restart all rows when needed. At the
stable bound, native schema checking establishes positivity, exact self/result
indices, phase and totality. Native collection/capture/code rules establish the
published family. A candidate or a retry is never an assurance. Body contexts
contain actual recursive fields, superseding v17's projected field scanner.
This is sound relative to those native rules; it is not a completeness argument
for general universe constraints that prevent initial synthesis.

Namespace projection follows checked declared-code applications or canonical
THUNK/Lambda/RETURN spines only when the selected family and its captures are
independent of the unapplied binders. Otherwise ordinary head computation must
expose an actual family type. This grants constructor selection, not a proof of
any requested result fiber. Ordinary native application still checks every
supplied argument and resulting index. Omitted-argument recovery remains open.
Generic Act of a checked family code can already use existing Pi/CBPV rules;
this does not supply indexed constructor/field or induction action laws.

At HEAD `35638830` plus the
[163-input native-v22/source-v24 pin](evidence/2026-10-23-source-indexed-declarations/verification.json),
all thirteen focused O2/exit-isolated sanitizer groups pass, including the four
existing level-3 examples, wrong-fiber/seal/scope controls, exact source-free
replay/imports and explicit old-format recovery. Unchanged native v22 ordinary
continuation equals the preceding whole result byte for byte. A supplementary
O2/sanitized native control accepts an ordinary field depending on a preceding
recursive value; the old projected bound scanner rejects it. Implicit argument
recovery has a retained required failing control, so this does not close E6.

Six new inert stages replace the v17 scanner's active controls. Native policy
v22, Core kinds and pure equations remain unchanged; source policy v24 retires
v23. V1/v2 literal forms remain inert. An old pending declaration containing
v2 needs its matching frozen source compiler to finish native lowering before
current native checking/re-admission. Explicit fresh checking of a current
decodable recipe grants no semantics to retired literals. Indexed elimination,
implicit arguments and the complete replacement remain required.

**Checked Pi prefix recovery (agent implementation decision, 2026-10-23).**
Native v23/source v25 add one application producer for constructors, aliases
and ordinary functions. Try the complete explicit application first. If that
fails logically, retain the supplied argument spine, infer its arguments
independently and try the smallest inserted prefix. A locally accepted explicit
argument cannot prevent retrying a shorter head prefix when a later argument
rejects. V24 generalized free declaration indices before ordinary fields, so
this prefix rule covers their omitted arguments without a constructor-specific
type checker. `::` remains a subsequent independent check.

Each inserted binder is an untrusted proposal hole. Substitute supplied values
into later domain templates and compare them to checked argument classifiers.
Normalization runs through the common fixed conversion driver. The structural
matcher preserves exact free/nominal keys and alpha binding, checks repeated
solutions and rejects cyclic or escaping assignments. It reuses Core alpha and
capture-free substitution above the three-constructor Core. Matching grants no
typing, injectivity, equality reflection or chosen correspondence.

Infer every proposed value in the original context. Existing native Pi
application checks the complete explicit spine, including dependent domains,
universe levels and argument order. Pi/CBPV share one callable phase view and
native FORCE/TOTAL-EXTRACT steps; partial computations cannot be strengthened.
Completed output contains only ordinary native evidence and explicit arguments.
Pending heads, arguments, holes, constraints and substitutions use existing
argument cells as inert sequences under ten Pi-owned stages. No private solver
cache or second evaluator is serialized. Failed proposals may try the next
prefix; blocked/operational failures must propagate through the existing common
attempt mechanism. Unresolved holes require explicit arguments; general higher
order inference is not supplied by first-order structural matching.

Relative preservation: start with the independently checked function and
supplied values in Gamma. For each inferred prefix value, fresh native evidence
establishes its exact dependent domain before the existing Pi application rule
substitutes it into the remainder. Repeat for supplied values, using native
CBPV phase steps where required. Thus the final certificate establishes the
explicit application independently of the matcher's proposal algorithm. A
wrong proposal cannot become an assurance merely by matching a type template.

At HEAD `35638830` plus the
[170-input native-v23/source-v25 pin](evidence/2026-10-23-prefix-recovery/verification.json),
all sixteen focused O2/exit-isolated sanitizer groups pass. The previously
required implicit Vec example, dependent/scoped/first-class functions, exact
saved replay and deleted-provider use pass. Conflicting/escaping holes, wrong
nominal keys/universes and post-check-driven guesses reject. All 24 matcher and
2,199 application-driver allocation failures remain faults per configuration.
An additional O2/SAN Act example infers endpoints from the selected p with q
unused; its expected equality and native certificate check. New completed
certificates also check with the preceding native-v22 checker. These results
leave indexed elimination/action and compiler-wide Equality dependencies open.

`elaborate_application_v2` supersedes v1, which remains inert. The changed work
schedule requires native v23/source v25 fresh reconstruction of old requests;
no native logical rule or pure equation is added. The v3 declaration recipe
remains current. Indexed elimination/constructor action, compiler-wide Equality
dependencies and the complete replacement remain required.

**Indexed induction (agent implementation decision, 2026-10-23; selected
fragment qualified).** Retain the complete checked index signature S. A
motive frame checks `Gamma, indices:S, z:D(indices) |- M ctype U_k`, then
abstracts M over the actual index keys followed by z using ordinary Core
Lambdas. Check the newly added context domains against S and D through fixed
conversion, with the remaining base context exactly Gamma. Do not normalize
unrelated domains in Gamma merely to recognize this suffix.

For each declared constructor, the same branch description substitutes ordinary
fields into its protected self/schema cursor. A positive recursive field
`d:D(js)` supplies a value IH at `U(M(js,d))`; its grade/effects are unchanged.
The branch returns `M(ks,c(fields))` at that constructor's actual result indices
ks. Runtime induction quotes the same induction operation on each recursive
subvalue, then uses existing Pi/beta and FORCE/THUNK computation. Fields remain
available, and an unused IH does not force its subvalue. No second evaluator or
index erasure is introduced.

`proof_data_induction_v2` receives checked motive, complete branch collection,
fiber VT, scrutinee VALUE and result CF, all in Gamma. Require the exact nominal
family and full signature arity, the scrutinee at that fiber, and result
conversion to the instantiated motive. The four-premise uniform rule remains
the admissible zero-index case: its checked motive already entails D formation.
It delegates to the same validation, while the shared producer emits v2 for
both uniform and indexed data. This adds one native rule, with no new Core kind
or pure owner.

Source `@(i1 i2 ... z => M)` binds the full motive telescope. Source paired
field/IH templates are annotated after native motive checking by the same
producer used for raw IR. Omitted leading pattern fields are allowed only when
they occur in recursive/result indices; they remain ordinary anonymous checked
branch parameters. This neither refines ambient index variables nor solves
non-injective index equations or impossible-branch coverage.

Declared-code/fiber evidence is retained in ordinary source bindings. Indexed
fibers and prefixes apply the same declared code through existing Pi/F/U rules.
Source binding lookup uses shared Core alpha comparison, so freshening bound
schema keys does not discard reusable evidence; free and nominal references
must still agree exactly. A hit still imports native evidence by weakening.
This structural reuse is separate from inhabited Equality/Act dependencies and
grants no equality reflection or trusted truth memo. Native v24/source v26
retire the preceding pending-work schedules. At the
[172-input pin](evidence/2026-10-23-indexed-elimination/verification.json), all
nineteen focused O2/exit-isolated sanitizer groups pass, including Vec length/
copy, multiple/dependent index domains, changed result indices, strict native
negatives and exact source-free replay. Indexed type/template builders pass
77/84 injected faults per configuration. Actual prior-policy rejection/fresh
reconstruction and the existing Equality/Act/transport chain pass. Indexed
constructor/induction action, ambient refinement, full compiler-wide Equality
use and complete current-profile qualification remain open.

**Uniform source Match (agent implementation decision, 2026-10-21).**
V18 reads `v @(z => M) @label fields => body ...`, with an optional motive,
as `data_match_v1 v motive branches`; `data_match_infer_v1` marks omission.
Rows/lists reuse the descriptive branch vocabulary. Each source field has a
paired raw field/IH Lambda template. Parsing `*k` emits FORCE of the paired IH
key, while ordinary `k` denotes the field. Internal IH slots are derived by
induction, not independent source parameters; declaration capture vectors
retain lexical fields/outer parameters. Actual IH use in a schema remains an
ordinary term dependency. No source marker authorizes type evidence.

One transient descriptive branch builder supplies both native Pi telescopes
and typed source Lambdas, substituting template keys with the same Core
operation. It recognizes only the checked direct-self recursive fragment.
A recursive field supplies U(M(field)); a nonrecursive field removes its unused
IH slot and rejects an actual reference to that slot. No independent branch
checker or normalization loop is introduced.

The scrutinee and its classifier are inferred and checked in the current
context. An explicit motive is checked in the context extended by a fresh
scrutinee. Value-type motives use F TOTAL empty; computation-type motives retain
their own phase/quality. This is ordinary formation rechecked by the existing
native induction pipeline, not promotion from a CF bound to a value witness.
For omission, annotate a nonrecursive branch, infer its computation classifier,
and strip only its pattern-field telescope. Re-infer the result type in the
original context: escaped pattern keys fail. Only that independently formed
computation type becomes a constant candidate. Every branch and exact coverage
is subsequently checked against it by existing native induction rules. No IH
constraint or authored :: supplies expected-type feedback. Conflicting base
classifiers cannot be silently discarded.

Relative preservation argument: fix an independently checked uniform family
D in Gamma and a native checked motive M. The common branch description
substitutes preceding fields by exact binder objects, then annotates each
source field with its checked domain. A direct-self field alone inserts
U(M(field)). Common simultaneous substitution maps both source field and IH
keys to those generated binders; deleting an unused nonrecursive IH slot
cannot discard a source dependency because free occurrence rejects its use.
Existing Pi/CBPV checking establishes each resulting branch classifier, and
native branch conversion establishes the prescribed M(constructor(fields)).
Exact native coverage checks all constructor labels, including branches that
were not consulted for the candidate. For an observed constructor, the common
induction field driver supplies fields and THUNK(recursive induction) in this
same interleaved order. Pi beta and FORCE/THUNK give the translated source
branch and its recursive observations, without forcing an unused IH. Neutral
scrutinees retain the residual induction term. This is a conservative macro
argument relative to the existing native rules, not a soundness/completeness
claim for the unfinished full HOTT/effect language or omitted-motive inference.

All pending Match state uses five ordinary stages in the existing datatype
source domain; the lowered term is `data_induction_v1` with typed branches.
Compilation and native expression reconstruction use the same producer, and
completed artifacts contain no Match/source templates. The source reader can
retain them inertly. Full E6 still requires general dependent/indexed inference,
function-valued recursive fields and their preservation/Act contracts. The
initial omission strategy is a candidate algorithm, not proof that rejected
inference requests are uninhabited. Qualification is separate from implementation.

**Candidate-search contract (agent proposal and implementation progress,
2026-10-22).**
V18's constant candidate is incomplete: a fresh archived control accepts Bool
branches returning Nat/Bool without an explicit motive. An explicit typed
Carrier motive already works in v18, so the missing feature is inferred motive
construction, not permission to weaken native branch checking. Try an existing
constant candidate first, then scoped preimages and derived returning families.
All candidates must pass the same whole native induction check. User-authored
:: statements remain subsequent independent checks, not candidate constraints.

An alternative is ordinary IR containing its primary task and fallback. The
common driver may contract it to fallback only after a logical invalid-work
result in its demanded primary task. Neutral/blocking work and exhausted fuel
retain the first task. Operational faults, including any failed allocation in
an enclosing scope, propagate without fallback or publication. The recovery
itself is one public contraction; surrounding contexts and creation events use
the common reconstruction/replay machinery. This is untrusted planning control,
not a new native proof rule or a runtime effect/handler implementation.

For a branch classifier C in Gamma,fields and constructor value q, structural
abstraction proposes Lambda z.C' with C'[q/z] alpha-equal to C. A binder shadowing
any free pattern key blocks matching below it; the new binder is fresh. This
operation knows no datatype/type facts. Fresh native formation in Gamma,z:D,
checked substitution back to the branch and the checks of every other branch
are still required. It neither solves field projections by name nor invents a
correspondence between same-shaped declarations. Keep the constant alternative
first to avoid generalizing an independently selected nominal result type.

The first v19 implementation adds `elaborate_attempt_v1 primary fallback` to
the existing elaboration domain. Its data result grants no authority. Match's
`elaboration_match_candidate_v2` retains checked scrutinee/type descriptors and
the selected constructor label so its pattern uses the independently inferred
field telescope. The old candidate-v1 spelling remains inert. Core's
`ir_abstract_term` creates the fresh Lambda structurally; native checking of the
complete proposed motive/branches remains the acceptance gate. The returning
family strategy below is still a proposal, not implemented behavior.

The native-v43/source-v45 candidate extends the same structural preimage to
constructor result indices. The shared branch description supplies its index
vector, substituted with the independently inferred branch's field keys.
Abstract the constructor value, then the index patterns in reverse telescope
order so a later dependent pattern is considered before an earlier subpattern.
The induction's exact nominal family is held fixed during this abstraction;
an incidental constant in its constructor schema must not become a variable
fiber index. Ordinary Core abstraction and substitution implement both the
generalization and that protection, without a separate semantic term walker.
The candidate is still freshly checked as a complete motive and against every
branch. Repeated or ambiguous patterns grant no equality authority, and escaped
field keys reject. Constant candidates remain first. This supports inferred
Vec/dependent-index copies and partition's varying result; ambient refinement
and impossible-branch inference remain separate obligations.

**Constructor-index type-code candidate (agent implementation, 2026-10-27;
native-v45/source-v47 trial).**
For one index over a uniform datatype I, a checked field-only branch can propose
an ordinary type-code function on I. Normalize both its declared result-index
pattern and the actual scrutinee's index using existing conversion work. Require
constructor values from the exact declaration seal of I with the same selector.
The pattern arguments must be distinct, ordered prefix fields of the checked
branch telescope; its TOTAL/empty result payload must not reference any remaining
field. These are candidate-production restrictions, not extra typing axioms.

Build `code : (i:I) -> F TOTAL empty U_j` by ordinary induction on I: the
selected constructor returns the checked branch payload with its prefix fields
bound, and other constructors return `U((z:I) -> F TOTAL empty I)`. A quoted
identity function inhabits this default type; no distinguished Nat/Unit or new
logical constant is needed. The index domain's checked bound supplies the
proposed U_j, and native code-function formation checks that every payload has
that bound. No universe lifting is assumed.

The outer motive is the ordinary IR expression
`lambda i self. F TOTAL empty (EXTRACT(code i))`. Keep authored branches and
their evidence. Supply a missing branch's typed identity default only if its
normalized declared index has a different constructor selector in the same I
declaration. Unknown, overlapping or foreign index patterns reject this
candidate. The native induction checker still requires complete coverage and
checks every branch against the proposed motive. Defaults are total branches
in that motive's ordinary type family, not proofs that arbitrary types are
inhabited or permission to omit reachable cases.

The shared native/source constructor description supplies the field telescope
and result indices. Four ordinary datatype-owner stages retain pending branch
checking, index normalization, missing-row checks and code-function checking.
They use the common driver and replay protocol; no persistent C continuation,
index interpreter, Equality reflection or erased witness is introduced.
Authored `::` remains a later post-check. The focused All head/tail examples
exercise this candidate without supplying an explicit motive or nil branch.
Generalized ambient contexts, dependent/multiple indices and IH-dependent
inference remain open; this trial is not full archived-source parity.

**Dependent telescope extension (agent implementation trial, 2026-10-27;
native-v46/source-v48).**
The same producer can inspect the last index of a nonempty dependent telescope
`Delta, xs:I(Delta)`. The already formed D signature supplies the index domains
and their proposed bounds; existing pure conversion normalizes the last domain
and declared/actual index values. Descriptive metadata does not itself admit
formation or any candidate. Independently check the generated code function
`lambda Delta. lambda xs:I(Delta). match xs ...`, with its inner motive lifted
over I's own index telescope through the common datatype operation. Every
field payload must still have the checked common code bound, and all branch
field matching and non-escape restrictions remain in force.

Close the default identity over Delta as well as its final argument:
`THUNK(lambda Delta. lambda z:I(Delta). RETURN z)`, of value type
`U(Pi Delta. Pi z:I(Delta). F TOTAL empty I(Delta))`. It is independent of the
outer branch's index keys. The code's other cases return this whole closed
type; missing outer cases return the same quoted identity. If the preceding
domains make its bound exceed the proposed code universe, native formation
rejects this candidate. No silent cumulativity or universal inhabitance rule is
introduced. The outer motive applies the checked code function to its complete
index telescope, then extracts its TOTAL/empty result. Missing branches still
require a known disjoint constructor at the last index, followed by complete
native branch checking; earlier index constraints cannot justify omission.

This extends the existing producer and Pi-parameter representation rather than
adding a separate indexed evaluator. Original All/SizedAll head and tail
functions now have independent native checks, distinct actual-result controls
and exact source-free replay in O2 and ASan/UBSan/leak configurations; see the
[v46/v48 pin](evidence/2026-10-27-dependent-indexed-projection/verification.json).
Arbitrary ambient refinement, inaccessible empty fibers
without a checked expected result and IH-dependent inference remain open.

**Owner-local result hints (agent implementation trial, 2026-10-27;
native-v47/source-v49).**
Recursive IH use can prevent complete branch synthesis before a motive exists.
A result hint supplies independently formed CF syntax, not a judgement that the
authored term inhabits that CF. The ordinary source producer first tries complete
synthesis and then asks the existing semantic owner for a hint. For a checked
callee with classifier `Pi x:A.C`, the Pi owner may propose C only when x is
structurally absent, and must freshly form C in the original context. It does
not assume that the skipped argument has type A or evaluate that argument.
For example, a hint for a wrongly applied Nat successor can form F Nat, but the
complete original application must still reject during native branch admission.

A checked typed Lambda probe returning U0 provides its exact native domain and
body context. The shared native proof traversal selects the corresponding Lambda
premises; context/domain requests are freshly checked. The Pi owner discovers
the body's CF in that context and uses ordinary native Pi formation. Datatype
branch probes similarly return U0 over their ordinary field telescope without
assuming IH types. A single shared field/IH binding operation handles omitted
leading index fields in both ordinary branch translation and discovery. Only
discovery may leave IH placeholders untyped; those placeholders grant no proof
and must not escape into a formed CF.

The existing structural preimage producer proposes a motive from the discovered
branch CF. A freshly formed constant candidate remains first. Nested omitted
matches can supply branch-CF proposals at their actual fiber; complete checking
of that match is deferred to the original body's final admission. All existing
native motive, coverage, dependent result, quality and IH checks remain required.
Only the complete original branch translation produces term evidence and `:::`.
Authored `::` remains a subsequent independent check. Source/native expression
planning share these operations, with local Pi/datatype callbacks and ordinary
pending IR; there is no extra evaluator or persistent C inference state.

The frozen v47/v49 fragment passes affected O2/SAN groups, allocation faults and
All/SizedAll projection controls; the additional SAN projection replay used a
600-second child allowance after a 240-second resource-pressure timeout. See the
[qualification pin](evidence/2026-10-27-result-hints/verification.json).
These are scoped results, not general accessibility inference or full parity.
This conservative candidate extension adds no proof rule, Equality reflection,
proof irrelevance or automatic nominal correspondence.

Superseding scheduling decision, v49/source51: typed-Lambda result discovery and
argument-independent Pi codomains precede complete synthesis. For a valid
ordinary occurrence their classifiers agree with full synthesis; they still do
not supply term evidence. Tentative Match hints retain complete-synthesis
priority. The omitted-outer Acc-copy function compiles and its universal type
independently checks at the [v49 pin](evidence/2026-10-27-principal-result-hints/verification.json).
V50/source52 additionally drops only alpha-identical constant/preimage motive
pairs through one shared structural query. Distinct dependent preimages remain;
no rejection cache, new conversion or nominal identification is introduced.
See the [v50 pin](evidence/2026-10-27-distinct-motive-candidates/verification.json).

**Composed CF and CBPV binding hints (agent implementation trial,
2026-10-27; native-v51/source-v53).**
Application discovery consumes a formed callee computation type, recursively
discovered through the same operation, rather than a claimed callee term proof.
For `Pi x:A.C`, only x-independent C can be freshly formed without checking the
argument. A dependent codomain falls back to ordinary synthesis. The CBPV owner
uses the same strict callable-phase descriptor query as application recovery;
only TOTAL/empty F extraction and U forcing expose a further computation type.
That type is freshly formed before Pi discovery continues. This composes across
multiple unused arguments, including returned quoted functions, without inventing
their term evidence.

Source local bindings and literal-Lambda native BIND hints share the ordinary
freshening and checked-left/context pipeline. A closed-body candidate discovers
the body's CF with a fresh untyped local key, then requires that key to be absent
from the formed CF. This may succeed before the RHS has a type. It establishes
only CF formation, never the RHS's validity or the binding's result judgement.
If closed discovery fails, fully synthesize the left term using the existing
TOTAL/empty boundary, extend its native context and discover the body CF there.
Substitute the ordinary `EXTRACT left` observation for the local key and freshly
form the result in the original context. This is the existing dependent BIND
classifier equation, not a separate substitution algorithm or evaluation rule.

Binding hints remain tentative: complete synthesis retains priority. The final
induction/body producer must check every original RHS, argument, binding and
branch before producing term evidence or `:::`. Private let and result-callee
protocols are versioned; old vocabulary remains inertly readable for fresh
reconstruction, not executable as a current continuation. Whole original-source
QuickSort and proof parity are not established by this trial.

**Variable-index context generalization (agent implementation trial,
2026-10-27; native-v48/source-v50).**
Keep complete direct Match elaboration first. On logical failure only, a local
datatype producer may generalize used ambient arguments whose domains depend on
the actual indices or scrutinee. This first fragment requires distinct variable
indices; the optional scrutinee target must also be a variable. Compute the
dependency closure of those arguments in context order and retain dependencies
needed by their domains. Alpha-freshen all motive formals before substitution.

For an ambient `q:Q(i)`, replace the motive by ordinary
`Pi(q':Q(j)). M(j,v)[q'/q]`. In a constructor branch, specialize its parameter
domains at the exact result indices and constructor value, replace selected
ambient variables by fresh parameter references, and wrap the original body in
typed Lambdas. Bind fields and untyped IH slots through the existing common
branch binder, including omitted leading index parameters. An untyped IH rename
is syntax construction only; complete native branch admission must still
establish its domain or reject its use. Apply the generated induction function
to the original ambient values in order through ordinary checked application.

All motive, context, domain, branch, IH, family, coverage and final application
premises remain the existing native rules. No context conversion, Equality
reflection or declaration identification is introduced. Chosen ambient witnesses
are passed as actual values, not recovered from a proposition or merged by
shape. Pending producer state is ordinary IR; transient dependency arrays grant
no authority. The generated candidate is not recursively generalized again at
the same Match. Non-variable and repeated index patterns are outside this
fragment and cannot justify unreachable branches.

Focused public-client O2 and ASan/UBSan controls check generic indexed transport, two ambient
arguments, transitive domain dependence, reconstructed scrutinees, distinct
actual values, wrong-body/endpoint/family/IH rejection and exact source-free
replay. Isolated candidate-builder controls pass all 268 allocation failures in
O2 and ASan/UBSan configurations. All nine affected regression groups pass in
both configurations; the [v48/v50 pin](evidence/2026-10-27-context-refinement/verification.json)
records profile rejection/fresh reconstruction as well. The original
QuickSortAcc source probe remains in progress; this is not original accessibility
or generic Sorted/content proof parity. See the
[active restoration plan](2026-10-27-ACC-QUICKSORT-RESTORATION-PLAN.md).

**Constructor context and formed expected types (agent implementation,
2026-10-27; frozen v54-v55 fragments and v57/source59 scheduling trial).**
The context generalizer additionally supports one final constructor-shaped
index in an unindexed nominal family. Its fields must be distinct ambient
variables; the family's captures may not depend on preceding index targets.
Other patterns retain the existing alternatives. Use the shared branch
description to specialize generalized parameter domains at each exact result
constructor. Selected ambient witnesses remain actual arguments.

At the actual fiber, form `U(Pi parameters.C)` to obtain a checked universe and
a well-scoped default type. A shared ordinary type-code function selects the
specialized quoted computation type for the constructor pattern. Native
induction has result `F(TOTAL,empty,U(Pi parameters.C))`; extract and force it
before applying the original parameters. Serialize the pending type formation
and require its proof in the final certificate. No guessed universe, fresh
dummy declaration, index erasure or new native conversion equation is used.
The [v54 evidence](evidence/2026-10-27-constructor-context/verification.json)
qualifies only the documented constructor fragment.

The common elaborator's checking operation receives context evidence, source
environment, an authored term and evidence forming its expected VF/CF type.
Displayed descriptors remain untrusted. Ordinary synthesis followed by native
conversion remains an alternative; owner-local proposals must finish with the
same native conversion and retain all body/argument obligations. Pi checking
preserves the lambda's authored domain and checks its body at the expected
codomain in the extended context. CBPV quotation checking checks the body at
the formed computation type and uses ordinary THUNK. No expectation statement
is silently changed into evidence or fed backward into an earlier definition.

An implicit Match may try a constant expected motive and context refinement.
The initial empty-fiber candidate requires a known nullary last index
constructor and structurally disjoint constructor results for every row of
the eliminated family. Unknown or overlapping results do not satisfy that
guard. A checked ordinary type-code function selects the expected computation
type at that index, using the independently formed probe type as its default.
Quote every branch body, check the complete induction, then extract and force.
The probe's native proof remains required. This constructs an ordinary motive;
it introduces no empty-fiber axiom and cannot infer impossibility from failure
or an exhausted budget. The [v55 evidence](evidence/2026-10-27-expected-checking/verification.json)
records original natAccessible and actual Acc recursion with an annotated
accessibleSucc provider, not completion of the original helper chain.

The v56-v57 scheduling trial checks literal typed lambdas and implicit Match
at a formed target before complete unknown-result synthesis; application uses
that checked argument before the retained phase-adaptation fallback. Quotation
checking has this priority only for literal typed lambda bodies. Existing
quoted values retain synthesis priority: `&f` preserves the chosen neutral
value `f`, without inserting `THUNK(FORCE f)` as judgemental eta.

V57 also passes each native induction branch's already formed computation
type to this same checking operation after binding its field/IH telescope.
The native branch rule still checks that complete expected type against the
result and checks every branch, including unselected constructors. The small
explicit-motive empty-function example rejected by v56 compiles at v57;
the unchanged v56 native verifier independently admits its certificate.
These trials do not establish whole original-source QuickSort or proof parity.
Their scheduling change uses native57/source59 checkpoints; earlier pending
continuations require the existing explicit fresh reconstruction route.

The v58/source60 trial makes literal typed lambda introduction at a formed Pi
target syntax-directed: form its authored domain, recursively check the body
at the expected codomain and retain native conversion of the complete lambda.
Literal-lambda quotations use this same rule under THUNK. Do not synthesize
the entire lambda again after this body check fails; the recursive check
already includes synthesis/conversion for neutral or unsupported syntax.
Implicit Match remains a tentative checking proposal, and application retains
its existing phase-adaptation alternative. A codomain-reconstruction failure
is an elaboration failure, not evidence that its target theorem is false.
No native typing, pure equation or Equality/Act authority is added.

For returning classifiers F(q,e,A_i), independently checked A_i can be returned
as ordinary type codes at one common checked universe j. Existing induction
with motive Lambda z.F(TOTAL,empty,U_j) selects those codes. Extracting that
TOTAL computation gives the value-type family; F(q,e,selected_type(z)) is then
the proposed motive with the original quality/effects. Require matching phases,
qualities/effects and uniform checked code bounds in this first derivation.
Infer those bounds from native type-code evidence, not raw literal scans or U0.
Arbitrary computation-Pi formation is not a value at its bound; it must retain
its phase and requires its own candidate/refinement derivation. General indexed
and generalized-context inference remain full-E6 obligations. No new type-case
axiom/evaluator is assumed by this proposal.

**Uniform source bound/member recipe (agent decision, 2026-10-21).**
The v16 trial used `data_declaration_v1 seal raw_schemas`; its parameter
representation is superseded by the v17 capture ABI above and remains inert.
The bound/member recipe is retained. The current literal and
`data_member_v1 type_expression label` are inert surface operands, not native
type/proof constructors. The reader
allocates the occurrence seal as input and binds `*` within each schema. Source
compilation and native expression reconstruction activate the same datatype
elaborator adjunct. Member selection first checks its type expression, then
uses that explicit family's constructor label; matching declarations/labels
alone do not establish a correspondence.

For the first omitted-bound recipe, weak-head expose each raw constructor
Pi telescope, retaining fields without forcing stored computations. Starting
from Gamma, omit direct-self fields from a projected checking context. For each
other domain A, require no free self and infer A as a value type using the
existing source owners in that projected context. If it mentions an erased
recursive key, this recipe is unsupported; it must not invent its typing.
Extend the projected context by each freshly checked ordinary domain in order,
freshening its binder through the governed trace and substituting in the tail.
Take the maximum of these freshly checked domain bounds across all rows.
Direct-self tests use the common structural Core referent query, comparing
the binder object rather than its containing term cell. Native schema guards
and branch-type construction/reduction share this query; distinct free keys
remain distinct even with identical payloads. Borrowed graph cells for one key
therefore have the same meaning. No type rule or equality axiom is added.
The empty maximum is U0. No self:U0 assumption is used to type a field and
neither raw universe literals nor U(i+1) of self supply the inferred bound.

In this fragment the constructor bound is max(j, field_bounds), since terminal
F self and each direct recursive domain contribute j. Thus the least candidate
j is the collected maximum. This is a bound recipe, not formation evidence:
reconstruct the full un-erased schemas at that j through existing Pi/CBPV and
native datatype rules, retaining all ordinary and recursive dependencies in
that final checking pass. Invalid bodies/labels/universes/scopes still reject.
This first recipe does not settle nested/effect recursion, indexed signatures or
ordinary field types depending on erased recursive fields. Their general
inference/preservation contracts remain full-E6 work; no replacement capability
is marked complete from this first source fragment.

For the initial uniform fragment, check a constructor computation type in
Gamma,self:U_i using existing Pi and CBPV formation. Its normalized shape is:

```text
Pi x1:A1 ... xn:An. F TOTAL empty_effects self
```

Zero fields mean just F self. Require its freshly checked universe bound to be
U_i. Existing Pi/F formation computes the maximum, including self's U_i bound,
so this checks every field's bound without a second universe/telescope checker.
Each field is either exactly self or independent of self. Normalize through the
fixed common engine before this test; convertible direct recursion must not be
rejected because of an unreduced annotation. Close the checked self key with a
Core Lambda in the row. The outer context must match Gamma exactly; self cannot
be an ambient key or an unrelated assumed type.

This admits direct value recursion and arbitrary self-independent checked value
fields, including dependent fields. Recursion under U, effects, function domains
or unknown type operators is not qualified by this first test. In particular,
strict syntactic positivity alone does not authorize observing an effectful or
partial recursive computation as a value for an induction motive. Higher/nested
positions need their own positivity, induction and witness-quality contract;
they remain E6 work rather than silently accepted instances of this rule.

Native rule ABI and obligations:

| Operation | Arity / fresh premises | Conclusion and guard |
| --- | --- | --- |
| proof_data_signature_v1 | 1 / 1 | A checked canonical universe U_i in Gamma yields LOCAL empty index signature at U_i. |
| proof_data_schema_v1 | 4 / 2 | Checked signature and constructor computation type, then untrusted constructor label/self key; validate context/phase/bound and leave common normalization pending before closing the row. |
| proof_data_schemas_empty_v1 | 1 / 1 | A checked signature yields its empty schema list in the same context. |
| proof_data_schemas_push_v1 | 2 / 2 | Checked row/list agree on context, universe and signature; reject duplicate constructor names. |
| proof_data_type_v1 | 2 / 1 | A checked schema list plus a valid nominal seal forms the family's empty-index fiber as VALUE_TYPE at U_i. |

These are native owner-local rules, not certificate programs returning trusted
answers. Displayed signature/row/list/family terms remain untrusted until fresh
native admission. Allocation failure is operational; wrong scope/bound/shape is
invalid. Normalization can remain pending/blocked and cannot commit a row early.
The ABI extends the checking base and therefore uses native/source v11. No new
Core constructor or pure datatype execution equation is part of this stage.

Constructor values/execution, source block elaboration, Match/IH, indexed fibers
and datatype HOTT action are subsequent required stages. This schema contract
does not claim to implement those stages or the full datatype capability.

**Constructor and elimination direction (agent proposal, 2026-10-20).**
For the uniform fragment, let D be a freshly checked family fiber and let its
selected constructor row have telescope C(self). A constructor operation must
select that row from D's complete family description, then have computation
type C(D). The label selects a row of this family only. Neither a matching label
in another family nor the seal alone supplies this premise.

Use the existing Pi application rules to check constructor arguments, including
dependent fields. A separate datatype argument/type checker is unnecessary.
The pure constructor rule can expose an ordinary typed lambda telescope ending
in RETURN of an inert constructor value carrying family, label and argument
operands. Pi application, Core beta and CBPV RETURN/EXTRACT then handle currying
and value recovery. Fresh telescope keys must use the existing allocation/replay
hooks; stored schema keys cannot be reused under an unrelated ambient context.
Before admitting that rule, establish schema inversion from checked D and typed
substitution of D for self. A descriptive family view is not that inversion proof.

For dependent elimination, the motive is a checked computation type M(z) under
Gamma,z:D. This is not automatically a value family at a universe. For each
constructor, extend Gamma by its checked dependent field telescope. For every
direct recursive value field r:D, supply an induction hypothesis as a value of
type U(M(r)); the branch body is a computation at M(constructor(fields)).
Construct those motive instances through typed context maps. Branch application
and checking should again reuse Pi and the existing conversion verifier.
The eliminator's conclusion retains computation type M(scrutinee), including
its quality/effect information. No CF-to-VF or partial-to-total promotion follows
from elimination or from quoting an IH.

At a canonical constructor value, reduction selects its branch and supplies the
fields plus THUNKs of recursive eliminations on direct recursive subvalues.
Those IHs are demanded through ordinary FORCE, not a second recursion engine.
The termination argument is structural descent on the constructor-generated
value, together with the branch computation's stated quality. It does not
justify traversing a thunk/effectful recursive position. A neutral discriminant
must remain neutral; a constructor from a different checked family cannot
select a branch. Pure reduction exposes computation descriptions and does not
run host effects. Exact rule ABIs, branch-coverage/uniqueness checks and the
schema-inversion/substitution/preservation derivations are required before
implementation; this paragraph adds no trusted rule or qualified equation.

**Uniform induction contract (agent implementation direction, 2026-10-20).**
This refines the preceding elimination proposal for the next profile after
constructor/head qualification. It is an A Program rule specification, not a
claim that induction, its metatheory or datatype action is already implemented.
Keep all family/schema/motive/branch dependencies as ordinary Core operands.

Let a checked schema list S in Gamma and a seal determine the same D and full
family F used by native constructor formation. A motive frame checks a
COMPUTATION_TYPE M at U_j under exactly Gamma,z:D, with z fresh for Gamma.
Retain `F` and `lambda(z,M)` in the frame, including the independently checked
bound U_j. Do not obtain this frame by viewing an arbitrary displayed D/M.

For row `c : Pi x1:A1 ... xn:An. F TOTAL empty self`, classify recursive
positions from the normalized schema before substituting D for self. A direct
recursive position has domain exactly self; an independent field has no free
self occurrence. This uses the formation fragment already checked by v11-v13,
not a new positivity test accepting thunks or arbitrary nested recursion.

Build the branch computation type B_c using the same Core substitution and Pi
telescope construction as constructor application. Its fields remain in
declaration order. Immediately after each direct recursive field x_i:D insert
one value binder h_i:U(M[x_i/z]); h_i is not a constructor field. The terminal
computation type is M[c(x1,...,xn)/z], where c(...) is the canonical value
introduced by constructor application and TOTAL/empty extraction. Field domains
may depend on earlier fields; inserting h_i must preserve those dependencies.
Fresh field/IH keys use the common allocation trace. No field becomes recursive
merely because its printed name or another family's shape matches D.

The intended native operations use these fresh premises:

| Operation | Arity / fresh premises | Conclusion and guard |
| --- | --- | --- |
| proof_data_motive_v1 | 4 / 2 | Checked schemas, checked M formation, seal, z; require exactly Gamma,z:D and retain a LOCAL motive frame in Gamma. |
| proof_data_branch_v1 | 4 / 3 | Checked motive frame, independently checked branch computation type B, checked branch computation b, label; fixed conversion must relate B to B_c and b's classifier to B in Gamma. |
| proof_data_branches_empty_v1 | 1 / 1 | A checked motive frame yields an empty LOCAL branch collection for that exact frame. |
| proof_data_branches_push_v1 | 2 / 2 | Checked branch and collection have identical motive/frame/context; reject duplicate constructor selectors. |
| proof_data_induction_v1 | 4 / 4 | Checked motive frame, complete checked branches, checked scrutinee value at D, independently checked result computation type R; require exact constructor coverage and fixed conversion R = M[scrutinee/z]. |

The v14 implementation retains these as ordinary terms:

```text
data_motive_v1 F (lambda z M)
data_motive_class_v1 U_j
data_branch_v1 label branch_computation
data_branch_class_v1 frame U_j
data_branches_empty_v1
data_branches_push_v1 branch_row tail
data_branches_class_v1 frame U_j
data_induction_v1 F (lambda z M) branches scrutinee
data_induction_fields_v1 F (lambda z M) branches (lambda self remaining_C) remaining_fields applied_branch
```

Frame/branch/list descriptions have LOCAL judgements only after fresh checking.
The classifier keeps the exact abstracted motive, complete family and bound;
the branch collection's term retains the explicitly supplied branch choices.
Ordinary typed reindexing reaches all their dependencies. Schema and branch
selectors share one strict constructor-name lookup; names never identify
separate family seals. Native branch/result guards use common fixed conversion,
with explicit formation premises. The field stage consumes one ordered field
per contraction, inserts a THUNK of induction only for a direct recursive
position and returns the applied branch after exact field-count checking.
No pending state is an imported proof or private C evaluator frame.

**Constructor computation and full family admission (native-v44 trial).**
For a constructor value `value(F', k, args)`, induction dispatches on the exact
declaration seal shared by F and F' and on k. It consumes the original ordered
args through the existing field/IH equation, using F for the checked branch
telescope. It does not require raw alpha equality of the complete descriptions
before computing, and does not normalize arbitrary captured functions to make
that syntactic comparison succeed. Foreign seals remain invalid.

This computational equation grants no equation `F = F'`. Native admission in
`datatype_induction_verify.c:induction` independently requires the checked
scrutinee's full classifier to convert to the separately formed D_F(indices),
and separately checks the motive, branch coverage and result classifier. Those
guards retain all captures, indices, universes and selected witnesses. In
particular, `Box Nat` and `Box Bool` with one declaration seal are still distinct
types; a constructor argument or reflexivity claim cannot change between them.

The local preservation argument is as follows. A canonical constructor value
obtains its classifier by its declared constructor application and CBPV
extraction, or by typed action followed by the same checked introduction.
Structural reindexing and checked conversion preserve that classifier. Thus,
in a derivation of an admitted induction at D_F, its constructor fields inhabit
the corresponding constructor telescope up to the full fixed conversion already
required by admission. Substituting those fields into the checked branch
preserves dependent domains; each pointwise IH has exactly the motive instance
at the declared recursive indices. The field equation therefore has the same
result classifier and quality as the admitted induction. This is a preservation
argument for the existing introduction/elimination derivations, not a new
global classifier-inversion rule or an imported typing receipt.
This argument concerns the currently qualified constructor/action equations.
An arbitrary noncanonical transport is neutral; any later equation that exposes
a transported constructor must separately preserve its dependent field
classifiers. The constructor rule does not authorize forgetting a transport
witness or treating its endpoint types as definitionally equal.

Raw untyped descriptions can still express mismatched captures; computing an
elimination of such a description does not admit it as a program or identify
its family types. This is the same separation as Core beta computation versus
native Pi application checking. Native same-seal wrong-capture, false Equality,
foreign-seal and distinct-witness controls remain mandatory. The v42/v43
same-seal neutrality workaround is superseded by this rule, once qualified.

These premises avoid a global classifier-inversion/regularity axiom. B and R
formation are explicit, as C formation is explicit in constructor introduction.
Scope and quality remain owner-local guards; no CF-to-VF coercion follows from
constructing a branch or quoting an IH. Collections with another selected
motive, foreign family, missing/duplicate branches or wrong dependent result
cannot discharge the induction rule. Fixed comparisons stay pending in the
common evaluator and distinguish operational failure from invalid evidence.

The pure operation retains F, the abstracted motive, branch descriptions and
scrutinee as operands. It demands the scrutinee in weak-head form; a neutral
scrutinee remains neutral. At a canonical value from exactly F, select the
declared branch and apply its ordered fields. At each direct recursive field r
also apply THUNK(induction F motive branches r). Ordinary Pi/beta and FORCE
handle branch/IH demand; there is no second recursive evaluator or host effect.
Reject malformed field lists and foreign families rather than selecting a
same-named branch. The recursion marker comes from the selected normalized
schema, not inference from a stored value's label alone.

Preservation obligation: typed schema self-substitution supplies each field
domain; the existing constructor introduction supplies the motive's terminal
argument; typed motive substitution supplies M(r) and M(c(fields)); U formation
and THUNK supply the IH binder. Repeated Pi application therefore yields the
stated branch instance. Structural descent on direct constructor subvalues
justifies recursive IHs, without promoting their quality/effects or observing
stored partial thunks. Neutral preservation, dependent field substitution,
branch coverage and this descent argument must accompany implementation and
positive/negative tests. These obligations do not establish varying datatype
HOTT congruence, indexed elimination or higher coherence.

**Uniform constructor contract (agent decision, 2026-10-20).**
Supersede the earlier inversion-only proposal for native introduction. An
arbitrary checked D plus a descriptive view is not the new rule's sole premise.
Instead, `proof_data_constructor_v1 schemas_p C_p seal label` has arity 4 and
two fresh premises. Require:

- schemas_p establishes LOCAL schemas at the canonical bound U_i in Gamma.
- C_p establishes COMPUTATION_TYPE C at U_i in exactly Gamma.
- seal is a valid nominal declaration; label selects one uniquely named row
  in these schemas, using the constructor metadata namespace.
- Build F and D from schemas/bound/seal by the same helper used for native type
  formation. The selected row closes self in C_row(self). Fixed normalization
  must show C equal to capture-free C_row(D); partial/wrong-family/wrong-phase
  alternatives reject. Keep that comparison pending in the common evaluator.

The conclusion is COMPUTATION `data_constructor_v1 F label` at C in Gamma.
Neither label spelling nor a different family's matching constructor supplies
this conclusion. Source/native planning reconstructs the checked schema and C
premises with the existing formation owner and Pi/CBPV elaborator. This avoids
adding a global inversion or regularity axiom. It does not weaken the freshness
and scope checks of those premises.

The pure representation uses ordinary applications:

```text
data_constructor_v1 F label
data_constructor_build_v1 F label remaining_C reversed_arguments
data_value_v1 F label ordered_arguments
data_arguments_empty_v1
data_arguments_push_v1 value tail
```

Constructor lookup and self substitution start the builder. At each Pi field,
the builder allocates one fresh binder through the common creation hook, uses
Core substitution for the remaining type and exposes an ordinary typed lambda.
The terminal TOTAL/empty F D returns a value with fields in declaration order;
the temporary reversed list is explicit IR, not private process state. Applying
arguments uses the existing Pi application and beta rules. The pure owner does
not inspect certificates, perform type checking or run host effects.

Preservation argument for this uniform rule: schema membership supplies the
declared dependent field telescope, explicit C formation supplies its regularity,
and fixed conversion relates C to its selected D instance. Successive typed
applications/substitutions provide each field at its declared dependent type.
The canonical value's introduction meaning is exactly those fields at D;
RETURN then has TOTAL/empty F D. Fresh lambda expansion and beta preserve that
meaning through the existing Pi/Core/CBPV rules. No direct rule accepts an
arbitrary displayed data_value as evidence. Its native evidence is reconstructed
from constructor/application/extraction and checked subject reduction.
This argument does not establish Match/IH, varying constructor-field action or
indexed/coherence laws; they remain required separate work.

Code observation at the v12 pin: `proof_reduce_v1` fully normalizes a
value/computation subject; `proof_normalize_v1` normalizes its classifier.
Superseding reconstruction decision: v13 also exposes `proof_head_v1`, using
the existing common weak-head mode, so canonical data-value reconstruction
does not force thunk fields. Its `head_form_v1` result is distinct from
`normal_form_v1` and cannot discharge a full fixed-conversion request.
The rule preserves context, classifier and value/computation phase; it cannot
promote computations to values or accept displayed checking data. After typed
constructor application and TOTAL/empty extraction, head reduction plus an
ordinary native claim checks the reconstructed node without traversing fields.
Full subject normalization remains an explicit separate operation.
The expanded checking/pure/stopping base uses native/source v13, independently
of v12's completed shared-formation qualification.

**Shared elaboration direction (agent decision, 2026-10-20).**
Reconstruct empty-index formation from the explicit family operands: check the
universe/signature in the supplied context, freshen each row's self binder,
check its body with the common Pi/CBPV elaborator, and apply the five native
formation rules. Preserve the seal; freshening bound self keys does not create
a new datatype declaration. Reject foreign indices, malformed rows and forged
seals through ordinary fresh native checking. Save intermediate work as inert
stage operands and use the existing creation trace. The source compiler and
native generator activate this same owner; inert readers/checkers do not.

**Shared induction planning (agent implementation direction, 2026-10-21).**
After the native v14 contract, the v15 producer reconstructs raw
`data_induction_v1 F (lambda z M) branches scrutinee` through the same datatype
elaborator used by compilation and native generation. Its induction adjunct
uses five stages: checked schemas, checked D/motive preparation, checked frame,
branch collection and checked scrutinee/result preparation. These stages stay
in the existing datatype stage domain. Freshen the motive's formal z through
the common creation trace, preserving any ambient key it shadows. Bind freshly
checked D in the existing environment; no private schema or result cache is
introduced. Infer M and the substituted result as computation types; a value
type does not become a computation motive through its universe bound.

One generic `elaborate_native_rule_v1` stage replaces owner-specific joins of
pending premise descriptors and raw parameters. The registered native catalog
determines the operation's arity and number of fresh premises. It excludes
certificate programs, extracts native premise certificates, checks exportability
and freshly verifies the generated proof. A displayed descriptor or sequent is
not an additional premise authority. Schema push, family type and constructor
introduction use this same join rather than separate forwarding callbacks.
Their preceding stage names remain inert for read/save/recovery; no legacy
producer evaluator is installed.

The adjunct builds branch computation types through the same helper as native
checking, checks raw branch computations through existing source/Pi rules and
generates the native branch/list rules. The native induction rule still checks
exact coverage, scrutinee family, dependent result and quality. All pending
contexts, descriptors, fields and native-rule parameters remain ordinary IR.
This producer does not itself implement source block/Match grammar, choose
nominal declaration allocation or derive varying-field HOTT congruence.

The [fixed v15 qualification](evidence/2026-10-21-restart-induction-producer/verification.json)
passes all 43 O2 and exit-isolated ASan/UBSan/leak groups at 143 source inputs
and 42 fixtures. Both configurations pass all 146,195 raw-induction allocation
positions and 115,802 CLI positions, including derived scoped computation
generation, inert producer replay, corruption rejection and deleted providers.
Actual v14 migration, independent linkage and recovery hashes pass. These
results qualify that producer fragment; the remaining source and higher rules
retain their main-Plan completion criteria.

**Derived scoped computation candidate (agent decision, 2026-10-21).**
For checked Gamma |- c:C and boundary B:Gamma => Delta, project the existing
native derivations through B's checked left context map to obtain Delta |- cL:CL
and formation of CL. Existing total-returning reflexivity supplies Act(cL) at
its canonical computational identity. Compute the prescribed acted family of C
through the existing source owner pipeline, then apply proof_scoped_witness_v1
with the original computation, B, this family and the candidate. Its native
subject/classifier guards must relate that candidate to the prescribed scoped
Act(c) and its two endpoints; projection/reflexivity alone grants no such law.
For a constant computation and constant classifier, the qualified unused-scope
equation makes these agree. For varying or partial computations, the same
native guards/quality rules must reject unless an existing derivation actually
establishes the required equalities. Do not add computation admission to the
weaker proof_scoped_action_v1 rule or a datatype-specific action equation.
The generic native-rule join expresses all pending premises as ordinary IR;
this is producer proof composition, not a new logical rule or Core constructor.

The v12 stage ABI uses the existing inert symbol catalog, with a datatype owner
domain separate from computed-data judgement IR_DATA:

| Operation | Arity | Ordinary operands and next result |
| --- | --- | --- |
| elaboration_data_bound_v1 | 5 | Context descriptor, environment, seal, raw schemas, pending universe formation; build a freshly checked signature and final-type task. |
| elaboration_data_schemas_v1 | 3 | Environment, checked signature descriptor, raw list; check empty or freshen the next row and leave body/tail work explicit. |
| elaboration_data_body_v1 | 4 | Checked signature, label, fresh self key, pending body formation; apply the native schema rule, using existing F adaptation for a terminal value type. |
| elaboration_data_push_v1 | 2 | Pending row and tail descriptors; apply the native checked list rule. |
| elaboration_data_finish_v1 | 2 | Original seal and pending list descriptor; apply native family type formation. |

V13 extended this same datatype stage domain; the v13/v14 catalog had
72 symbols across eight domains. The v13 stages were:

| Operation | Arity | Ordinary operands and next result |
| --- | --- | --- |
| elaboration_data_rows_bound_v1 | 4 | Context descriptor, environment, raw schemas, pending universe formation; demand context and universe, then reconstruct checked schemas. |
| elaboration_data_constructor_rows_v1 | 5 | Context descriptor, environment, seal, label, pending schemas; construct and freshly check the native family type. |
| elaboration_data_constructor_domain_v1 | 5 | Context descriptor, environment, label, checked schemas, pending D formation; bind freshly checked D in the existing environment and reconstruct the selected instantiated computation type. |
| elaboration_data_constructor_type_v1 | 4 | Checked schemas, seal, label, pending computation type; generate native constructor introduction. |
| elaboration_data_value_finish_v1 | 2 | Original canonical value and pending constructor application; extract TOTAL/empty result, reduce the head and freshly check the canonical family/label/ordered-fields claim. |

Binding checked D shares established formation work through ordinary IR
environment/import/weakening rules. It introduces no private schema registry,
trusted result memo or hash-based proof reuse. Label lookup is descriptive;
the native constructor rule independently checks its schema/type premises.

These are executable planning stages, not proof constructors. Body/tail order
and fresh self allocation are governed by the existing deterministic driver and
creation trace. The output is an inferred descriptor with a program-free native
certificate. It is freshly checked again at publication. Native modules still
retain their descriptor/provenance requirements; raw-owner recognition is not
permission to reinterpret an unproved native module as accepted source claims.

Raw native reconstruction already has the explicit universe operand. Existing
source blocks do not, so source lowering has a separate bound-inference
obligation. A fixed U0 literal would reject higher-level fields; using the
classifier of U_i as D's bound would incorrectly add a successor. Infer a
consistent bound from checked constructor/field constraints, then freshly
check the native rules at that bound. The inference must account for the
self-binder assumption and preserve phase distinctions; merely guessing a
bound and bypassing a failed field check is not a derivation. This obligation
and declaration-seal allocation must be settled before source block support
is claimed. They do not affect reconstruction of an already explicit family.

Formation reconstruction may enable existing generic constant/scoped HOTT
rules for a closed datatype domain. That is distinct from deriving datatype
action on varying parameters, constructor fields, indices or selected mappings.
The two explicit mappings between same-shaped declarations remain chosen data;
neither constructor order nor spelling chooses one. Full datatype HOTT action
and higher coherence remain separate E6 obligations.

### Plan

The main Plan's E1 owner-operation and E6 datatype tasks remain the only work
list. Completion for this foundation requires native positive/negative schema
checks, nominal separation, typed ambient reindexing, independent provider use,
source-free bounded replay and fault/output preservation at a new source pin.
Full ADT/IADT, execution and higher-quality criteria remain unchanged.

## Representation Notes

The initial text artifact uses `#artifact v1;`, `#binder name;`, ordinary
`name := expression;` graph records, `#root name expression;`, `#require expression;`
and distinct `expression :: type;` expectations and `expression ::: type;`
assurances, plus versioned `#object` records
described above. Internal raw lambda records may omit
their domain; source lambdas still require domains. These are agent-selected
explicit identity/envelope forms needed to preserve shared/open graph structure,
not user-approved new source conveniences or proof-acceptance syntax. They use
the same lexical/term grammar rather than encode C layouts.

Graph-record aliases are descriptive, not independently accepted declarations.
Every source definition remains a root obligation; imported provider definitions
remain required obligations, including siblings and explicit checks. A loaded
`#binder` and `#object` allocate identities only, not typed assumptions. Unknown
semantic owners and owned binder payloads without a codec reject before output.
Fresh declaration records now use the inert `declaration_v1` codec with `v1`
payload. This preserves nominal separation but supplies no ADT/schema checking
or global identity linking between independently loaded artifacts; supplied
module references retain their explicitly shared identity space.
The initial parser has a diagnosed 512-expression nesting limit; eliminating or
governing that limit belongs to integrated qualification, not a completeness claim.

The common computation driver supports beta and owner-directed contraction,
weak-head/strong demands, explicit demanded operands and bounded divergence.
Irreducibility memoization is scoped to one step/rule set. Fuel counts completed
contractions; terminal observation is uncharged but never attempted at zero
budget. The frontend CLI installs inert Pi/CBPV/dimension reference decoders;
it never advances those computation rules or checks the loaded claims.

## Contextual Reuse of Schema Evidence

2026-10-28 implementation decision; native61/source63 is a trial until its
focused and original-program checks are recorded. This adds no logical rule.

An existing schema derivation under a formal context may require a typed
substitution rather than weakening into the requested context. The source
producer may structurally match its schema subject and classifier against the
requested family to propose values for formal context keys. Keys already in
the destination context retain their referents. Missing, cyclic or escaping
solutions abandon this proposal; the ordinary reconstruction remains available.

Every proposed value is checked through the existing context-map extension
rule, in dependent telescope order. The existing substitution rule then derives
the schema judgement in the destination context. An exact claim checks the
whole requested schemas, universe and index signature. The original producer
remains a required proof dependency; a matching declaration seal is insufficient.

The complete proposal consists of ordinary checking/substitution IR, including
its source context and actual values. Temporary matching arrays supply no
authority or continuation. Independent native admission, blocked/fault behavior,
chosen witnesses and fresh-process replay remain unchanged requirements.

2026-10-28 agent implementation decision, native71/source73: specialization
carries the already available original producer descriptor through the same
conditional native adapter as other source proposals. Its complete original
claim remains a `proof_require` premise of the substituted schema evidence.
Constructing the proposal therefore need not separately recheck that producer;
fresh native admission still checks every producer and exact claimed sequent.
False or blocked producer metadata cannot authorize a result. This changes
staging cost and policy versions, not the native logical rules, family identity
or Core equations. [Focused and original-source evidence](evidence/2026-10-28-schema-producer-reuse/verification.json)
does not qualify the complete common provider or final theorem.

**Uniform nonrecursive case observation (agent candidate, 2026-10-30).**
Native79 introduces `data_observation_v1` and its field continuation as a value
observation of the existing datatype eliminator. For an ordinary nominal family
without recursive constructor fields and a complete motive
`lambda indices value. F(TOTAL, {}, B)`, observe each checked branch
`lambda fields. M` as `lambda fields. EXTRACT M`. Keep the family, motive,
labels, field domains/binders and scrutinee. Constructor selection and dependent
field substitution use the existing induction worker. Relation families,
recursive fields and nonuniform/partial/effectful motives are excluded.

Given a checked extraction of such an induction, both representations have type
`B(indices, value)`; on a constructor, both select the same branch observation.
This adopts observation naturality for neutral cases, extending the old
conversion theory. Original induction/extraction premises and final native
admission remain mandatory. Strict ordinary BIND, nominal declarations and
selected witnesses retain their contracts; this is not general computation eta
or proof irrelevance.

Source83 completes the local owner interface by expanding an observation into
ordinary induction with RETURN-lifted value branches and extraction. The same
branch transformation handles both directions. Native `proof_reduce` retains
its materialized value with its full producer; `proof_normalize` would normalize
only that VALUE's classifier. An open-case regression re-infers this value and
independently checks the exact context, subject and classifier. Descriptions
alone grant no authority. Full original common/Sorted qualification remains
open in the [active plan](2026-10-30-IR-PROGRESS-AND-PROOF-COMPLETION-PLAN.md).
