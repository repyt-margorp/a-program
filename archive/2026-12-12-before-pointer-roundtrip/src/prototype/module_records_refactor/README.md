# Module records refactor review

The [patch](module-records.patch) separates module lifetime, named exports,
statement storage, and source-row correspondence from the parser. The parser
registers names and retains source identities before sending the statement to
the same insertion function used by compiled artifact loading.

The public API is in `module.h` and the parser owns seeded reparsing.
The user approved this change on 2026-12-11. The implementation is in
`src/compiler/`. The patch records the reviewed diff at the original path.
