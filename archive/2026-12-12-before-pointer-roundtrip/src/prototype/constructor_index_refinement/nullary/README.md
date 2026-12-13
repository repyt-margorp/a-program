# Zero-ambient constructor refinement experiment

Unaccepted source116 alternative of the parent source114 trial. The original
`partition_content_steps` fails in the nil-only `sized_contents` elimination.
The minimal `../nullary_pattern.p` also rejects on source114. The candidate
removes the guard requiring at least one dependent ambient argument for a
constructor-index type-code motive. It checks the actual fiber before using
its judgement kind to supply the ordinary computation-type boundary that a
nonempty Pi telescope would otherwise provide. Native rules, index defaults
and original theorem bodies do not change.

The guard-only source115 experiment is reconstructible from
`guard_only_source115.patch`. It did not complete the explicit control:
quoting the raw value-type fiber directly rejected at `proof_u_v1`.
The unhinted control can infer a constant `P nil` result, so its later
dependent `P ys` expectation is not a sufficient motive-inference requirement.
`../nullary_explicit.p` isolates the required dependent motive.

Build with this Makefile and a separate absolute `BUILD` path. Parent source114
implementation files and qualified binaries remain unchanged. This experiment
does not establish the cause until the control and original source pass; it
does not grant production promotion or reuse incompatible pending work.
