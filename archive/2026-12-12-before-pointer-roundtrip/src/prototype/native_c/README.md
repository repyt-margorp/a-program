# Native C Lowering Prototype

This unaccepted downstream client prepares the native-C work in P7 of
[the active artifact plan](../../../doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).
The original Sorted continuation remains the primary work; this prototype does
not qualify E6 merely by inspecting an export or emitting a small example.

Current status: fresh native admission, one executable model shared by
inventory/emission, and C functions with a lazy target runtime are implemented.
Initial identity, map and two-argument positive-position controls execute.
The actual QuickSort export emits 476 expression functions and sorts fresh
empty/duplicate/reversed/mixed inputs in a standalone executable. These are
[initial execution results](../../../doc/evidence/2026-11-07-recursive-function-graphs/native-c-first-execution.json),
not completed E6 qualification. The subsequent full prototype160 O2/SAN scope
passes 350 numeric inputs, 15 native-reference cases and 2,945 model/target
allocation failures per configuration, with negative, deterministic emission,
source-free and I/O controls. Prototype161 additionally cleans up failed
frontend initialization and passes 395 selected frontend allocation failures
per configuration. See
[execution qualification](../../../doc/evidence/2026-11-07-recursive-function-graphs/native-c-execution-qualification.json).
Full original proof and final delivery gates remain open. The earlier
[inventory](../../../doc/evidence/2026-11-07-recursive-function-graphs/native-c-inventory.json)
is preserved as historical evidence.

Agent design within the active task: admit every native module obligation before
selecting a closed export. Classify executable Lambda/CBPV/datatype nodes using
the current native owners. Keep nominal seals and binder identities distinct;
use the shared branch/positive-position descriptions for recursive fields.
Analysis allocations belong to a temporary graph borrowing the input owner's
vocabulary, with no changes to source terms, native rules or the artifact wire.

The target uses C functions, closures and lazy operands. It contains no
Core/type/proof graph interpreter, artifact loader or source compiler. Unknown
reachable runtime owners must fail explicitly. Typing operands may be omitted
only where the corresponding native computation does not evaluate them. Acc
proof values used by the program remain ordinary runtime data/functions.

The entry gate is actual admitted QuickSort on new inputs, with native target
calls and no host sorter or embedded expected answers. Differential, nominal,
unsupported-owner, allocation/I/O and sanitizer checks remain required. Archive
structural lowering informs the design; its old Oracle runtime and fixed native
Acc body products are not silently treated as current generated code.

Build with `make -f src/prototype/native_c/Makefile`. Inspect with
`build/native-c/native-c-inspect input.a export`, or supply an additional C
output path to emit. The supported standalone numeric ABI is a unary function
from a nominal `List Nat` back to that same type, with the explicit
`nil`/`cons` and `zero`/`succ` constructor roles. Type and capture equality is
checked before choosing this representation; equal-shaped declarations do not
become equal families. Currently reachable code/observation/build or unknown
runtime owners fail emission explicitly.

Compile the emitted file with `target.c` and this directory on the include
path. The generated program takes natural-number arguments and prints its
computed list. Its optional `--alloc-limit count` is a target allocation-fault
probe. The frontend reference mode uses the existing common computation driver
and native equations for differential checks; it is not linked into generated
programs.

`tests.py` runs the execution/reference/negative/resource suite; its `--san`
option sanitizes generated programs too. `native-c-model-fault` builds the
description-only exhaustive allocation probe. `native-c-fault` links the real
frontend entry to the repository's existing allocation wrapper;
`frontend_faults.py` checks early/late/distributed failures and atomic retry.
These test clients are absent from generated executables.
