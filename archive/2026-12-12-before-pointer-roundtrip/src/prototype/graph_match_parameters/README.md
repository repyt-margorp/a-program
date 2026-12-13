# Uniform Match Parameter Completion Trial

This comparison patch records the now-integrated change from Native81/source110
to source112. Its baseline is the 392 input pins
in `doc/evidence/2026-11-07-recursive-function-graphs/typed-observation-integration.json`.
The active implementation already contains this patch. Reversing it with
`patch -R -p1` reconstructs its pinned source110 baseline; do that only in an
isolated copy. It changes no Core, native rule or wire format. Scoped
qualification and integration are pinned in
`doc/evidence/2026-11-07-recursive-function-graphs/match-parameters-integration.json`.

The datatype owner shares its existing uniform leading constructor/index test
between namespace construction and source match completion. The actual checked
fiber supplies omitted parameters; Core abstraction completes the explicit
motive and corresponding branch telescope. Beta at the actual parameters
recovers the authored motive. The resulting full induction must pass the
unchanged native rules. Failed construction leaves both output pointers intact.

The graph owner's optional source-view hook recognizes the archived `case0`
spelling only for the unique canonical `call` constructor under its explicit
opaque graph seal. Ordinary datatype labels do not gain a positional alias.
Canonical native schemas and callable origins remain unchanged.

The unchanged original comparator proof and canonical control pass independent
old Native81 checking. Generic one/two-parameter and multiple-constructor
controls pass actual result equality; wrong indices, labels, duplicate aliases
and wrong proof bodies reject. New controls also cover exact source-deleted
replay, three source cycles, an artifact-only client and 134 allocation failures
with retries. The same nine broader scoped O2/SAN groups now pass. The original
full prefix through `partition_ordered` now compiles and passes
independent old Native81 admission of every obligation. The remaining original
QuickSort Sorted/content proofs and final E5/E6 qualification remain open. A
constructor-valued captured comparator argument still
rejects the short source motive while its explicit full-form control compiles.
Keep this limit explicit; do not claim complete computed/captured refinement
support or infer source/value identity from an untyped body shape.

Temporary candidate Makefiles redirect existing Python tests to their repository
paths solely for example lookup. The patch retains ordinary `$(ROOT)` paths.
Frozen archive inputs remain untouched. Production source110 was unchanged
through experimentation; the qualified 13-file change is now integrated as
source112 under the active implementation authorization.
