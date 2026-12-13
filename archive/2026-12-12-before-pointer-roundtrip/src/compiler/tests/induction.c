#include "datatype_induction.h"
#include "elaborator.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *binder(struct ir_runtime *r)
{
	return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL));
}

static const struct ir_term *return_type(struct ir_runtime *r, const struct ir_term *type, int total)
{
	return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){
		total ? r->cbpv.total : r->cbpv.unspecified, r->cbpv.empty_effects, type});
}

static struct ir_sequent infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *term, int valid)
{
	const struct ir_term *request = ir_elaboration_request(&e->core,
		r->verifier.proof_empty_context, e->core.empty, term); assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 1000000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "induction formation expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0};
	if (!valid) return result;
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, work.term); assert(certificate);
	assert(ir_verifier_exportable(&r->verifier, certificate) == 1);
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	assert(ir_verification_advance(v, 1000000) == IR_COMPUTE_DONE && ir_verification_result(v, &result));
	ir_verification_destroy(v); return result;
}

static const struct ir_term *family(struct ir_runtime *r, const struct ir_term *seal,
	const struct ir_term *bound, const struct ir_term *self, const struct ir_term *label, const struct ir_term *body)
{
	const struct ir_term *row = ir_datatype_schema(&r->datatypes, label, self->as.reference, body);
	const struct ir_term *rows = ir_datatype_schemas_push(&r->datatypes, row, r->datatypes.schemas_empty);
	return ir_datatype_family(&r->datatypes, seal, bound, r->datatypes.indices_empty, rows);
}

static size_t allocation_trial(size_t failure_after, int operation)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *self = binder(&r), *n = binder(&r), *z = binder(&r);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *body = ir_pi_type(&r.pi, self, n->as.reference, return_type(&r, self, 1));
	const struct ir_term *f = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"), self, label, body);
	const struct ir_term *d = ir_datatype_type(&r.datatypes, f, r.datatypes.indices_empty);
	const struct ir_term *m = ir_lambda(r.graph, z->as.reference, return_type(&r, d, 0));
	const struct ir_term *raw_ih = binder(&r);
	const struct ir_term *raw = ir_lambda(r.graph, n->as.reference,
		ir_lambda(r.graph, raw_ih->as.reference, ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &raw_ih)));
	if (operation == 2) raw = ir_lambda(r.graph, n->as.reference, ir_lambda(r.graph, raw_ih->as.reference, n));
	struct ir_memory_scope memory; ir_memory_begin(&memory, failure_after);
	const struct ir_term *result = NULL;
	int status = 0;
	if (operation == 1) status = ir_datatype_branch_lambda(&r.data_compute, f, label, m, raw, &result);
	else if (operation == 2) status = ir_datatype_case_lambda(&r.data_compute, f, label, raw, &result);
	else if (operation == 3) result = ir_datatype_branch_apply(&r.data_compute, f, label, m, z);
	else result = ir_datatype_branch_type(&r.data_compute, f, label, m);
	int failed = ir_memory_end(&memory);
	if (failure_after == SIZE_MAX) assert(!failed && result);
	else assert(failed && !result);
	if (operation == 1 || operation == 2) assert(status == (failed ? -1 : 1));
	size_t count = memory.attempts; assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *self = binder(&r), *n = binder(&r), *z = binder(&r);
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *body = ir_pi_type(&r.pi, self, n->as.reference, return_type(&r, self, 1));
	const struct ir_term *f = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"), self, label, body);
	struct ir_sequent formed = infer(&r, &e, ir_datatype_type(&r.datatypes, f, r.datatypes.indices_empty), 1);
	assert(formed.kind == IR_VALUE_TYPE && ir_datatype_type_view(&r.datatypes, formed.subject, &f, NULL));
	const struct ir_term *d = formed.subject;
	/* A dependent motive mentions the scrutinee in both equality endpoints. */
	const struct ir_term *equal = ir_hott_instance(&r.hott, r.hott.equal, z, z);
	const struct ir_term *m = ir_lambda(r.graph, z->as.reference, return_type(&r, equal, 1));
	const struct ir_term *b = ir_datatype_branch_type(&r.data_compute, f, label, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	const struct ir_term *domain, *tail, *ih_type, *parts[3]; const struct ir_object *field, *ih;
	assert(ir_pi_view(&r.pi, b, &domain, &field, &tail) && ir_alpha_equal(domain, d) == 1);
	assert(ir_pi_view(&r.pi, tail, &domain, &ih, &tail) && ir_cbpv_view(&r.cbpv, IR_CBPV_U, domain, &ih_type));
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_F, ih_type, parts) && parts[0] == r.cbpv.total);
	assert(ir_free_occurs(ih_type, field) == 1 && ir_free_occurs(ih_type, z->as.reference) == 0);
	assert(ir_free_occurs(tail, field) == 1 && ir_free_occurs(tail, ih) == 0 && ir_free_occurs(tail, z->as.reference) == 0);
	/* Partial motives retain partial IHs; quoting supplies no totality upgrade. */
	m = ir_lambda(r.graph, z->as.reference, return_type(&r, d, 0));
	b = ir_datatype_branch_type(&r.data_compute, f, label, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	assert(ir_pi_view(&r.pi, b, NULL, NULL, &tail) && ir_pi_view(&r.pi, tail, &domain, NULL, &tail));
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_U, domain, &ih_type) && ir_cbpv_view(&r.cbpv, IR_CBPV_F, ih_type, parts));
	assert(parts[0] == r.cbpv.unspecified && ir_cbpv_view(&r.cbpv, IR_CBPV_F, tail, parts) && parts[0] == r.cbpv.unspecified);
	/* Source templates share the native telescope and retain partial IHs. */
	const struct ir_term *raw_field = binder(&r), *raw_ih = binder(&r), *annotated;
	const struct ir_term *raw = ir_lambda(r.graph, raw_field->as.reference,
		ir_lambda(r.graph, raw_ih->as.reference, ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &raw_ih)));
	assert(ir_datatype_branch_lambda(&r.data_compute, f, label, NULL, raw, &annotated) == 0 && !annotated);
	assert(ir_datatype_branch_lambda(&r.data_compute, f, label, m, raw, &annotated) == 1 && annotated);
	assert(ir_alpha_equal(infer(&r, &e, annotated, 1).classifier, b) == 1);
	assert(ir_datatype_branch_lambda(&r.data_compute, f, label, m, raw_ih, &annotated) == -1 && !annotated);
	/* An independent type-code probe may use recursive fields but cannot
	 * assume their IHs. Applying its checked function restores the full
	 * native telescope without passing IHs as ordinary arguments. */
	assert(ir_datatype_case_lambda(&r.data_compute, f, label, raw, &annotated) == -1 && !annotated);
	const struct ir_term *case_raw = ir_lambda(r.graph, raw_field->as.reference,
		ir_lambda(r.graph, raw_ih->as.reference, raw_field));
	assert(ir_datatype_case_lambda(&r.data_compute, f, label, case_raw, &annotated) == 1 && annotated);
	struct ir_sequent independent = infer(&r, &e, annotated, 1);
	assert(ir_pi_view(&r.pi, independent.classifier, &domain, &field, &tail));
	assert(ir_alpha_equal(domain, d) == 1 && !ir_pi_view(&r.pi, tail, NULL, NULL, NULL));
	assert(ir_cbpv_total_f(&r.cbpv, tail, parts) && ir_alpha_equal(parts[2], d) == 1);
	const struct ir_term *total_motive = ir_lambda(r.graph, z->as.reference, return_type(&r, d, 1));
	const struct ir_term *applied = ir_datatype_branch_apply(&r.data_compute, f, label, total_motive, independent.subject);
	assert(applied);
	assert(ir_alpha_equal(infer(&r, &e, applied, 1).classifier,
		ir_datatype_branch_type(&r.data_compute, f, label, total_motive)) == 1);
	/* Motives are computation types, including Pi, rather than value families. */
	const struct ir_term *y = binder(&r);
	const struct ir_term *function = ir_pi_type(&r.pi, d, y->as.reference, return_type(&r, d, 1));
	m = ir_lambda(r.graph, z->as.reference, function);
	b = ir_datatype_branch_type(&r.data_compute, f, label, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	assert(ir_pi_view(&r.pi, b, NULL, NULL, &tail) && ir_pi_view(&r.pi, tail, &domain, NULL, &tail));
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_U, domain, &ih_type) && ir_alpha_equal(ih_type, function) == 1);
	assert(ir_alpha_equal(tail, function) == 1);
	/* Dependent nonrecursive fields keep A then x:A, without an IH binder. */
	const struct ir_term *a = binder(&r), *x = binder(&r);
	const struct ir_term *pack = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "pack", 4);
	body = ir_pi_type(&r.pi, ir_universe(&r.pi, "0"), a->as.reference,
		ir_pi_type(&r.pi, a, x->as.reference, return_type(&r, self, 1)));
	const struct ir_term *pf = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "1"), self, pack, body);
	formed = infer(&r, &e, ir_datatype_type(&r.datatypes, pf, r.datatypes.indices_empty), 1);
	assert(ir_datatype_type_view(&r.datatypes, formed.subject, &pf, NULL));
	m = ir_lambda(r.graph, z->as.reference, return_type(&r, formed.subject, 1));
	b = ir_datatype_branch_type(&r.data_compute, pf, pack, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	assert(ir_pi_view(&r.pi, b, &domain, &field, &tail) && domain == ir_universe(&r.pi, "0"));
	assert(ir_pi_view(&r.pi, tail, &domain, NULL, &tail) && domain->kind == IR_REFERENCE && domain->as.reference == field);
	assert(!ir_pi_view(&r.pi, tail, NULL, NULL, NULL));
	/* Nonrecursive dependent fields supply a candidate without invented IHs. */
	const struct ir_term *raw_a = binder(&r), *raw_ia = binder(&r), *raw_x = binder(&r), *raw_ix = binder(&r);
	const struct ir_term *pack_body = ir_application(r.graph,
		ir_application(r.graph, ir_datatype_constructor(&r.datatypes, pf, pack), raw_a), raw_x);
	raw = ir_lambda(r.graph, raw_a->as.reference, ir_lambda(r.graph, raw_ia->as.reference,
		ir_lambda(r.graph, raw_x->as.reference, ir_lambda(r.graph, raw_ix->as.reference, pack_body))));
	assert(ir_datatype_branch_lambda(&r.data_compute, pf, pack, NULL, raw, &annotated) == 1 && annotated);
	assert(ir_alpha_equal(infer(&r, &e, annotated, 1).classifier, b) == 1);
	raw = ir_lambda(r.graph, raw_a->as.reference, ir_lambda(r.graph, raw_ia->as.reference,
		ir_lambda(r.graph, raw_x->as.reference, ir_lambda(r.graph, raw_ix->as.reference, raw_ia))));
	assert(ir_datatype_branch_lambda(&r.data_compute, pf, pack, NULL, raw, &annotated) == -1 && !annotated);
	/* Retaining the constructed value in M makes field order independently typed. */
	m = ir_lambda(r.graph, z->as.reference, return_type(&r, equal, 1));
	b = ir_datatype_branch_type(&r.data_compute, pf, pack, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	/* Two recursive fields produce interleaved field/IH pairs, not extra fields. */
	body = ir_pi_type(&r.pi, self, n->as.reference,
		ir_pi_type(&r.pi, self, x->as.reference, return_type(&r, self, 1)));
	const struct ir_term *fork = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"), self, label, body);
	formed = infer(&r, &e, ir_datatype_type(&r.datatypes, fork, r.datatypes.indices_empty), 1);
	assert(ir_datatype_type_view(&r.datatypes, formed.subject, &fork, NULL));
	b = ir_datatype_branch_type(&r.data_compute, fork, label, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	tail = b;
	for (size_t i = 0; i < 2; ++i) {
		assert(ir_pi_view(&r.pi, tail, &domain, &field, &tail) && ir_alpha_equal(domain, formed.subject) == 1);
		assert(ir_pi_view(&r.pi, tail, &domain, NULL, &tail) && ir_cbpv_view(&r.cbpv, IR_CBPV_U, domain, &ih_type));
		assert(ir_free_occurs(ih_type, field) == 1);
	}
	assert(!ir_pi_view(&r.pi, tail, NULL, NULL, NULL));
	/* Descriptive construction rejects unsupported shapes and is no certificate. */
	const struct ir_term *base = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"),
		self, label, return_type(&r, self, 1));
	formed = infer(&r, &e, ir_datatype_type(&r.datatypes, base, r.datatypes.indices_empty), 1);
	assert(ir_datatype_type_view(&r.datatypes, formed.subject, &base, NULL));
	b = ir_datatype_branch_type(&r.data_compute, base, label, m); assert(b);
	assert(!ir_pi_view(&r.pi, b, NULL, NULL, NULL) && infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	assert(!ir_datatype_branch_type(&r.data_compute, pf, label, m));
	assert(!ir_datatype_branch_type(&r.data_compute, pf, pack, formed.subject));
	assert(!ir_datatype_branch_type(&r.data_compute, pf, ir_label(&r.scalars, IR_LABEL_COMPILE, "pack", 4), m));
	body = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, (const struct ir_term *[]){return_type(&r, self, 1)});
	body = ir_pi_type(&r.pi, body, x->as.reference, return_type(&r, self, 1));
	const struct ir_term *bad = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"), self, label, body);
	/* Guarded positive U(F self) fields are supported by datatype_position. */
	b = ir_datatype_branch_type(&r.data_compute, bad, label, m); assert(b);
	assert(infer(&r, &e, b, 1).kind == IR_COMPUTATION_TYPE);
	/* A recursive occurrence in a function domain remains negative. */
	body = ir_pi_type(&r.pi, self, y->as.reference, return_type(&r, ir_universe(&r.pi, "0"), 1));
	body = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &body);
	body = ir_pi_type(&r.pi, body, x->as.reference, return_type(&r, self, 1));
	bad = family(&r, ir_declaration(&r.language), ir_universe(&r.pi, "0"), self, label, body);
	assert(!ir_datatype_branch_type(&r.data_compute, bad, label, m));
	const struct ir_term *unknown = binder(&r);
	m = ir_lambda(r.graph, z->as.reference, return_type(&r, unknown, 1));
	b = ir_datatype_branch_type(&r.data_compute, f, label, m); assert(b);
	infer(&r, &e, b, 0);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t count = allocation_trial(SIZE_MAX, 0); assert(count);
	for (size_t i = 0; i < count; ++i) allocation_trial(i, 0);
	size_t templates = allocation_trial(SIZE_MAX, 1); assert(templates);
	for (size_t i = 0; i < templates; ++i) allocation_trial(i, 1);
	size_t cases = allocation_trial(SIZE_MAX, 2), applications = allocation_trial(SIZE_MAX, 3);
	assert(cases && applications);
	for (size_t i = 0; i < cases; ++i) allocation_trial(i, 2);
	for (size_t i = 0; i < applications; ++i) allocation_trial(i, 3);
	printf("induction: independently checked dependent branch types/templates, quoted partial IHs, rejected unsupported recursion and %zu builder allocation faults plus %zu template faults passed; %zu independent-case and %zu application faults passed; native induction is checked separately\n", count, templates, cases, applications);
	return 0;
}
