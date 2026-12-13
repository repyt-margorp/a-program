# Descriptor subject diagnostics

Unaccepted controls for the subject-only native claim rejection in the
QuickSort graph-content proof. Plain type-indexed List motives, captured
families, graph motives, omitted leading graph parameters and recursive graph
content proofs are tested separately. Passing controls are not reproducers of
the original rejection or substitutes for its complete theorem.

The rejected claim's kind, context and classifier match exactly. Its subject
is `RETURN(List A)` while the recorded native premise still applies the List
factory to `A`. Ordinary computation reduces the latter in two contractions.
The claim is inside permutation-family formation (`nil/keep/swap/compose`).
Its producer still needs localization; strict native checking remains intact.

`normalization_probe.c` intercepts external normalization requests and stops
at the first input containing an inferred descriptor. The initial4M source
contractions produce a pending diagnostic checkpoint without a trigger. That
does not cover later source work or calls internal to the conversion module.

`normalization_step_probe.c` intercepts normal-form computation steps, including
conversion-internal requests, and also detects exact native claim terms. Both
probes save only the untrusted input syntax and exit86 on capture, or87 on a
diagnostic failure. They publish no accepted result after a trigger. Set
`IR_NORMALIZATION_INPUT` to the capture path. Use this Makefile with a separate
absolute `BUILD` path and debug symbols/non-PIE flags for caller inspection.

The diagnostic4M checkpoint is not credited as practical compilation progress.
The unchanged source116 compiler continues the separate full Sorted run and
standalone QuickSortAcc graph control. Pins and result locations are recorded
in `doc/evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json`.
