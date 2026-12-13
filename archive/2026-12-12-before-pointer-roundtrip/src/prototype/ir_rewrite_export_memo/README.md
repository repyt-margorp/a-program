# Exportability measurement tools

These diagnostics measure the accepted implementation's within-run structural
analysis repair. They establish no typing or proof authority.

`benchmark.c` submits 8,192 growing roots that share their preceding immutable
DAG. Compile the same file against the pre-repair and repaired runtime sources
and compare CPU seconds. It does not predict whole-module performance.

`profile.c` is an optional linker wrapper for `ir_verifier_exportable`. Add this
source and `-Wl,--wrap=ir_verifier_exportable` to a compiler build to report query
count and aggregate elapsed query time at normal process exit. Run the same
bounded artifact task with the same memory limit; preserve its output and check
all completed proof obligations independently. The wrapper is excluded from
normal builds and fault tests.

The accepted repair keeps the existing native77/source79 semantic profiles:
no rewrite equation, generated binder trace, serialized format or typing rule
changes. Source hashes distinguish the performance build. Its memo is private
derived analysis, discarded with the verifier and invalidated on proof-program
registration. It never certifies a judgement or survives artifact I/O. Only
nodes owned by the verifier's graph are retained; foreign nodes use per-call
scratch storage. The ordinary binder-sensitive `ir_free_occurs` is unchanged.
