# QuickSort Sorted admission prototype

The Native claim rule reuses successful root alpha comparisons within each
verification handle. The existing comparison establishes every cached result.
Only exact pairs of owned immutable nodes enter the table. The table is bounded,
is cleared on collection epoch changes, and is freed with the verification.
The premise DAG, checkpoint format, contraction sequence and Native rules stay
the same. The prototype does not serialize the table.

The trial is a patch against the existing verifier. The Makefile applies it
without fuzz into the private build directory. Use a separate `BUILD` path
for each configuration. The `cert-profile` target runs the ordinary Native
checker with timing for exact alpha pairs. Build the same target from
[`cert_profile.mk`](../ir_rewrite_probe/cert_profile.mk) for the baseline.

The [Sorted plan](../../../doc/2026-12-11-QUICK-SORTED-CERTIFICATE-COMPLETION-PLAN.md)
records the proof gate and measured results. The prototype is unaccepted.
`make -f src/prototype/quick_sorted_admission/Makefile check-claim-reuse`
compares the same two claim nodes with the original and optimized verifier.
It also exercises separate handles, collection between claims,
bound-versus-free binder mismatch, and distinct nominal origins.

`source_boundary.py` checks a published theorem with the independent checker.
It projects both the original source and the artifact through the ordinary
reader, recompiles the recovered program, checks the result, and compares
the second projection. Pass the compiler, checker, reader, original source,
artifact, and a new work directory as positional arguments. Use `--provider`
for the original compiled dependency. The verifier receives the artifact
alone. Command logs and input hashes are saved in the work directory.
With `ir-compile-checkpoints`, pass `--rebuild-save-every` to keep a separate
checkpoint during recompilation of the recovered source.

`retain-intern-slot.patch` records a separate Core experiment. A matched
source sample produced identical checkpoints with little timing difference.

The `ir-compile-checkpoints` target combines the Native comparison cache,
same-capacity Core index reuse, and owner lookup shared along the function
prefixes of a demanded application. It also adds an opt-in boundary for long
source runs. Pass `--save-every steps checkpoint.a` before the ordinary compiler
arguments and use a separate path for the final result. It saves pending
states with the existing artifact writer while keeping a single live
verification handle. Opening a saved checkpoint in a later process still
uses the ordinary replay validation. Each in-process boundary consumes one
validation observation from the supplied `--fuel` budget.

`make -f src/prototype/quick_sorted_admission/Makefile check-checkpoint-compiler`
checks the checkpoint bytes against ordinary compilation, reopens the
published checkpoint after terminating the compiler, and exercises
validation exhaustion and write failure.

`reuse-term-index.patch` retains capacity demonstrated by the previous
collection interval and reuses the current array when the selected capacity
matches. The target applies the patch without fuzz to the Core source in the
private build directory. The
[collection evidence](../../../doc/evidence/2026-11-07-recursive-function-graphs/quick-sorted-term-collection-2026-12-12.json)
records the observed table sizes, matched checkpoint bytes, and CPU and
resident memory measurements.

`make -f src/prototype/quick_sorted_admission/Makefile check-demand-spine`
compares the original and trial compute drivers on weak-head demand with
divergent unused arguments and a rule that selects one operand at its
registered arity.

`retain-demands.patch` carries a selected path across contractions in a
live weak-head verification. A rule can supply a read-only readiness test
and a stable recovery term. The driver resumes the parent in priority order
as soon as its test passes. It rebuilds the ordinary residual at every
contraction and roots any recovery terms retained only by the path. The
saved format and independent checking continue to use the ordinary residual.

Build the trial in a private copy with the existing optimized engine and
source120 front end:

```sh
stage=$(bash src/prototype/quick_sorted_admission/stage_retained_demands.sh)
make -f "$stage/src/prototype/descriptor_subject/import_references/Makefile" all
```

`retained_demands_test.c` compares each contraction against the same driver
without path retention. It exercises a reducible ready result, outer-first
readiness, collection of abandoned terms, recovery, blocking, and faults.
