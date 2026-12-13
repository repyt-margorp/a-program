# Agent Development Rules

This repository uses a strict separation between accepted implementation code and
AI-developed prototype code. Follow these rules before making any code change.

## Source Layout

Production and accepted code lives in:

- `src/`
- `include/`

Prototype and AI-developed code lives in:

- `src/prototype/`

The intended contrast is:

- `src/`: reviewed, accepted, project code.
- `src/prototype/`: experimental code, drafts, sketches, alternative designs, and
  AI-agent implementation work that has not been accepted yet.

On 2026-09-26 the user explicitly authorized promotion of the verified pointer
compiler into `src/`, with its tests in `tests/`. The old implementation is
archived at `archive/legacy/` and is not part of the default build. Headers stay
beside their owning C modules; this promotion does not move them into `include/`.
`src/handmade/` remains user-authored, separate work. Uncommitted trials were not
accepted as part of promotion. Future code changes still require the task's
explicit authorization to edit accepted code; new alternatives belong in
`src/prototype/`, not in the frozen archive.

On 2026-10-04 the user explicitly authorized replacing the accepted Job
implementation with the reviewed prototype Job refactor and its necessary
dependencies. Later Job alternatives still follow the default prototype boundary.

On 2026-10-25 the user explicitly authorized archiving the preceding non-IR
implementation and moving the IR rewrite into `src/ir_rewrite/`. The preceding
implementation, tests and older prototype trials are preserved under
`archive/2026-10-25-pre-ir-rewrite/`, including their local edits. The root build
began using the promoted implementation.

On 2026-12-11 the user authorized renaming the active implementation directory
to `src/compiler/`, including its tests and owning headers. The authorization
for ongoing work on the active compiler applies at this path.
`src/handmade/` stays separate; unrelated new alternatives still belong under
`src/prototype/`. Do not modify archived implementations during active work.

On 2026-12-12 the user authorized preserving the structured-artifact compiler
under `archive/2026-12-12-before-pointer-roundtrip/` and restoring the old
pointer compiler by copying its accepted sources and tests. Active sources
are in `src/compiler/` and the restored tests are in `tests/`. The user
authorized work there to add the source round-trip to the pointer compiler.
The original `archive/2026-10-25-pre-ir-rewrite/` remains frozen.

## Default Write Boundary for AI Agents

AI agents must write code only under `src/prototype/` unless the user explicitly
approves writing elsewhere.

Without explicit approval, do not create, edit, move, or delete implementation
files under:

- `src/` outside `src/prototype/`
- `include/`
- parser or lexer inputs used by the accepted build, such as `src/parser.y` and
  `src/lexer.l`
- build files that affect accepted code, such as `Makefile`

Documentation-only changes may be made outside `src/prototype/` when the user
asks for documentation or repository policy updates.

## Promotion Rule

Code in `src/prototype/` becomes accepted code only when the user explicitly says
to adopt, promote, accept, merge, or otherwise move that prototype into the main
implementation.

When promoting prototype code:

1. Treat the promotion as a separate, intentional change.
2. Compare the prototype against the current accepted implementation.
3. Move only the approved pieces into `src/` or `include/`.
4. Keep the diff small enough to review.
5. Update tests, examples, and build rules only as needed for the accepted change.

Ambiguous requests should remain inside `src/prototype/`. If the user asks for an
implementation but does not say it is accepted for production, implement it as a
prototype.

## Design and Implementation Plans

New design, implementation, audit, and progress plans under `doc/` must start
with a numbered Problem List and use these headings for each problem:

- `Subjective (User)`: the user's requirements, concerns, and design principles.
- `Objective (Code)`: inspected code, repository state, and verification results.
- `Assessment`: the agent's interpretation, alternatives, and decisions.
- `Plan`: concrete work, progress checkboxes, and completion criteria.

Use [the SOAP plan template](doc/SOAP-PLAN-TEMPLATE.md). Apply the same structure
to substantially revised active plans; historical records and minor corrections
do not require wholesale conversion.

Keep provenance explicit. Label user paraphrases or English translations and
record their source/date when available. Preserve their original meaning; mark
later changes as superseding decisions rather than silently rewriting them.
Do not attribute an AI inference, PR recommendation, or implementation choice to
the user. Distinguish an agent proposal, an agent implementation decision within
authorized scope, and an explicitly user-approved decision. Silence is not
approval of a new design principle.

Record task-relevant user requirements, concerns, corrections, and design
clarifications immediately in `Subjective (User)` of each affected active plan,
before further investigation or implementation and before context compaction.
Do not defer this until a milestone, commit, or final response; chat context is
not the durable requirements record. Keep the dated note concise, identify it
as a user paraphrase/translation, and preserve any superseded requirement.
Keep agent conclusions in `Assessment`, not in the user's statement. If no
active plan exists, create a concise SOAP note under `doc/` before proceeding.

Pin code observations and test results to a revision and relevant local edits.
Distinguish fresh verification, historical reports, and unverified hypotheses.
A reported issue or a failed search alone does not establish a current bug.
Record why a recommendation is adopted, deferred, or rejected in Assessment.

Keep plans concise. Update status and checkboxes in place; append only material
decisions, results, or blockers with dates. Link detailed evidence rather than
copying command transcripts or repeatedly restating the plan. Keep one active
work list for a problem and link superseded plans to its successor. Mark work
complete only against its stated verification criteria.

## Existing Project Style

Follow `CODING_STYLE.md` for C, Flex, Bison, and documentation conventions.

In particular:

- use snake_case identifiers
- avoid typedefs in user-authored code
- use C-style comments only: `// ...` and `/* ... */`
- do not introduce `(* ... *)` comments in `.p` examples or parser fixtures
- use tabs for leading indentation in source files
- keep comments and documentation in English
- keep headers declarative and implementation in source files

## Generated Files

Do not edit generated files by hand. Regenerate them from their source inputs.

Generated parser and lexer outputs include:

- `parser.tab.c`
- `parser.tab.h`
- `lex.yy.c`

Build outputs such as `a.out` are not source code and should not be treated as
accepted implementation.
