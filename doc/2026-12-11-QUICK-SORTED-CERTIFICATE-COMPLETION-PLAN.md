# QuickSort Sorted Certificate Completion

## Problem List

1. P1. Finish the original generic `quick_sorted` theorem with independent Native verification.

Date: 2026-12-11 (JST). Archived on 2026-12-12. See the
[active pointer plan](2026-12-12-POINTER-SOURCE-ROUNDTRIP-PLAN.md).
Baseline: HEAD `35638830ec6d51fe80b7708349afc3b652f538f8` and the pinned local
source120 prototype. This is the work list for the `quick_sorted` portion of
[P6 / E5f](2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).

## P1. Finish the generic theorem

### Subjective (User)

- 2026-12-12, current chat, English paraphrase: preserve this compiler as a
  runnable archive, then continue development on a copy of the previous
  two-second implementation. Prioritize source round-trip and preserve speed.

- 2026-12-12, current chat, English paraphrase: reconsider whether the
  archived implementation that checks `quick_sorted` in about two seconds
  is sufficient, provided the `.a -> .p -> .a` round-trip property is kept.
  The user raised this as a possible direction.

- 2026-12-12, current chat, English paraphrase: implement the correction
  that retains selected dependencies and parent readiness conditions across
  contractions.

- 2026-12-12, current chat, English paraphrase: explain why the engine
  repeatedly rediscovers an already selected dependency. The user questions
  retaining this work because it appears redundant once the dependency is chosen.

- 2026-12-12, current chat, English paraphrase: carry over the old
  demand-driven computation model. A program's named Lambda and Apply nodes
  should compute only work requested by a consumer, once its dependencies
  are ready. Greedy evaluation of the whole term can diverge. This principle
  applies to both theorem proving and ordinary program execution.

- 2026-12-12, current chat, English paraphrase: evaluate the old and current
  verification algorithms, including measured redundant work. Use that
  comparison to choose and implement the direction for the correction.

- 2026-12-12, current chat, English paraphrase: correct the overhead found
  in `quick_sorted` checking after evaluating redundant work and comparing
  the runtime with the previous type checker.

- 2026-12-11, renewed goal, English paraphrase: implement the plan using
  A Program's own theory and shared staged computation for compilation,
  type checking, and execution. Prefer a common representation and algorithm
  over migration shortcuts. Verify the completed implementation and push
  main after the full goal qualifies. This theorem remains the current
  milestone of the parent plan.

- 2026-12-11, current chat, English paraphrase: prepare a concrete
  implementation plan to get the current `quick_sorted` theorem through
  the compiler.

- 2026-12-11, current chat, English paraphrase: continue the correction under
  this plan and keep the codebase clean as the implementation proceeds.

- 2026-12-11, current chat, English paraphrase: repeated local changes made
  the implementation target hard to follow. Write the agreed next milestone
  as a Markdown plan under `doc/` and implement it. Focus on getting the
  original generic `quick_sorted` theorem through compilation and verification.

### Objective (Code)

- 2026-12-12 synthetic control at HEAD `35638830` with local `compute.c`
  SHA-256 `4cad7d5430a9ff434656aa5012d870b4adb167e17a7d403df0f72bd2daaed1a6`.
  Four child contractions invoked the parent five times. The parent
  consumed an intermediate result that itself still admitted a reduction.

- 2026-12-12 archive comparison at HEAD `35638830` with the local archive
  and compiler pins. `pg_synthesis_work_request_key` finds an existing job
  by role and exact operands, including resolved operands for supporting
  roles. `pg_synthesis_subscribe` attaches consumers to pending jobs and
  `pg_synthesis_advance` runs the ready queue. The archived alpha comparator
  still allocates a comparison per non-identical pair. A fresh strict O2
  build passes `check-generic-sorted`. The archived theorem with its provider
  passed six times, at a wall-time median of 1.95 s and 601,644 Solve steps.
  Saving and loading its completed image also passed. These local timings
  use the archived input and Solve counter. See the
  [comparison evidence](evidence/2026-11-07-recursive-function-graphs/quick-sorted-verifier-comparison-2026-12-12.json).
- In the current source compiler, elaboration builds a proposed sequent and
  its certificate. `compile_synth_v1` then requests a Native check of that
  exact claim. `prepare` visits each shared proof premise once for this check,
  and `index_results` indexes the checked premises of the current result
  list. The shared compute driver rediscovers its demand path on each step.
  `ir-cert` admits the published certificate and sibling obligations in one
  fresh DAG. Checkpoint opening replays the recorded contraction prefix and
  compares residual and binder events before continuing. The Solve and Core
  transition counters measure different operations.
- In one matched O2 pair, both source120 compilers reached 3,450,000 Core
  transitions in `quick_all` synthesis and produced byte-identical pending
  artifacts. CPU time moved from 290.40 s to 198.54 s. Peak RSS moved from
  2,863,884 KiB to 2,897,740 KiB. The focused O2 and ASan/UBSan controls
  found one comparison where the baseline used two, with fresh handles,
  collection, free binders and distinct nominal origins checked. A nominal
  import smoke case passed source recovery, recompilation, and independent
  admission using the accepted checker. The comparison evidence includes
  the input and executable hashes for each run.
- The private accepted-compiler copy with both engine changes passes all
  112 default O2 test groups, including Acc and original QuickSort programs,
  forged claims, exact replay, and allocation failure controls.
- The demand-spine trial carries owner lookup along an application's
  function prefixes for one contraction. A focused fixture leaves all
  40,000 divergent arguments of a neutral head untouched. A second request
  reduces its selected argument, dispatches the now-ready prefix at its
  own arity, and returns in two contractions while leaving the other
  arguments alone. The original and trial pass both controls in O2 and
  ASan/UBSan. The O2 time for the synthetic neutral spine is 2.117 s with
  the original driver and 0.009 s with the trial. In the matched source120
  pair with both earlier optimizations enabled, the 3.45M checkpoint is
  byte-identical and CPU time is 143.30 s and 143.18 s. The affected existing
  compute, verifier, collection, checkpoint, memory, source CLI, and
  QuickSort helper groups pass in O2.

- The prior source116 run independently verified its prefix through
  `quick_all`. The [source120 checkpoint](../build/prototype/structured-artifact-20261121/sorted120-import-references.json)
  saved after 64,000,000 steps is in Native admission for `quick_sorted`.
  Its input includes the subsequent `quick_correct` declaration. The new
  [theorem input](../build/prototype/structured-artifact-20261211/quick-sorted/through-quick-sorted.p)
  ends after the authored `quick_sorted ::` assertion. The older checkpoint
  supplies a diagnostic frontier for a different source request.
- Extracted and pinned the stored `quick_sorted` descriptor. Both
  instrumented runs reached
  1,500,000 Native transitions. The baseline took 142.81 seconds, including
  109.68 seconds comparing exact root pairs it had already seen. The trial
  took 41.14 seconds over the same interval. Details and input hashes are in
  [the measurement record](evidence/2026-11-07-recursive-function-graphs/quick-sorted-admission-2026-12-11.json).
- The trial passed the focused verifier, conversion, collection, checkpoint,
  certificate and definition checks in O2 and SAN. Each configuration resumed
  three checkpoints from the original compiler and reproduced the same
  Native-admitted artifact byte for byte.
- Both the trial and the unmodified Native checkers independently accepted
  the extracted candidate in exactly 13,801,743 transitions with an empty
  context. In the 2026-12-11 22:02 JST observation, the pinned source compiler
  was still using one CPU after about 81 minutes, with about 9.3 GiB resident
  memory. The [source run](../build/prototype/structured-artifact-20261211/quick-sorted/theorem-gate.json)
  had emitted neither a compiled module nor a checkpoint. The
  [round-trip run](../build/prototype/structured-artifact-20261211/quick-sorted/theorem-roundtrip.json)
  was waiting for compilation and independent Native verification.
- 2026-12-11 continuation: the prior source process and its watcher were
  absent, and the requested output path had no artifact. Started a separate
  [8,000,000-transition run](../build/prototype/structured-artifact-20261211/quick-sorted/bounded-source/source-8000000.json)
  with identical source, provider, and compiler hashes to obtain a first
  checkpoint for the truncated input. Read-only samples between about
  2.7 and 3.4 million transitions advanced through term interning in
  reconstruction and graph collection. The samples do not isolate the
  eventual `quick_sorted` admission cost.
- 2026-12-12 result at the same pinned revision and inputs. The 8M run
  saved a 219,314,405-byte checkpoint after 804 seconds. Read-only inspection
  identifies synthesis of `quick_all`. A diagnostic 4,096-transition
  sample from that frontier measured 662,860 owner callbacks, mostly
  dispatching demanded operands, and 2,452 exact repeat operands.
  This run bypassed checkpoint replay and supplies no checking evidence.
  The [next bounded run](../build/prototype/structured-artifact-20261211/quick-sorted/bounded-source/source-24000000.json)
  replayed the 8M prefix and published a 452,407,930-byte checkpoint after
  16M new transitions. The admitted row count advanced from 158 to 159.
  The next row is assertion elaboration, which corresponds to the authored
  `quick_all ::` immediately after the completed definition.
- 2026-12-12 the [Core interning trial](../src/prototype/quick_sorted_admission/retain-intern-slot.patch)
  passed seven O2 and SAN test groups. It reproduced the exact 3.45M source
  checkpoint with a 1.2% CPU-time improvement in the matched run.
  The [source boundary checker](../src/prototype/quick_sorted_admission/source_boundary.py)
  passes an imported nominal source round-trip with both compilers and
  rejects a source mismatch and a pending artifact. See the
  [bounded source evidence](evidence/2026-11-07-recursive-function-graphs/quick-sorted-bounded-source-2026-12-12.json).
- 2026-12-12 the [periodic checkpoint compiler](../src/prototype/quick_sorted_admission/save-checkpoints.patch)
  passes three focused test groups in O2 and ASan/UBSan. It reproduces
  both pending and completed output bytes, validates an initial prefix
  once, and preserves the previous output on checkpoint write failure.
  A zero-fuel copy of the 8M theorem checkpoint is byte-identical.
  The [conditional continuation](../build/prototype/structured-artifact-20261211/quick-sorted/periodic-reused-index-source/result.json)
  now runs from the 24M result. See the
  [qualification record](evidence/2026-11-07-recursive-function-graphs/quick-sorted-periodic-checkpoints-2026-12-12.json).
- 2026-12-12 the pinned 24M process's first new work was sampled at
  8,260,077 cumulative transitions. Interruption after actual checkpoint
  publication passes three times per O2/SAN build,
  with byte-identical completion after reopening the saved artifact. The
  accepted reader canonicalizes the exact theorem source twice with the
  same provider and identical output. The accepted checker rejects the
  actual 8M checkpoint as a missing `quick_sorted` export. These checks are
  recorded in the same qualification record.
- 2026-12-12 the resumed source run advanced beyond 10.9M cumulative
  transitions. In four consecutive sampled collection epochs, the term
  index used both 33,554,432 and 67,108,864 slots. Reconstruction was sampled
  growing the index before the next collection threshold of about 24M
  resident terms. The [matched source trial](evidence/2026-11-07-recursive-function-graphs/quick-sorted-term-collection-2026-12-12.json)
  found no speed gain from retaining the temporary traversal stack. Reserving
  term-index capacity preserved the exact 3.45M checkpoint and reduced CPU
  time from 150.8 to 142.3 seconds. Peak RSS rose from 2.73 to 3.23 GiB.
- 2026-12-12 same-capacity index-array reuse passed eight focused O2/SAN
  groups, periodic save and recovery checks, and a byte-exact copy of the
  8M theorem checkpoint at zero fuel. In its matched 3.45M source run, CPU
  time fell from 167.5 to 141.4 seconds and peak RSS changed from 2.73 to
  2.76 GiB. The two runs emitted identical checkpoints. The conditional
  continuation now pins this prototype for the next segment.
- 2026-12-12 the resumed process advanced beyond 22.1M transitions. A
  [reachability census](evidence/2026-11-07-recursive-function-graphs/quick-sorted-term-collection-2026-12-12.json)
  using ordinary collection found 4,529,250 Core terms in the 8M checkpoint
  outside the closure of its original certificate, metadata, and source
  presentation. The probe also passed a small sanitizer control and rejected
  a completed artifact. The same difference at 24M is 12,877,237 terms.
  Both counts describe the saved state before replay.
- A separate
  [Native check](../build/prototype/structured-artifact-20261211/quick-sorted/quick-all-prefix-24m/result.json)
  verified the `quick_all` definition and its prerequisites extracted
  from the 24M checkpoint in 8,687,860 transitions.
- 2026-12-12 the periodic continuation validated the 24M seed and advanced
  72M new transitions. Its 1,380,934,198-byte checkpoint holds 164 admitted
  rows through the original `quick_sorted` definition. The remaining row
  is Native admission of the authored `quick_sorted ::`. The
  [96M continuation](../build/prototype/structured-artifact-20261211/quick-sorted/from-96m/result.json)
  now validates that exact checkpoint and publishes intermediate states
  every eight million new transitions. Independent checking of the stored
  definition is a separate process.
- 2026-12-12 the private copy of the accepted compiler with only term-index
  reuse passes all 112 default O2 test groups after adding the original
  examples required by path-relative tests. The round-trip checker now also
  passes a nominal import case with periodic saving during rebuild. See
  [96M and regression evidence](evidence/2026-11-07-recursive-function-graphs/quick-sorted-96m-source-2026-12-12.json).
- The [verifier patch](../src/prototype/quick_sorted_admission/verify-claim-reuse.patch)
  now generates the trial source in the private build directory. The result
  is byte-identical to the previously qualified verifier. The rebuilt O2
  compiler is byte-identical to the binary running the source gate. The
  focused tests pass in both fresh O2 and SAN overlay builds.
- At HEAD `35638830` plus the current local compiler, `source_main.c` reports
  `compiled`, `validating`, `pending`, `blocked`, or `failed` separately from
  saving an artifact. `checkpoint.c` validates a saved prefix by replaying it
  and checking its reconstructed residual before advancing new work.

### Assessment

- Agent assessment, 2026-12-12. `ir_compute_step` deliberately discards
  its walk at the contraction boundary. The rule protocol describes the
  current operand and an optional failure alternative, so the live driver
  reenters the owner to discover readiness. The source compiler already has
  fixed readiness conditions for synthesis and admission, respectively a
  descriptor in argument 4 and a sequent in argument 5 (zero-based).
  Retain their live waiting state and inspect only the selected operand's
  readiness while it advances. The waiting contract expresses the result
  the parent accepts, including intermediate terms that meet its condition.

- Agent implementation decision, 2026-12-12. Carry over the archive's
  exact-key reuse within live checking work. Preserve the current staged
  computation and independent certificate admission. The measured repeated
  root comparisons are pure structural queries. Reuse successful pairs in
  one verification and collection epoch. Their exact keys preserve lexical
  scope and nominal identity. Keep the term index allocated where both
  collection intervals already require the same capacity. Combine these
  changes with periodic saves in the existing source compiler prototype.
- Agent assessment. The archive shows a viable dependency scheduler and a
  substantially cheaper proof route. Its end-to-end timing does not isolate
  the cost of the scheduler or of Native admission. Inspect demand descent
  and repeated certificate boundaries on a matched source interval before
  choosing a representation change. Keep replay validation across processes
  while saved pending work is the evidence available at that boundary.
- Agent implementation decision. Treat the requested normal form or
  judgement as the root of work. Follow only the edges the reduction owner
  requests, including declared Native proof premises. Retain the application's
  owner while walking immutable function prefixes. Each prefix still receives
  its own rule callback, and each requested argument resolves its own owner.
  The trial changes the cost of discovery within a contraction. A shared
  multi-contraction dependency scheduler remains a separate change requiring
  live evidence, equivalent execution, and compatible checkpoint replay.

- Agent assessment. Native acceptance of the extracted candidate establishes
  that the checker can verify that proof. Source compilation must separately
  produce and publish the result of the original declaration and assertion.
  The measured alpha-comparison speedup is for the candidate check. CPU
  activity and memory usage alone leave the current source phase undetermined.
- Agent implementation decision. The trial memo reuses successful alpha
  comparisons between the same graph-owned terms within one verification
  handle and clears entries at collection. Keep that trial as the measured
  baseline. Diagnose any remaining cost in the source phase actually reached,
  including prefix validation, elaboration, Native checking, or publication.
- Agent trial. During reconstruction, Core interning searches for a new
  term slot before reserving capacity and searches for it again before
  insertion. Defer the slot-reuse trial. The small measured effect leaves
  the long `quick_all` synthesis cost unresolved. Keep the pinned compiler
  for continuation. Use the observed frontier to distinguish repeated
  owner dispatch and residual reconstruction from a later Native admission.
- Agent implementation decision. Publish interim artifacts on the same
  verification handle during the next long segment. The source driver uses
  the existing replay, state snapshot, and artifact publication APIs.
  This addresses work lost to interruption and avoids replay between
  observations in one process. An actual process restart still validates
  the saved prefix. This is a scheduling aid for the original proof gate.
- Agent trial. Let collection reserve room toward its existing next
  threshold, bounded by the index capacity already reached. This targets
  the observed shrink-and-regrow pattern with the same table and
  reachability rules. The measured memory cost warrants a follow-up that
  reuses the existing index array at the same capacity after marking. The
  rebuild follows the existing allocation-free reclamation path. Use the
  measured follow-up for the next prototype segment. The improvement and
  resource comparison apply to the measured `quick_all` interval.
- Agent assessment. The saved residual is required for replay validation.
  The reachability count bounds the extra nodes it can keep live after
  replay. Measure its overlap with live work before changing post-validation
  ownership. Keep the validated next segment as the priority.
- Preserve the original type and quantifiers, including the comparator,
  relation, decision evidence, and `Acc` premise. The target remains
  `general_sorted A R output` for the original `quickSortAcc` graph result.
  Any change must use the existing staged computation and proof rules and
  preserve nominal origins and binder scope. Later `quick_correct`, graph
  content proofs, and wider HOTT work remain in P6 of the parent plan.

### Plan

- [x] Reproduce Native checking for the extracted candidate with both checkers.
  Compare matched Native transition ranges, isolate the alpha memo in one
  prototype patch, and qualify its O2/SAN checks and checkpoint replay.
- [x] Compare the archived job verifier with the staged compiler and qualify
  the combined performance correction. Require byte-identical checkpoints at
  the same theorem-source frontier. Check the alpha reuse count, handle and
  collection boundaries, bad binders and origins, and periodic save/recovery
  in O2 and ASan/UBSan.
- [x] Run the accepted default test list in a private compiler copy containing
  the two engine changes.
- [x] Qualify the owner lookup reuse against the same theorem source and
  provider. Require identical pending bytes and fuel. Run the divergent and
  arity-sensitive demand controls under O2 and ASan/UBSan, and run the existing
  computation, checkpoint and QuickSort helper checks with the engine change.
- [ ] Carry the selected dependency and readiness condition across
  contractions for the fixed compiler demands. Reenter the parent when the
  operand satisfies that condition or produces an outcome the parent handles.
  Verify parent invocation counts, early readiness, blocked and failed work,
  equivalent contraction and binder traces, and exact saved-source replay.
  Use the `quick_all` source interval to measure the remaining parent work.
- [ ] Obtain the outcome of the pinned source run through the authored
  `quick_sorted ::`. Keep the source, provider, compiler, and checker hashes
  with the report. Classify its result using both the recorded status and the
  serialized artifact. A `compiled` result goes directly to independent
  verification. A saved `pending` result supplies the next frontier.
  A rejection, block, or operational failure supplies the first diagnostic.
  While the run is active, compare bounded observations of its transition
  count and stage if it produces no artifact. Use those observations to choose
  between continuing the run and investigating its current stage.
  Once the 24M checkpoint is published, the qualified driver can validate
  it and publish pending states every 8M new transitions.
- [ ] If source compilation needs further work, localize the first limiting
  stage. Use the most recent replay-validated checkpoint for the identical
  truncated request when one exists. Start a fresh bounded run of that request
  when no matching checkpoint exists. Record validation and new-work counts
  separately. Use matched bounded samples of stage, declaration, transitions,
  elapsed time, and peak memory when cost is the blocker. Identify the
  repeat or expensive operation before raising the budget. For a semantic
  failure, isolate the first rejected premise with the same type and scope.
- [ ] Fix the confirmed cause in its existing owner if the pinned source run
  cannot complete. Reuse the current representation or shared comparison
  where it preserves the full judgement. Compare before and after on the
  isolated reproducer and the same source frontier. Confirm the change with
  the relevant existing verifier, conversion, collection, checkpoint, and
  compilation checks in O2 and ASan/UBSan, including rejection of a mismatched
  classifier and a forged checkpoint. Keep a new alternative in
  `src/prototype/` for review under the repository's promotion rule.
- [ ] Require a successful source compilation of the original statement.
  Run the independently built `ir-cert output.a quick_sorted` using only
  that published artifact. Recover ordinary source with `ir-tool --source`,
  compare the retained declaration and `::` tokens, then compile against
  the same provider and independently check the rebuilt artifact. Compare
  its exported classifier and nominal origins after relocation. Use
  byte-for-byte equality for exact checkpoint replay of the same request.
  Treat any independent check or round-trip failure as a new frontier for
  reproducing the first failing step.
- [ ] Reproduce the source and Native outcome with the accepted build once
  any required prototype changes are approved. Use the passing source run
  and a focused reproducer to identify which overlay changes the accepted
  compiler actually needs. Run the existing QuickSort helper and execution
  checks together with the affected compiler and source-readback tests.
  Record the exact successful build, source, provider and artifact hashes.
- Completion requires the original generic definition and `::` expectation
  to compile under the accepted build. Its ordinary `.a` must pass independent
  Native checking and the source round-trip above.
