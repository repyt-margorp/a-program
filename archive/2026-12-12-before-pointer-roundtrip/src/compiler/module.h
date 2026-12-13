#ifndef A_PROGRAM_IR_REWRITE_MODULE_H
#define A_PROGRAM_IR_REWRITE_MODULE_H

#include "pi.h"
#include "source_view.h"
#include <stdio.h>

enum ir_statement_kind { IR_DEFINITION, IR_EXPECTATION, IR_ASSURANCE, IR_REQUIRED };
struct ir_statement {
	enum ir_statement_kind kind;
	const char *name;
	const struct ir_term *term, *type;
};
/* Postorder dependency view. Statements are borrowed; free only the array. */
struct ir_module_statement {
	const struct ir_statement *statement;
	int required, artifact;
	/* Optional projection of the existing source binding identity. */
	const struct ir_term *origin;
};
struct ir_module {
	struct ir_pi *pi;
	struct ir_namespace names, identities;
	struct ir_statement *statements;
	size_t count, capacity;
	const struct ir_module **dependencies;
	size_t dependency_count, dependency_capacity;
	struct ir_source_view source;
	int artifact;
};
struct ir_diagnostic { const char *message; size_t line, column; };
struct ir_table;
/* Borrow graph-owned labels/terms; optional table shares exact assurance pairs.
 * Construction is descriptive and never admits a compiler assurance. */
int ir_module_emit(struct ir_module *, struct ir_table *assurances, enum ir_statement_kind,
	const char *name, const struct ir_term *term, const struct ir_term *type);
void ir_module_init(struct ir_module *, struct ir_pi *);
void ir_module_destroy(struct ir_module *);
const struct ir_term *ir_module_export(const struct ir_module *, const char *, size_t);
/* Parse/descriptive construction only. Source and artifact use the same term
 * grammar. Imports are supplied explicitly; no filesystem or Solve is invoked.
 * Failure leaves the prior module unchanged, but may retain unused graph nodes.
 * Imported modules and language/graph storage outlive all referencing modules. */
int ir_module_read(struct ir_module *, const char *, size_t,
	size_t import_count, const struct ir_module *const *imports, struct ir_diagnostic *);
/* Read/close the input before parsing; failures preserve the prior module. */
int ir_module_load(struct ir_module *, const char *path, size_t import_count,
	const struct ir_module *const *imports, struct ir_diagnostic *);
int ir_module_statements(const struct ir_module *, size_t *count,
	struct ir_module_statement **statements, struct ir_diagnostic *);
/* Root-scope visitor for a stable module address and its dependency graph.
 * Enumerates namespaces and statement terms, without parsing or checking. */
int ir_module_visit_roots(void *, int (*)(void *, const struct ir_term *), void *);
/* Emit a shared graph with governed identity records and ordinary term syntax.
 * No graph mutation or checking. Output is not atomic; publication owns that.
 * Unknown semantic references and cyclic dependencies reject. */
int ir_module_write(FILE *, const struct ir_module *, struct ir_diagnostic *);
/* Stage in the output directory and rename after successful write/close.
 * Failure preserves an existing output. No solver advancement is performed. */
int ir_module_save(const char *, const struct ir_module *, struct ir_diagnostic *);
/* Same atomic publication boundary, using retained ordinary source syntax.
 * Rejects modules without a source presentation; no inference/checking. */
int ir_module_source_save(const char *, const struct ir_module *, struct ir_diagnostic *);
/* Descriptive correspondence of original items to this module's root rows.
 * Native evidence still requires independent admission. */
int ir_module_source_matches(const struct ir_module *);
/* Reparse saved syntax with exact nominal/import identities and compare raw
 * item roots in one scoped batch. Descriptive only; no type/proof admission. */
int ir_module_source_check(const struct ir_module *, struct ir_diagnostic *);

#endif
