# Dependent type-code choice experiment

Unaccepted source117 extension of the source116 constructor-refinement trial.
The selected discriminant may occur in the result type. A constant-universe
choice captures that discriminant without refining its domain; the explicit
`self_witness.p` therefore rejects on source116. An ordinary conditional
type-code function already proves the same statement with Native81.

The existing index-function builder now also constructs a dependent result
motive. Its branches return functions over the remaining index telescope and
the discriminant. The chosen function is applied to those actual values before
the original result type is used. Constant and dependent choices share one
branch-construction loop, Core substitution and the ordinary computation driver.
This adds no Core operation, Native rule, assumed equality or source syntax.

The original scrutinee family may have dependent indices. The constructor
pattern's own family must currently have an empty index signature for this new
path. Existing paths remain available for other patterns. Five focused controls
independently admit in O2 and SAN: a self-dependent result, an additional index,
a dependent index domain, a constructor field and a captured prefix before the
selected index. Five semantic negatives reject while retaining previous output.
Every positive has exact source-deleted replay and three ordinary source cycles;
the artifact-only client and stale-policy rejection/fresh reconstruction pass.
All229 allocations in the reached refinement builders have failure/retry
coverage in both configurations. These results do not establish automatic
graph generation or repeated/computed-index support.

Build with this Makefile and a separate absolute `BUILD` path. Source116 inputs
and binaries remain unchanged. Source117 pending policy is distinct; completed
Native81 facts retain independent admission. The prior constructor/nullary,
five affected context and helper-boundary consumer groups also pass O2/SAN.
The experiment remains unaccepted. Detailed pins and reports are linked from
`doc/evidence/2026-11-07-recursive-function-graphs/constructor-index-trial-progress.json`.
