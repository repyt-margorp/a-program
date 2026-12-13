#ifndef __MODULE_GRAPH_H__
#define __MODULE_GRAPH_H__

#include "module.h"
#include "store.h"

/* One indexed, postorder graph view for transport and structural clients.
 * It borrows module/term/object storage; destroy its scratch/index arrays.
 * Gathering/encoding references never evaluates terms or admits a claim. */
struct ir_graph_node { const struct ir_term *term; size_t id; int state; };
struct ir_graph_binder { const struct ir_object *object; size_t id; };
struct ir_graph_object { const struct ir_object *object; const struct ir_codec *codec; char *literal; size_t id; };
struct ir_graph_module { const struct ir_module *module; size_t id; int state; };
struct ir_module_graph {
	struct ir_graph *scratch;
	struct ir_table terms, binders, objects, modules;
	struct ir_graph_node **nodes;
	struct ir_graph_binder **variables;
	struct ir_graph_object **records;
	struct ir_graph_module **module_records;
	struct ir_module_statement *statements;
	size_t count, capacity, variable_count, variable_capacity, statement_count, statement_capacity;
	size_t record_count, record_capacity, module_count, module_capacity;
	struct ir_diagnostic *diagnostic;
	/* Complete artifact images retain presentation/namespaces as well as
	 * statement roots. Legacy textual dumps retain their original selection. */
	int include_source;
	int (*visit)(void *, const struct ir_term *);
	void *visit_state;
};
int ir_module_graph_collect(struct ir_module_graph *, const struct ir_module *);
int ir_module_graph_prepare(struct ir_module_graph *, const struct ir_language *);
void ir_module_graph_destroy(struct ir_module_graph *);
/* SIZE_MAX denotes a missing/null reference. No allocation or graph scan. */
size_t ir_module_graph_term_id(const struct ir_module_graph *, const struct ir_term *);
size_t ir_module_graph_binder_id(const struct ir_module_graph *, const struct ir_object *);
size_t ir_module_graph_module_id(const struct ir_module_graph *, const struct ir_module *);

#endif
