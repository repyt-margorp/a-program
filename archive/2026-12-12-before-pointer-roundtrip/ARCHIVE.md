# Structured Artifact Compiler Snapshot

This snapshot preserves `src/compiler/` and the associated prototypes and
examples at the December 12, 2026 switch to the pointer compiler. The base
revision is `35638830ec6d51fe80b7708349afc3b652f538f8` plus the local source
and test tree. The root Makefile is the original structured compiler entry.

```sh
make -f archive/2026-12-12-before-pointer-roundtrip/Makefile \
  BUILD="$PWD/build/archive-2026-12-12" all check-compute check-checkpoint \
  check-source-cli check-quicksort-helpers
```

The snapshot passes the command above, including QuickSort helper evaluation,
independent verification, and exact saved-work replay. The archived prototypes
include the live dependency retention experiment. It reproduces the original
3,450,000-transition pending Sorted checkpoint byte for byte. Independent Native
checking completed for the stored `quick_sorted` definition and its prerequisites.
Full source compilation through the authored `quick_sorted ::` was pending at
the switch. The saved source round-trip plans and evidence describe its scope.
The in-flight replay stopped at the switch. The previously published 96 million
transition checkpoint remains in the workspace at
`build/archive-2026-12-12/resume/source-96000000.a`.
