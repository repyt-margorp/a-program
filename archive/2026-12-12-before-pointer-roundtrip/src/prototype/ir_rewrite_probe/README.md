# IR Rewrite Proposal Probe

This diagnostic prototype reduces an explicitly selected `probe` root through
the existing source/native owner rules. It does not validate the original
source checkpoint, grant authority to descriptors or replace complete source
compilation. Independently check any resulting native certificate with `ir-cert`.
It is outside the default accepted build.

`claim_compare.c` reads the first rejected `proof_claim` and its recorded
premise from a diagnostic native job. It compares the four sequent fields with
Core alpha and, for the first mismatch, runs the ordinary computation driver
on both terms. The recorded premise is untrusted and no comparison admits a
certificate. `compare.mk` builds it and `compare.c` against the unchanged
source116/native81 owners in a separate `BUILD` directory. The tools emit only
untrusted comparison roots; the accepted native claim rule stays unchanged.

`trace.c` records the demanded semantic-owner operations for one common-engine
step of an untrusted `probe` root. It is used to locate work inside the actual
pending partitionLower request, without changing native rules or accepting the
checkpoint's claimed progress. Its emitted descriptor remains untrusted.

`checkpoint_inspect.py` locates the full compiler request (synthesis arity five
or admission arity six), reports the pending statement and lists admitted names.
Its optional `--prefix` export retains every admitted statement obligation,
including required/imported ones. Check that untrusted artifact with `ir-cert`
before relying on any projection or helper result; inspection alone supplies
no authority and does not establish complete original-source acceptance.

`checkpoint-roots` counts the Core nodes reachable from a loaded source
checkpoint using ordinary graph collection. It also counts the nodes
reachable from the certificate, policy, creation strategy, and source
presentation. The difference describes the saved residual before replay.
Later live computation can share those nodes. The probe publishes counts
and does not run compilation or admit a certificate.

`diagnose.c` profiles bounded source-residual computation and exact certificate
reuse. Link it with `-Wl,--wrap=ir_alpha_equal`. `IR_DIAG_STEPS` sets the public
contraction budget; `IR_DIAG_IDENTITY=1` enables a diagnostic root-only identity
guard. Both paths retain the ordinary different-root alpha algorithm. Compare
equal-budget residual bytes; neither output is an accepted compilation.

The tool mirrors the pinned private result-index layout to give the common
engine the same derived lookup used by an opaque verification handle. This
avoids attributing a missing diagnostic acceleration to production. Completion
counters observe successful kernel IR commits and then count later requests
for exactly those certificate nodes. An optional plain `certificate` root is
still untrusted and requires fresh native checking. The tool supplies no
logical assurance or registry authority.

Optional `IR_DIAG_STRUCTURAL` instrumentation additionally requires linker wraps
for `ir_substitute`, `ir_free_occurs` and `ir_proof_find`. It forwards every call
unchanged and measures calls inside owner callbacks only. Substitution repeats
count exact single-binder term/binder/value keys; occurrence repeats count exact
term/binder keys. Proof-search repeats count roots only, not identical queries.
Timings are inclusive and may overlap. These are diagnostic traversal counters,
not persistent caches or proof acceptance data.
Owner buckets also report newly interned terms, distinguishing graph growth
inside a callback from traversal time. Driver reconstruction allocations are
outside these per-owner counts.

`compare.c` locates differences through the actual Core alpha and substitution
operations. It opens paired lambda bodies at a common fresh variable and emits
untrusted difference/ancestor terms; it supplies no equality rule or assurance.
`observation_case.p` and `observation_type.p` are small diagnostic source inputs.
Multi-step `trace.c` runs use `IR_TRACE_STEPS` and retain every logical-failure
term, including failures consumed by source alternatives. The saved failures
are diagnostic code, never admitted certificates. Keep collection disabled for
these borrowed diagnostic counters and intermediate pointers.

`alpha_cost.c` reconstructs an inert postorder DAG and measures the production
Core alpha query. Its input starts with object count, term count and two root
indices, followed by `kind a b` records: Reference uses object `a`; Lambda uses
object `a` and earlier body `b`; Application uses earlier terms `a` and `b`.
The second CLI argument is the repetition count. The reconstruction checks exact
interned-node count; object owners/payloads have no role in structural alpha.
This benchmark supplies no typing or equality evidence. The captured original
context input, baseline-to-candidate patch and source pins are retained in
[`2026-10-30-alpha-scope-reuse`](../../../doc/evidence/2026-10-30-alpha-scope-reuse/verification.json).
An optional fourth argument selects substitution instead: append the target
object index after the term records; the two roots are then input/replacement.
The actual Sorted substitution sample and resource comparison are recorded in
[`2026-10-30-substitution-scope-reuse`](../../../doc/evidence/2026-10-30-substitution-scope-reuse/verification.json).

`graph_schema_case.p` and `graph_eta_case.p` are handwritten ordinary datatype
probes, not an automatic `@f` implementation. The latter includes graph witness
production, a selected equality derived by graph induction, and dependent
transport through Act/trr. The
[graph preflight](../../../doc/evidence/2026-10-30-substitution-scope-reuse/graph-preflight.json)
records independent O2/SAN checking and wrong-function/family controls, while
retaining automatic schema/witness generation as unfinished work.
