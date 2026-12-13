#ifndef __NATIVE_C_LOWER_H__
#define __NATIVE_C_LOWER_H__

#include "runtime.h"
#include "store.h"
#include "target.h"

struct ir_diagnostic;

enum nc_form {
	NC_LAMBDA, NC_APPLICATION, NC_VARIABLE, NC_RETURN, NC_THUNK, NC_FORCE,
	NC_EXTRACT, NC_BIND, NC_VALUE, NC_CONSTRUCTOR, NC_CONSTRUCTOR_BUILD,
	NC_INDUCTION, NC_OBSERVATION, NC_CODE, NC_TYPE, NC_NOMINAL, NC_UNKNOWN, NC_FORM_COUNT
};
struct nc_node;
struct nc_native_abi { const struct ir_term *list, *nil, *cons, *nat, *zero, *succ; };
struct nc_field { size_t binder, pointwise; struct nc_node *ih; };
struct nc_case {
	size_t label, count;
	struct nc_field *fields;
	struct nc_node *body;
};
struct nc_node {
	const struct ir_term *term;
	size_t id, binder, family, label, arity;
	enum nc_form form;
	struct nc_node **children;
	size_t count;
	struct nc_case *cases;
	size_t case_count;
};
/* All descriptions and auxiliary IH terms belong to scratch. Input terms,
 * labels and owner vocabulary are borrowed through destruction. No checking
 * authority is retained here; the frontend must freshly admit its export. */
struct nc_program {
	struct ir_graph *scratch;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_cbpv cbpv;
	struct ir_datatypes data;
	struct ir_datatype_compute compute;
	struct ir_table terms, objects, families;
	struct nc_node **nodes;
	size_t count, capacity, identity_count;
	const char **labels;
	size_t label_count, label_capacity;
	struct nc_node *root;
	size_t original_count, forms[NC_FORM_COUNT], branch_count, recursive_fields, pointwise_fields, max_pointwise_arity;
	const char *error;
	struct nt_profile abi;
	struct nc_native_abi native_abi;
	int entry_force;
};
int nc_program_init(struct nc_program *, struct ir_runtime *);
int nc_program_build(struct nc_program *, const struct ir_term *);
int nc_program_list_abi(struct nc_program *, const struct ir_sequent *);
void nc_program_destroy(struct nc_program *);
int nc_program_inventory(const struct nc_program *, FILE *);
int nc_program_save(const struct nc_program *, const char *, struct ir_diagnostic *);
int nc_program_reference(struct nc_program *, int, char **, FILE *);

#endif
