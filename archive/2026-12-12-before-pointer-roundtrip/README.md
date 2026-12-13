# A Program

A Program is a dependently typed language and proof-assistant implementation
under active development. Compilation, checking and execution share a term
computation framework. Pending work can be saved and resumed; stored claims
require checked evidence.

The active implementation lives in
[`src/compiler/`](src/compiler/), with its tests in
[`src/compiler/tests/`](src/compiler/tests/). Core has three constructors:
Lambda, Application and Reference. Type structures belong to local semantic
owners.

The 2026-10-31 plan separates machine `.a` graph artifacts from human `.p`
source. `ir-compile` saves the shared graph and original source
presentation in the new binary container; `ir-tool --source` recovers ordinary
`.p` with original names and expectations. Initial compiled/source cycles and
an actual QuickSort result equality pass in O2/ASan/UBSan. Compiler, reader and
Solve output defaults to the binary container. `ir-tool --dump` provides an
explicit diagnostic text view.
A copy of the current implementation is retained in
[`archive/2026-10-31-ir-rewrite-before-structured-artifact/`](archive/2026-10-31-ir-rewrite-before-structured-artifact/).

The preceding pointer implementation, its tests, local edits and older
prototype trials are preserved under
[`archive/2026-10-25-pre-ir-rewrite/`](archive/2026-10-25-pre-ir-rewrite/).
[`src/handmade/`](src/handmade/) remains separate user-authored work.

## Build and Try

Use a C11 compiler, Make and Python 3 for the tests:

```sh
make
build/compiler/ir-compile examples/type-infer-and-check/level0/02_dependent.p /tmp/example.a
build/compiler/ir-cert /tmp/example.a main
build/compiler/ir-tool --source /tmp/example.a /tmp/recovered.p
```

The build produces four independent clients:

- `ir-compile`: compile source or resume a saved compilation request.
- `ir-solve`: check and advance work in an artifact.
- `ir-cert`: independently check a native certificate root.
- `ir-tool`: read and write source/artifacts without advancing computation.

`make -f src/Makefile` and `make -f src/compiler/Makefile` use the same build.
Set `BUILD=/absolute/path` to build for a script that uses its own output
directory. `make check`
runs the current test suite; individual `check-*` targets are also available.
Build outputs go under `build/compiler/` by default.

## Status and Contracts

The move into `src/` changes the active layout and default build. It does not
mean the full language replacement is complete. Positive function-recursive
datatypes and original Acc/accessibility source have pinned verification,
including actual finite results and source/native replay.
Original-source QuickSort has pinned thirteen-case execution and replay
verification. The original actual-result universal Sorted theorem now passes
native80/source84 compilation, O2/ASan/UBSan checking of all obligations and
exact source-free replay. Public API and Bool/Nat/rejection controls also pass.
Ordinary `@f` constructs indexed function graphs for returning leaves,
opaque total/pure parameters and nonrecursive cases over ordinary or generic indexed inputs,
with direct dependent Pi argument telescopes.
Direct total/pure calls to function parameters retain explicit result and
callee-graph premise fields, including calls within branches.
Returned callable values retain their CBPV boundary. Aliases, independent
construction origins, dependent scopes, native imports and source recovery have focused
checks, including dependent index refinement, nested cases and graph soundness. Fixed-index and recursive
graphs, helper-call traces, content proofs and archived parity remain open in the
[active implementation plan](doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).
General HOTT coherence, effects and the independent C backend also remain
unfinished. Existing examples include historical language features outside the
current supported fragment.

See the [implementation guide](src/compiler/README.md),
[active implementation plan](doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md) and
[historical semantic contract](doc/2026-10-17-IR-REWRITE-SEMANTIC-CONTRACT.md) for exact
boundaries and pinned verification evidence. Authored `::` expectations and
provisional compiler `:::` assurances remain distinct. Imports use `#import`.
