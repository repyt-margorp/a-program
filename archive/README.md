# Archived Implementations

- `2026-12-12-before-pointer-roundtrip/` preserves the runnable structured
  compiler and its prototypes before the pointer compiler was restored.
  [Build and verification record](2026-12-12-before-pointer-roundtrip/ARCHIVE.md)
- `2026-10-31-ir-rewrite-before-structured-artifact/`: a verified file-for-file
  copy of the current IR rewrite, including local edits, before separating
  structured `.a` artifacts from human `.p` source. `ARCHIVE.md` and
  `MANIFEST.json` describe the snapshot; the active source remains in `src/`.
- `2026-10-25-pre-ir-rewrite/`: preceding pointer implementation, tests and older
  prototype trials, moved with local edits preserved at the user's request.
  Its `ARCHIVE.md` describes the retained build.
- `2026-10-17-pointer-core/`: earlier frozen restart baseline; retained unchanged.

- `legacy/`: the previous compiler, moved without source changes from commit
  `2f16becdb01bff9d54202930cf2a467b477b47af`. Its original `src/prototype/`
  layout and root Makefile are preserved inside that directory. The current
  compiler's compatibility tests read its `.p` fixtures, not its C implementation.
- `pointer-experiments/`: historical trial patches, not part of the active build.

Use root `make` for the current compiler in `src/`. Old commands/documents refer
to their original revision; this archive does not promise that every historical
integration script runs in its new location. For the complete earlier checkout,
use tag `old-version/2026-09-14-main`; the archive above is a later source snapshot.

No archived code is silently promoted or linked. Keep this tree unchanged except
for an explicitly requested archival correction.
