#include "elaborator.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *p(struct ir_runtime *r, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_proof(&r->verifier, operation, count, arguments);
}

static const struct ir_term *binder(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}

static struct ir_sequent infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *term, int valid)
{
	const struct ir_term *request = ir_elaboration_request(&e->core, context, e->core.empty, term); assert(request);
	struct ir_compute computation;
	ir_compute_init(&computation, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&computation, 100000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "datatype elaboration expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0};
	if (!valid) return result;
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, computation.term); assert(certificate);
	assert(ir_verifier_exportable(&r->verifier, certificate) == 1);
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	assert(ir_verification_advance(v, 100000) == IR_COMPUTE_DONE && ir_verification_result(v, &result));
	ir_verification_destroy(v); return result;
}

static const struct ir_term *type(struct ir_runtime *r, const struct ir_term *seal,
	const struct ir_term *bound, const struct ir_term *rows)
{
	const struct ir_term *family = ir_datatype_family(&r->datatypes, seal, bound, r->datatypes.indices_empty, rows);
	return ir_datatype_type(&r->datatypes, family, r->datatypes.indices_empty);
}

static size_t inference_allocations(size_t after)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *self = binder(&r), *x = binder(&r);
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, self});
	body = ir_pi_type(&r.pi, self, x->as.reference, body);
	const struct ir_term *row = ir_datatype_schema(&r.datatypes,
		ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4), self->as.reference, body);
	const struct ir_term *input = type(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"),
		ir_datatype_schemas_push(&r.datatypes, row, r.datatypes.schemas_empty));
	assert(input);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_elaboration_request(&e.core, r.verifier.proof_empty_context, e.core.empty, input);
	enum ir_compute_status status = IR_COMPUTE_FAULT;
	if (request) {
		struct ir_compute work;
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		status = ir_compute_advance(&work, 100000);
	}
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && status == IR_COMPUTE_DONE);
	else assert(failed == 1 && status == IR_COMPUTE_FAULT);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *g = r.verifier.proof_empty_context, *u0 = ir_universe(&r.pi, "0");
	const struct ir_term *seal = ir_declaration(&r.language), *other = ir_declaration(&r.language);
	const struct ir_term *self = binder(&r), *x = binder(&r);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "one", 3);
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, self});
	const struct ir_term *row = ir_datatype_schema(&r.datatypes, label, self->as.reference, body);
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, row, r.datatypes.schemas_empty);
	const struct ir_term *t = type(&r, seal, u0, rows);
	struct ir_sequent a = infer(&r, &e, g, t, 1);
	assert(a.kind == IR_VALUE_TYPE && a.context == r.verifier.empty_context && a.classifier == u0);
	assert(ir_alpha_equal(a.subject, t) == 1);
	const struct ir_term *family, *retained;
	assert(ir_datatype_type_view(&r.datatypes, a.subject, &family, NULL));
	assert(ir_datatype_family_view(&r.datatypes, family, &retained, NULL, NULL, NULL) && retained == seal);
	struct ir_sequent b = infer(&r, &e, g, type(&r, other, u0, rows), 1);
	assert(ir_alpha_equal(a.subject, b.subject) == 0);
	infer(&r, &e, g, type(&r, seal, u0, r.datatypes.schemas_empty), 1);
	/* Direct recursion is checked through the same Pi/F elaboration. */
	const struct ir_term *recursive = ir_pi_type(&r.pi, self, x->as.reference, body);
	const struct ir_term *rr = ir_datatype_schema(&r.datatypes, label, self->as.reference, recursive);
	infer(&r, &e, g, type(&r, seal, u0,
		ir_datatype_schemas_push(&r.datatypes, rr, r.datatypes.schemas_empty)), 1);
	/* Source-style terminal value types receive the existing F adaptation. */
	const struct ir_term *plain = ir_datatype_schema(&r.datatypes, label, self->as.reference, self);
	b = infer(&r, &e, g, type(&r, seal, u0,
		ir_datatype_schemas_push(&r.datatypes, plain, r.datatypes.schemas_empty)), 1);
	assert(ir_alpha_equal(a.subject, b.subject) == 1);
	infer(&r, &e, g, type(&r, self, u0, rows), 0);
	const struct ir_term *unbound = ir_datatype_schema(&r.datatypes, label, self->as.reference, x);
	infer(&r, &e, g, type(&r, seal, u0,
		ir_datatype_schemas_push(&r.datatypes, unbound, r.datatypes.schemas_empty)), 0);
	infer(&r, &e, g, type(&r, seal, u0, ir_datatype_schemas_push(&r.datatypes, row, rows)), 0);
	const struct ir_term *wrong_row = ir_datatype_schema(&r.datatypes,
		ir_label(&r.scalars, IR_LABEL_COMPILE, "one", 3), self->as.reference, body);
	infer(&r, &e, g, type(&r, seal, u0,
		ir_datatype_schemas_push(&r.datatypes, wrong_row, r.datatypes.schemas_empty)), 0);
	const struct ir_term *high = ir_pi_type(&r.pi, u0, x->as.reference, body);
	wrong_row = ir_datatype_schema(&r.datatypes, label, self->as.reference, high);
	infer(&r, &e, g, type(&r, seal, u0,
		ir_datatype_schemas_push(&r.datatypes, wrong_row, r.datatypes.schemas_empty)), 0);
	const struct ir_term *negative_domain = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &recursive);
	wrong_row = ir_datatype_schema(&r.datatypes, label, self->as.reference,
		ir_pi_type(&r.pi, negative_domain, x->as.reference, body));
	infer(&r, &e, g, type(&r, seal, u0,
		ir_datatype_schemas_push(&r.datatypes, wrong_row, r.datatypes.schemas_empty)), 0);
	const struct ir_term *foreign_indices = ir_datatype_family(&r.datatypes, seal, u0, u0, rows);
	infer(&r, &e, g, ir_datatype_type(&r.datatypes, foreign_indices, r.datatypes.indices_empty), 0);
	infer(&r, &e, g, ir_datatype_type(&r.datatypes, family, u0), 0);
	/* Reconstruct an open parameter as an ordinary operand, without redeclaring
	 * the family or importing a source/module environment. */
	const struct ir_term *parameter = binder(&r), *u1 = ir_universe(&r.pi, "1");
	const struct ir_term *u1_proof = p(&r, r.pi_rules.universe, 2, (const struct ir_term *[]){g, u1});
	const struct ir_term *ga = p(&r, r.verifier.proof_context_extend, 3, (const struct ir_term *[]){g, u1_proof, parameter});
	const struct ir_term *param_row = ir_datatype_schema(&r.datatypes, label, self->as.reference,
		ir_pi_type(&r.pi, parameter, x->as.reference, body));
	const struct ir_term *param_type = type(&r, seal, u1,
		ir_datatype_schemas_push(&r.datatypes, param_row, r.datatypes.schemas_empty));
	a = infer(&r, &e, ga, param_type, 1);
	assert(a.classifier == u1 && ir_alpha_equal(a.subject, param_type) == 1);
	assert(ir_free_occurs(a.subject, parameter->as.reference) == 1);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t count = inference_allocations(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) inference_allocations(i);
	printf("datatype-elaboration: shared formation, preserved seals/parameters, direct recursion, rejected scope/bounds/indices/labels and %zu allocation faults passed\n", count);
	return 0;
}
