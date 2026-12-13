# Explicit bundle export view

Status: rejected staging experiment. Native admission of a value-only view
passes, but downstream public graph construction rejects its absent lexical
origin. The v2 integration log records this failure. Ordinary same-name source
aliases already preserve both the value and origin through the real compiler;
the active plan selects that existing mechanism instead. Do not promote or use
this tool for the original theorem continuation.

The unused implementation and its test driver were removed after this decision.
`rejected_value_only_view.patch` preserves the exact experiment for review and
reconstruction; the default build and current proof continuations do not use it.

An inert staging client for separately compiled original proof fragments.
`bundle-exports input.a output.a name...` selects existing public definitions
from the modules already contained in one bundle and creates a named view.
It also selects authored import names through their exact completed source-view
references: compilation can flatten dependency facts without retaining the
original modules as separate namespace providers.
Different values with the same requested name reject; values are neither
re-elaborated nor identified by alpha equality. The entire input root remains
a dependency, including its obligations and source presentations.

The new view has no authored source presentation of its own. It is a staging
artifact, not evidence of a full program's source-roundtrip gate. Source import
syntax and the accepted CLI's direct-module lookup policy remain unchanged.
Every native consumer must freshly admit the retained dependency obligations.
This prototype is absent from the accepted/default build.
