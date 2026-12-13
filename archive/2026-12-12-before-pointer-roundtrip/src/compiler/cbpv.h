#ifndef A_PROGRAM_IR_REWRITE_CBPV_H
#define A_PROGRAM_IR_REWRITE_CBPV_H

#include "language.h"
#include "compute.h"

/* Owner-local forms, not Core term kinds. Operands are ordinary shared edges.
 * Construction/inspection/reduction establish no typing or host capability. */
enum ir_cbpv_form {
	IR_CBPV_F, IR_CBPV_U, IR_CBPV_RETURN, IR_CBPV_THUNK,
	IR_CBPV_FORCE, IR_CBPV_EXTRACT, IR_CBPV_BIND, IR_CBPV_FORM_COUNT
};
struct ir_cbpv {
	struct ir_language *language;
	const struct ir_term *forms[IR_CBPV_FORM_COUNT];
	const struct ir_term *total, *unspecified, *empty_effects;
	/* Borrowed semantic owner installed by the HOTT composition. */
	struct ir_hott *hott;
	const struct ir_term *returning_family, *quoted_family, *returning_fields[4];
	/* Borrowed local observer composition; describes an observation through a
	 * qualified owner form without checking or recursively evaluating it. */
	void *observe_state;
	int (*observe)(void *, struct ir_graph *, const struct ir_term *, const struct ir_term **);
};
struct ir_hott;
int ir_cbpv_init(struct ir_cbpv *, struct ir_language *);
size_t ir_cbpv_arity(enum ir_cbpv_form);
const struct ir_term *ir_cbpv_apply(struct ir_cbpv *, enum ir_cbpv_form,
	size_t count, const struct ir_term *const *arguments);
int ir_cbpv_view(const struct ir_cbpv *, enum ir_cbpv_form,
	const struct ir_term *, const struct ir_term **arguments);
/* Descriptive F TOTAL/empty classifier view; it grants no typing evidence. */
int ir_cbpv_total_f(const struct ir_cbpv *, const struct ir_term *, const struct ir_term **arguments);
struct ir_rule ir_cbpv_rule(struct ir_cbpv *);
int ir_cbpv_actions(struct ir_cbpv *, struct ir_hott *);

#endif
