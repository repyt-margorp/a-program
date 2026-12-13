# Pending Residual Profiler

Diagnostic client of the existing computation driver. It loads a saved
compilation workspace inertly, extracts its descriptive residual, and profiles
a bounded number of contractions. Owner callbacks are forwarded unchanged.
The input is never written and no checked result or certificate is published.

This deliberately skips checkpoint validation for diagnosis. Its output grants
no proof authority and cannot replace a compiler continuation. In particular,
the opaque verifier's checked-result index and governed identity replay are
not reconstructed. Counts describe this diagnostic run, not production timing.
Repeated demanded operands alone do not establish repeated semantic work.
Schema-request wrappers additionally count repeated exact context/environment/
family triples within one graph epoch. They never reuse query results. Linker
wrapping observes external calls, so these counts do not cover calls resolved
inside the defining compilation unit and cannot prove whole-run uniqueness.
Zero contractions provide a descriptive compilation-row frontier without
traversing source/proof bodies. Callback timings are inclusive and may overlap.

Build with `make -f src/prototype/pending_profile/Makefile`, then invoke
`build/pending-profile/pending-profile saved.a contractions`.
An optional third argument saves an untrusted diagnostic bundle containing only
`residual` and the last rejected owner term, when one was observed. This output
contains no admitted assurance and is not a compiler checkpoint.
Use only as an isolated prototype; it is absent from the default build.
