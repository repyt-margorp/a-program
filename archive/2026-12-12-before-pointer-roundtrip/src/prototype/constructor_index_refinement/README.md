# Constructor index context refinement trial

This unaccepted alternative extends the existing match refinement builder.
It proposes one constructor pattern anywhere in the index telescope, using
the checked dependent domain and native type-code functions. No native rule,
equality axiom or source syntax is added. Every generated candidate still needs
complete independent native admission.

The original content proof currently rejects at `partition_lower_content`.
Its known `SizedList` constructor is an earlier index, while the accepted
builder only handles a non-indexed constructor in the final index. The trial
now compiles both original lower/upper helpers without editing their bodies;
late alias expectations and independent native admission confirm their types.
The following original `partition_content_steps` still rejects. The complete
content/Sorted chain and broader qualification remain open.

Build using this directory's Makefile and a separate absolute `BUILD` path.
No accepted implementation file or default build rule is changed. Source114
focused O2/SAN qualification passes53 commands each, including old pending113
rejection, fresh exact regeneration, replay, three source cycles and an
artifact-only consumer. Ten existing regression groups also pass O2/SAN.
Exhaustive real-builder allocation failure qualification remains in progress;
Native81 is unchanged. These results do not qualify the full original theorem
chain or authorize production promotion.
The initial source113 trial passed two positive/five negative controls, exact
source-free replay, three source cycles, an artifact-only client and the
existing context-refinement CLI scope. These are historical trial results,
not final source114 qualification or accepted-code promotion.

The optional `pending-profile` target links the same source114 owners with the
untrusted residual profiler. It is a diagnostic client, absent from the default
build, and cannot admit a claim or produce a compiler checkpoint.
