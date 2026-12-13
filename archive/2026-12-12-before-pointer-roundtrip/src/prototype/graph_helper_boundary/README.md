# Graph Helper Boundary Comparison

Historical comparison experiments, 2026-11-08. The source109 baseline and
trials143/147 remain comparison controls. The later staged-observation change
has been integrated as source110 after scoped qualification; this directory
is not part of the default build.

- `code_shape.patch`: accepted source109 to trial143; decide exposure from
  normalized projected code, retaining private nested planning registries.
- `typed_history.patch`: trial143 to trial147; follow linked native typing
  premises and actual/formal mappings, and preserve partial-call planning data.

The three patches describe the source109 baseline through trials143/147 to
the integrated source110 tree. Apply them in order to the pinned source109
snapshot with `patch -p1`. To recover that baseline from the pinned source110
tree, use a separate copy and reverse the three patches in reverse order.
Build an inspected copy with its own Makefile and a separate `BUILD` path.
The exact baseline, patches, binaries, source examples, results and limitations
are pinned in
[the comparison evidence](../../../doc/evidence/2026-11-07-recursive-function-graphs/helper-boundary-comparison.json).
See P5/P6 of [the active plan](../../../doc/2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md)
for the design decision and adoption gates. These experiments do not establish
complete QuickSort proof support or final E5/E6 qualification.

Trial147 passes 12 of 13 focused positive examples. A forwarding wrapper with
`copy := n; helper copy;` still stops at native bind sequencing. This is an
explicit adoption gate: the staged typed-computation view must handle it through
common computation before this trial can enter the accepted implementation.

The continuation prototype is in `staged_observation.patch` (apply after
`typed_history.patch`). It replaces the per-call history cursor with paired
executable/observation projections in one descriptor traversal. Common
normalization now handles the sequenced wrapper; case/IH metadata stays outside
beta. Trial151 adds boundary CLI and three allocation-fault/resume probes.
The complete scoped O2 and changed-path SAN checks passed before integration;
remaining existing SAN regression checks remain live. See
[the live evidence](../../../doc/evidence/2026-11-07-recursive-function-graphs/typed-observation-progress.json).

The exact 16-file integration and 392 production-input pins are recorded in
[the integration evidence](../../../doc/evidence/2026-11-07-recursive-function-graphs/typed-observation-integration.json).
The earlier per-call cursor and normalized-shape alternatives are superseded.
