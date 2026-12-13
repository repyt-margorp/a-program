# Structured Artifact and Source Projection Contract

Date: 2026-10-31. Implementation specification for
[the active plan](2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).
`artifact.c` implements the initial container and module bundle owner. Current
wire schemas are Core 1 and source presentation 3; source presentation 2 is
still readable without inventing absent origins. Core and owner computation
rules are unchanged. Source/format construction is descriptive, not evidence.
Compiler, reader and Solve output now defaults to the structured container;
the transitional `--structured` switch is removed. `ir-tool --dump` writes the
explicit non-authoritative native text graph, while `ir-tool --source` writes
ordinary source. Input dispatch accepts source, binary and legacy native text.

## Graph and Identity

One artifact bundle has shared object and term tables and an explicit module
table. Each object has an exact file-local ID, kind and either an intrinsic
name, a plain binder record, or a versioned owner codec/payload. Distinct owned
object records remain distinct even when payloads agree. An intrinsic reference
resolves through the receiving semantic registry. An ID never denotes a host
pointer, structural hash, cross-process proof receipt or global declaration name.

The initial implementation extracts `module_graph.c` from the preceding text
writer. Native text output, compiler statement traversal and GC visitation use
this shared owner. Complete graph images additionally index source presentation
and source lexical namespaces
and postorder modules. A visited-term index reuses completed roots before any
new traversal allocation. This is per image, not a global traversal-once promise.

Terms are Reference(object ID), Lambda(binder object ID, body term ID), or
Application(function term ID, argument term ID). Order term records in postorder;
child term IDs precede parent IDs. Allocate/validate object records first.
Reject cycles, invalid IDs/kinds, unknown intrinsic/codec names and unsupported
owner versions. No decoder callback evaluates terms or checks their types.

Imports reference explicit modules in the same bundle or explicitly supplied
dependency bundles. Repeated dependencies resolve to one loaded provider world.
Independent recompilations of identical source do not acquire the same nominal
identity by name or hash. Serialization may relocate IDs, preserving their
consistent reference relation throughout the module/dependency closure.

## Container Target

The first container starts with the six ASCII bytes `APGART` followed by
`0x01, 0x00` (eight magic bytes in total), followed
by unsigned 64-bit little-endian section count and tagged sections. Each section
has a four-byte ASCII tag, a 64-bit payload byte length and its payload. Lengths
and counts are checked against input extent, size_t limits and configured
resource bounds before allocation. No C struct layout/padding is serialized.

This supersedes the initial ASCII-only `APGART01` proposal: a fresh CLI check
showed that the valid source binding `APGART01 := @;` was mistaken for a binary
file. The NUL-bearing signature cannot be a valid `.p` prefix. This is a format
implementation correction before publication, not a new reserved source name.

| Tag | Content |
| --- | --- |
| `META` | Required feature/schema versions and semantic owner manifest. |
| `OBJS` | Intrinsic, binder and owner-coded nominal objects. |
| `TERM` | Shared postorder Core term records. |
| `MODS` | Module IDs, dependencies, exports and expectation/assurance records. |
| `SRCE` | Optional scoped source presentation and source-to-result associations per module. |
| `FACT` | Independently checkable certificate/result roots and selected witnesses. |
| `WORK` | Optional versioned pending requests, continuation and creation trace roots. |

The initial writer emits `META`, `OBJS`, `TERM`, `MODS` and `SRCE`; the reader
requires the first four and permits absent `SRCE`. Certificates, assurances,
selected equalities and pending requests already survive as ordinary module
root/statement references into `TERM`. Separate `FACT`/`WORK` section indexes
are deferred until an owner needs them; do not duplicate these semantic graphs.

`META` stores Core/source schema numbers and the used object-codec catalog
(versioned name and object kind). `OBJS` distinguishes plain binders, intrinsic
names and fresh owner-coded objects referencing that catalog. `MODS` stores
postorder module/dependency IDs, namespace entries and ordered statements with
name/term/type references. `SRCE` stores token occurrences and item spans,
including their raw subject/type and optional completed-result references.
Null graph references use `UINT64_MAX`; concrete IDs are bounded by table size.
Native text parsing namespaces are temporary labels and are not persisted;
native statements and presentation are the retained roots. Source lexical
namespaces remain available for source imports. Packing source preserves its
module kind and supplies no native certificate status. Exact intrinsic names
in `OBJS` identify the required owner interfaces; incompatible meanings need
new names/schema. Unknown interfaces and codec versions reject on loading.
Pending request terms separately retain exact registry/policy checks. Completed
facts require fresh native admission, rather than a redundant producer-profile
stamp or a trusted manifest receipt.

Every graph-valued field references `TERM`/`OBJS`; no section duplicates a
semantic identity graph. Strings use a length prefix and explicit bytes; name
and owner-payload fields obey their existing ASCII/canonical-identifier rules.
Empty optional sections may be absent. Duplicate sections, unsupported required
features and trailing/unconsumed bytes reject. Parsing, semantic admission and
pending-work resumption remain separate operations. Publication uses a staged
file in the output directory and rename only after successful write/close.

The tag/encoding design is an agent implementation decision under the user's
plan, not a prescribed user syntax. E3 qualifies the initial codec; E4 qualifies
the default writer and existing consumers separately.

## Source Presentation

The source view is a concrete token sequence with occurrence annotations and
top-level item spans. The existing lexer tokenizes once; parser lookahead walks
that sequence. No second lexer grammar, syntax evaluator or type system exists.

Each token retains lexical class/spelling, original diagnostic location, role,
resolved graph reference when applicable, and the token ordinal of its lexical
binding. Roles distinguish binding sites, ordinary references, induction
references, constructor labels, nominal declaration sites and self references.
Two alias names remain different source occurrences even when they resolve to
one term. Shadowed names target their exact lexical binding. An induction use
retains its selected IH reference as well as the corresponding field binding.

Each top-level item retains kind (definition, expectation or import), token
span, optional name token, original subject/type references and the associated
typed result/certificate when compilation has produced one. Import items stay
source items even though they are not local exported definitions. All referenced
terms are GC roots of the source-view owner. Token strings have graph lifetime;
the presentation owner frees its own index arrays. Module/graph lifetimes are
explicit; modules do not outlive their receiving language.

Compiler publication pairs ordered original task rows with completed rows,
retaining an exact native descriptor per source item. Imports use indexed
original-subject/name associations, preserving aliases and nominal distinctions.
Pending compilation carries a copy of the source view; completed publication
reconnects the results after exact source-free replay. Arrays are copied while
graph references retain sharing. Failed association or allocation preserves
the prior output. Initial publication also validates the retained raw source
with the shared parser. Native recompilation preserves the initial source-item
anchors, rather than silently rebinding them to edited exports.

Completed Solve reductions retain the existing native `proof_rewrite_v1`
descriptor as an ordinary required fact. Its checked result contains the
original and reduced descriptors, selected confirmation and selector labels.
It uses the same graph tables; no new section or source syntax is needed.
`source_result.c` derives the source projection from these records, indexing
exact typed endpoints (phase, context, subject and classifier) and root labels.
All statement and origin obligations share one native verification DAG via
`ir_inferred_require`; a decoded link is never an admitted receipt.

Dependency facts precede authored statements in the module's postorder view.
The projection matches the authored rows from the local end, preserving their
occurrences even when a dependency assertion has the identical descriptor.
Source86 publishes checked imported expectations as dependency assurances;
an imported formation cannot bypass the original expectation's term-phase
guard. Stale source85 continuations require explicit fresh reconstruction.
Native81 and Core/source wire schemas 1/2 are unchanged.

The source88 routing extension writes source-presentation schema 3. Each token
additionally has an optional construction-origin term reference into the common
graph. Originally named aliases inherit the chosen referent's origin; separate
Lambda constructions keep different nominal tokens even if their checked native
function descriptors share code. Source graph requests refer to those tokens
without adding machine directives to `.p`. Imports recover the provider's
original name/origin association, including across re-exports. Raw source
validation rejects incompatible aliases and merged independent constructions.

The schema-2 reader sets absent origin references to NULL. Such artifacts still
support ordinary native admission and source recovery. An imported callable
without a retained construction origin must have its provider recompiled before
a source graph request; loading must not manufacture a cross-module identity.
Rewriting older input emits schema 3, while direct graph/nominal meaning is
preserved. Exact binary replay comparisons use the same writer/schema.

For a bound opaque callable, a single ordinary named declaration and its typed
callable capture make the indexed graph alpha-compatible with separately written
Pi annotations. Capture selection traverses the function/classifier/schema
roots and necessary context-type dependencies once through Core's shared
free-reference closure algorithm. Unrelated ambient binders do not change a
closed function's graph family. No new native proof rule or evaluator is added.

The preceding graph102 extension used source profile 87 for the staged graph
producer, with Native81 and wire schemas 1/2 at that qualification. A graph
request carries
an explicit nominal origin and ordinary context/environment/function operands;
its result record only describes proposed function/schema/witness descriptors.
It is not a certificate. Completed graph schemas and witnesses use existing
native rules and can be admitted by a receiver that has no graph producer or
source elaborator. Source88 adds the unary public `@f` and retained-origin
boundary described above. Source89 extends this to direct dependent Pi
telescopes. An ordinary `elaboration_graph_plan_v1` tuple retains its aligned
Pi/F telescope, leaf value and constructor label while `formed_v2` separately
produces the checked witness; `formed_v1` is retained as inert legacy vocabulary.
Source90 supersedes that producer with `elaboration_graph_plan_v2` and
`formed_v3`. The completed plan retains its Pi/F telescope, a constructor-row
rope and a witness template abstracted over the proposed family. Explicit
scan/beta/split/join stages support nonrecursive cases over non-indexed inputs,
constructor fields, nested branches and dependent trailing domains. Core beta
acts on executable branch code, keeping scope metadata and its references
aligned. Rows are materialized once for formation; every schema and witness
still requires native checking. Earlier plan/formed tags remain inert transport
vocabulary. These changes affect pending policy, not wire schemas or native
proof rules. Source91 refines generic indexed inputs using the native branch
description's result indices. Distinct earlier Pi variables and the selected
discriminant are substituted together in scope/argument roots; witness motives
abstract the family's full dependent index telescope. This changes pending
policy only. Fixed/computed/repeated index patterns, captured discriminants,
recursive fields and helper-call graph plans remain unfinished language work.
None of the private plan tags is public source syntax.
Source92 changes source-binding lookup to exact construction keys; scoped alpha
operations remain with their typed owners. This is a pending-policy change,
with no new wire record or native proof rule.
Source93 adds direct opaque-call plan rows with an explicit returned-value
parameter and selected callee-graph premise. Constructor argument observations
are described by the shared datatype owner while retaining their original
expressions. Native rules still check schema, completeness and soundness;
unfinished call plans remain ordinary terms under the pending policy.

After admission, a transient module presents the original source anchors for
printing. It shares the original graph and source view and never replaces the
actual native module. Unrelated values, wrong selectors, foreign nominal types,
phases, missing records and forged evidence reject. Normal roots add no duplicate
history. New unsupported named exports identify the exact root in diagnostics.

Canonical `.p` output emits the ordinary lexical tokens and omits comments and
formatting. It preserves identifier spelling and lexical scope; it introduces
no machine directives. This initial representation preserves original syntax,
including parentheses and owner surface constructs, without reconstructing it
from erased terms. Generated exports later require a local source reifier if
they have no retained presentation. Missing presentation is an explicit error.

Flat presentation validation checks item coverage, token kinds, binding links
and resolved-edge consistency. It is not grammatical, type or proof admission.
Module source publication additionally reparses that tape with the existing
parser, reusing its exact saved nominal declarations and import referents.
It reconstructs lexical links and compares all raw item roots in one shared
scope-aware Core comparison. Grammar errors, changed raw meanings, repeated
declaration identities and forged lexical targets reject. This operation owns
only transient arrays; the saved module/presentation is unchanged on failure.
It supplies no typing judgement and does not establish that a raw source term
elaborates to an arbitrary saved native result. Initial anchors are established
by compiler publication; the preservation law covers those artifacts and their
updates linked by admitted native facts. Source presentation remains descriptive.
An artifact's source/native association must be validated by the owning
publication/admission mechanism before it can claim correspondence. Recompiling
readback source uses the existing parser/elaborator/verifier and supplies no
proof authority from presentation annotations.

## Round-Trip Observations

Use the plan's `C`, `R` and `Q`. Direct `.a` save/load retains the shared graph,
identity distinctions, facts and optional work up to relocation. Source round
trips preserve named bindings/order, expectations, lexical scoping, selected
source-visible witnesses, nominal separation and computational meaning under
one consistent fresh nominal bijection. They do not preserve anonymous physical
sharing, compiler-only facts or continuation history that `.p` intentionally
does not express. Fixed profiles and dependency environments are prerequisites.

The 2026-11-04 design review makes this boundary explicit:
`Q(C(R(a))) ~= Q(a)`, rather than exact graph or byte equality `C(R(a)) = a`.
Loss of pure-term sharing is permitted; duplicating a generative declaration
or merging two same-shaped declarations is not. A named alias retains its
referent. Omitted learned facts must be rederivable wherever the projected
program needs them; source expectations cannot supply unchecked proof authority.
An imported provider must remain available through the declared dependency
environment, which can be supplied from the retained artifact closure.

This contract does not require textual `.a -> .a` rewrite commands. The compiler
publishes the machine graph, native consumers share its typed owner APIs, and
source projection uses ordinary language syntax. Internal term reduction and
the common computation framework remain available independently of persistence.

The first accepted fixture has two equal-shaped nominal declarations, an alias
of the first, values from each declaration and two original `::` expectations.
Additional fixtures cover same-spelling nested binders, repeated aliases,
explicit imports, dependent motives, recursive IH syntax and the original
Acc/QuickSort/common-proof/Sorted source closure. Repeated token round trips
alone qualify syntax recovery; they do not qualify the completed compiled
artifact round trip or the correctness of a theorem.

The artifact96 qualification additionally exercises three compiled/source
cycles, native imports, zero/half/last-step source replay and native work
resumption. Original Acc/helpers/QuickSort execution is checked separately.
An actual QuickSort `[true,false,true]` result is confirmed equal to
`[false,true,true]` before and after three compiled/source cycles, with a false
empty result rejected. This is a concrete equality, not the general Sorted
theorem or the unfinished automatic function-graph/content proof work.
