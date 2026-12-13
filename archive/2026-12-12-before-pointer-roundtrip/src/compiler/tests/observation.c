#include "runtime.h"
#include "datatype_induction.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *variable(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}

static const struct ir_term *f_type(struct ir_runtime *r, const struct ir_term *grade, const struct ir_term *type)
{
	return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){grade, r->cbpv.empty_effects, type});
}

static size_t observation(size_t after)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *u = ir_universe(&r.pi, "0"), *self = variable(&r), *x = variable(&r), *y = variable(&r);
	const struct ir_term *p = variable(&r), *m = variable(&r), *z = variable(&r);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "pair", 4);
	const struct ir_term *type = ir_pi_type(&r.pi, u, x->as.reference,
		ir_pi_type(&r.pi, u, y->as.reference, f_type(&r, r.cbpv.total, self)));
	const struct ir_term *schemas = ir_datatype_schemas_push(&r.datatypes,
		ir_datatype_schema(&r.datatypes, label, self->as.reference, type), r.datatypes.schemas_empty);
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language), ir_universe(&r.pi, "1"),
		r.datatypes.indices_empty, schemas);
	const struct ir_term *motive = ir_lambda(r.graph, p->as.reference, f_type(&r, r.cbpv.total, u));
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &y);
	const struct ir_term *k = ir_typed_lambda(&r.pi, u, z->as.reference, body);
	const struct ir_term *bind = ir_cbpv_apply(&r.cbpv, IR_CBPV_BIND, 2, (const struct ir_term *[]){m, k});
	const struct ir_term *branch = ir_typed_lambda(&r.pi, u, x->as.reference, ir_typed_lambda(&r.pi, u, y->as.reference, bind));
	const struct ir_term *branches = ir_datatype_branches_push(&r.datatypes,
		ir_datatype_branch(&r.datatypes, label, branch), r.datatypes.branches_empty);
	const struct ir_term *term = ir_datatype_induction(&r.datatypes, family, motive, branches, p); assert(term);
	const struct ir_term *out = NULL;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int status = ir_datatype_observe(&r.data_compute, r.graph, term, &out);
	int failed = ir_memory_end(&memory); size_t attempts = memory.attempts;
	if (after != SIZE_MAX) {
		assert(failed && status != 1 && !out);
		assert(ir_datatype_observe(&r.data_compute, r.graph, term, &out) == 1);
	} else assert(!failed && status == 1);
	const struct ir_term *head, *a[4];
	assert(ir_spine(out, 4, &head, a) && head == r.datatypes.observation);
	assert(a[0] == family && a[1] == motive && a[3] == p);
	const struct ir_term *observed;
	assert(ir_datatype_branch_lookup(&r.datatypes, a[2], label, &observed) == 1);
	const struct ir_object *binder;
	const struct ir_term *domain;
	assert(ir_typed_lambda_view(&r.pi, observed, &domain, &binder, &observed) && domain == u && binder == x->as.reference);
	assert(ir_typed_lambda_view(&r.pi, observed, &domain, &binder, &observed) && domain == u && binder == y->as.reference);
	const struct ir_term *inner;
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_EXTRACT, observed, &inner) && inner == bind);
	/* Selected fields use the existing induction worker; raw BIND stays strict. */
	struct ir_compute work;
	struct ir_rule rules[] = {ir_pi_rule(&r.pi), ir_cbpv_rule(&r.cbpv), ir_datatype_compute_rule(&r.data_compute)};
	ir_compute_init(&work, r.graph, rules, 3, bind, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000) == IR_COMPUTE_BLOCKED && !work.steps);
	const struct ir_term *fields = ir_datatype_arguments_push(&r.datatypes, u,
		ir_datatype_arguments_push(&r.datatypes, ir_universe(&r.pi, "1"), r.datatypes.arguments_empty));
	const struct ir_term *value = ir_datatype_value(&r.datatypes, family, label, fields);
	out = ir_substitute(r.graph, out, 1, &(struct ir_binding){p->as.reference, value}); assert(out);
	ir_compute_init(&work, r.graph, rules, 3, out, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000) == IR_COMPUTE_DONE && work.term == ir_universe(&r.pi, "1"));
	const struct ir_term *partial = ir_lambda(r.graph, p->as.reference, f_type(&r, r.cbpv.unspecified, u));
	term = ir_datatype_induction(&r.datatypes, family, partial, branches, p); out = NULL;
	assert(ir_datatype_observe(&r.data_compute, r.graph, term, &out) == 0 && !out);
	term = ir_datatype_induction(&r.datatypes, family, p, branches, p);
	assert(ir_datatype_observe(&r.data_compute, r.graph, term, &out) == 0 && !out);
	term = ir_datatype_induction(&r.datatypes, family, motive, r.datatypes.branches_empty, p);
	assert(ir_datatype_observe(&r.data_compute, r.graph, term, &out) == 0 && !out);
	const struct ir_term *recursive = ir_pi_type(&r.pi, self, x->as.reference, f_type(&r, r.cbpv.total, self));
	schemas = ir_datatype_schemas_push(&r.datatypes,
		ir_datatype_schema(&r.datatypes, label, self->as.reference, recursive), r.datatypes.schemas_empty);
	family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language), ir_universe(&r.pi, "1"), r.datatypes.indices_empty, schemas);
	term = ir_datatype_induction(&r.datatypes, family, motive, branches, p);
	assert(ir_datatype_observe(&r.data_compute, r.graph, term, &out) == 0 && !out);
	assert(ir_runtime_destroy(&r)); return attempts;
}

int main(void)
{
	size_t faults = observation(SIZE_MAX); assert(faults);
	for (size_t i = 0; i < faults; ++i) observation(i);
	printf("observation: nonrecursive pure cases, exact fields/binders/family, strict BIND, rejected recursion/partial/missing cases and %zu allocation faults passed\n", faults);
	return 0;
}
