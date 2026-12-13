# Current Native Artifact Syntax

Date: 2026-10-30. Scope: the current native transport format, not a decision to
make its internal directives the human-authored A Program IR. The language-level
source readback is now planned separately from structured `.a` storage in the
[active plan](2026-10-31-STRUCTURED-ARTIFACT-AND-SOURCE-ROUNDTRIP-PLAN.md).
This guide describes the preserved preceding codec, not the new format design.

`#` has two roles. File directives include `#artifact`, `#binder`, `#object`,
`#root`, `#require` and `#import`. Named term references include `#U0`, `#Act`,
proof constructors and continuation constructors. The latter use ordinary Core
Reference/Application; they are not additional Core node kinds.

1. `#artifact v1;` selects the artifact grammar at the start of the file.

   It permits identity records, raw unannotated Core lambdas and compiler
   assurance statements. `v1` is the file grammar version, not a trust bit or
   the native/source replay profile. Reading performs no checking or execution.

2. `#binder x0;` allocates one plain binder identity under a local label.

   ```text
   #artifact v1;
   #binder x0;
   body := x0;
   function := \x0 => body;
   #root main function;
   ```

   `body` is a Reference node targeting that binder. The Lambda uses that same
   binder and `body` as its body. This is the flat graph representation of
   `\x => x`; the domain and proof are not supplied by this raw example.
   The writer really emits this shape. Reading/writing it is not a typing pass.

   In source, the Lambda introduces a lexical variable. Here the identity
   record lets nodes refer to the binder before the Lambda record appears.
   It does not declare an arbitrary global value or an assumption `x0 : A`.
   If the Lambda binds a different declared binder while retaining `body`, the
   reference to `x0` remains free. Different closed identity Lambdas may still
   be alpha-equivalent even though their binder objects differ.

3. `#object d0 #declaration_v1 v1;` reconstructs one owned object.

   ```text
   #artifact v1;
   #object d0 #declaration_v1 v1;
   #object d1 #declaration_v1 v1;
   alias := d0;
   #root first d0;
   #root second d1;
   #root same_as_first alias;
   ```

   The four parts are the directive, a local object label, the registered
   versioned object codec, and its inert payload literal. For `declaration_v1`,
   the payload `v1` is a fixed marker; it is neither a declaration's name nor
   its fields. The record supplies a nominal seal, not a formed datatype.
   Schema/index/parameter terms are stored separately in the term graph.

   `d0` and `d1` are distinct despite identical codec/payload. `alias` and `d0`
   refer to one object. Labels are file-local; dependencies share the actual
   imported references. A codec determines object kind and payload; the general
   API also supports owned binders. `#binder` is the plain-binder special case.

4. `name := term;` names an internal graph node in artifact mode.

   It constructs no extra Core node and advances no evaluator. Multiple names
   can refer to one node. In artifact mode it is a local alias, not an exported
   definition by itself. With no root/obligation reaching it, it can disappear
   on save. In source mode an ordinary definition is an exported module entry.
   Writer names such as `_ir0_t0`, `_ir0_b0` and `_ir0_o0` are collision-avoiding
   local labels for terms, binders and owned objects, not semantic names.

5. `#root public_name term;` retains and exports a named root.

   ```text
   #root main function;
   #root another_name function;
   ```

   Both public names point to the same graph node. This does not execute a
   `main` function, prove a type or assert that the root is a certificate.

6. `#require term;` retains an additional mandatory checking obligation.

   ```text
   #artifact v1;
   e := #proof_context_empty_v1;
   u := #proof_universe_v1 e #U0;
   #require u;
   #root main e;
   ```

   `e` proves the empty context. `u` proves universe formation there, with bound
   `#U1`. Native admission checks `u` even though the selected root is `e`.
   Substituting `#require #U0;` reads as syntax but fails native checking: the
   universe term is not itself a proof. This is not an axiom declaration.
   `#proof_require_v1 p q` is a separate term-level proof constructor that
   retains both premises; a file directive and a proof term are different roles.

7. `#import name;` imports a public name from explicitly supplied modules.

   ```text
   #import u;
   main := u;
   ```

   The client supplies modules, for example `ir-compile --imports provider.a`.
   The parser does not fetch files or run Solve. It selects the existing
   exported reference. Native compilation checks imported obligations; inert
   loading alone is not admission. Resaving can flatten dependencies into
   required roots rather than preserve the original import spelling.

8. `::` records an expectation; `:::` records a proposed compiler assurance.

   Reading preserves these statement kinds. Assurance syntax is artifact-only;
   it still requires a matching independently checked derivation. A compact
   actual native example is:

   ```text
   #artifact v1;
   e := #proof_context_empty_v1;
   p := #proof_universe_v1 e #U0;
   j := #sequent_v1 #value_type_judgement_v1 #context_empty_v1 #U0 #U1;
   d := #inferred_v1 p j;
   #root u d;
   d ::: #U1;
   ```

   `j` describes kind/context/subject/classifier. `d` associates the description
   with proof `p`. Here the kind is value-type formation, and the classifier is
   its universe bound. Neither `j` nor `d` is a validation receipt. A forged
   bound in `j` is rejected by native checking. These explicit internal records
   are not a requirement that users write context records in language-level IR.

9. Creation and checkpoint terms encode unfinished internal work.

   ```text
   trace := #verification_fresh_v2
       (#fresh_object_v1 d0
           (#fresh_object_v1 x0 #fresh_objects_empty_v1));
   ```

   The outer constructor selects the current creation strategy. List entries
   retain generated objects in order; the final name is the empty list. The
   declared object/binder references must exist. It records neither equality
   nor proof validity. The old binder-only trace names remain inert vocabulary.

   A checkpoint's shape is schematically:

   ```text
   request := #verification_request_v1
       registry trace original_certificate prefix residual;
   ```

   The names here stand for actual operands. `registry` describes the semantic
   profile and rule catalog; `prefix` is a `#u64_N` metadata counter. `residual`
   is the pending computation. The current reader validates this candidate by
   prefix replay before using the residual. `#verification_registry_v1`,
   `#verification_rule_v2` and `#verification_rules_empty_v1` describe that
   versioned catalog. They are not additional type-theory rules.

10. `#elaboration_*` and `#compile_*` names denote producer continuations.

   For example, the four operands of
   `#elaboration_declaration_member_head_v1` are the context work, lexical
   environment, selected member label, and namespace-head work/result.
   It continues selection after head computation. Such source-work controls
   and creation traces do not survive ordinary completed source publication;
   native derivations and their shared terms do. The staging vocabulary is
   defined in `src/compiler/stage_symbols.def`.

The [example evidence](evidence/2026-10-30-governed-nominal-generation/syntax-examples.json)
records fresh read/save runs for the binder, nominal objects, local aliases,
required roots and creation trace; separate native checks for valid/invalid
requirements and assurances; and source compilation/import examples. Native
checks are deliberately distinguished from inert round trips. No implementation
code was changed for this explanation.
