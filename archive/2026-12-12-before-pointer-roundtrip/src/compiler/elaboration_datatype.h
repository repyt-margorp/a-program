#ifndef __ELABORATION_DATATYPE_H__
#define __ELABORATION_DATATYPE_H__

#include "elaboration.h"
#include "datatype_verify.h"
#include "datatype_hott.h"

struct ir_elaboration_induction;
struct ir_elaboration_declaration;
struct ir_elaboration_match;

/* Shared formation planning, not a native proof rule or a schema registry.
 * State borrows its source and verifier owners for their registered lifetime. */
struct ir_elaboration_datatype {
	struct ir_elaboration *source;
	struct ir_datatype_verifier *rules;
	struct ir_pi_verifier *pi;
	struct ir_cbpv_verifier *cbpv;
	struct ir_elaboration_induction *induction;
	struct ir_elaboration_declaration *declaration;
	struct ir_elaboration_match *match;
	struct ir_datatype_hott *actions;
	struct ir_context_maps *maps;
	const struct ir_term *bound, *schemas, *body;
	const struct ir_term *rows_bound, *constructor_rows, *constructor_domain, *value_finish;
	const struct ir_term *path_finish;
	const struct ir_term *signature, *index_domain, *rows_signature, *code_rows, *code_apply;
	const struct ir_term *specialize;
	/* Optional source label view; never changes the admitted native family. */
	void *match_view_state;
	int (*match_view)(void *, const struct ir_term *family,
		const struct ir_term *branches, const struct ir_term **result);
};
int ir_elaboration_datatype_init(struct ir_elaboration_datatype *, struct ir_elaboration *,
	struct ir_datatype_verifier *, struct ir_pi_verifier *, struct ir_cbpv_verifier *);
/* A pending checked schema-list descriptor, never an admitted result. */
const struct ir_term *ir_elaboration_datatype_schemas_request(struct ir_elaboration_datatype *,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family);
/* Infer a raw schema body under its checked self-code kind. Its returned
 * descriptor still needs the native schema rule; this grants no membership. */
const struct ir_term *ir_elaboration_datatype_schema_body(struct ir_elaboration_datatype *,
	const struct ir_term *environment, const struct ir_term *signature, const struct ir_term *row,
	const struct ir_term **label, const struct ir_term **self);
int ir_elaboration_datatype_specialize_reduce(struct ir_elaboration_datatype *, struct ir_graph *,
	const struct ir_term *, struct ir_reduction *);
int ir_elaboration_datatype_act(void *, struct ir_elaboration *, const struct ir_elaboration_input *,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **result);
struct ir_rule ir_elaboration_datatype_rule(struct ir_elaboration_datatype *);

#endif
