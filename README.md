# A Program

A Program is a dependently typed language and proof assistant. Its active
pointer compiler uses a shared scheduler for source checking and computation.
The implementation lives in [`src/compiler/`](src/compiler/) and its tests
live in [`tests/`](tests/). [`src/handmade/`](src/handmade/) is separate work.

## Build and check

Use a C11 compiler and Make. The source round-trip test also uses Python 3.

```sh
make
build/pointer/pointer-check examples/07_add.p
make check-generic-sorted check-source-roundtrip
```

The root Makefile, `src/Makefile`, and `src/compiler/Makefile` use the same
active compiler. Set `BUILD=/absolute/path` for a separate build directory.

## Recover source from an artifact

```sh
build/pointer/pointer-check --save /tmp/add.a examples/07_add.p
build/pointer/pointer-check --source /tmp/add.a > /tmp/add.p
build/pointer/pointer-check --save /tmp/add-rebuilt.a /tmp/add.p
```

`--save` stores recomputable program inputs. For a source root it also retains
the authored text, including names, imports, and `::` expectations. `--source`
checks the retained text against the image's saved syntax before writing it.
Use the same provider and source options when recompiling. The ordinary
`--load` and Solve path still reads `APGSRC70` images. Source projection needs
a retained view from a new save.

The [active plan](doc/2026-12-12-POINTER-SOURCE-ROUNDTRIP-PLAN.md) records the
baseline and round-trip requirements. The [structured-artifact compiler](archive/2026-12-12-before-pointer-roundtrip/ARCHIVE.md)
remains runnable from its archived Makefile. The
[original pointer baseline](archive/2026-10-25-pre-ir-rewrite/) stays frozen.
