# Pre-IR-Rewrite Archive

Archived on 2026-10-25 at the user's explicit request. The preceding pointer
implementation, tests and older prototype trials were moved here with their
file contents unchanged, including pre-existing local edits and untracked
trials. Copies of the preceding root README, build entry, agent policy, coding
style and examples retain their original content.

The active IR rewrite is at `src/ir_rewrite/` relative to the repository root.
The source move is not a claim of complete replacement capability. Historical
prototype trials in this archive were not adopted into the active code.
`src/handmade/` remains at its original live location.

To build the archived compiler from the repository root:

```sh
make -f archive/2026-10-25-pre-ir-rewrite/Makefile BUILD=/tmp/a-program-archived-pointer
```

Its source-local build also provides the historical unit-test targets. Scripts
that address other historical trees may require their original external fixture
locations; they are not part of the active default build.

The transition manifest and content hashes are recorded under
`doc/evidence/2026-10-25-layout-transition/` in the repository root. Do not modify
archived implementation files while developing the active IR rewrite.
