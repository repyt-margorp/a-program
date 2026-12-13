#include "elaborator.h"
#include "declaration.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

struct definition { const struct ir_term *seal, *schemas, *type, *family; };
static const char wait_owner, wait_proof_owner;
static const char value_wait_owner, value_proof_owner;

static int block(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; (void)out;
	return term == state ? 3 : 0;
}

static int waiting(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments; (void)premises;
	conclusion->computation = state; return 2;
}

static const struct ir_term *p(struct ir_runtime *r, const struct ir_term *op, size_t count,
	const struct ir_term *const *arguments)
{ return ir_proof(&r->verifier, op, count, arguments); }
static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a)
{ return p(r, op, 1, &a); }
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return p(r, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *key(struct ir_runtime *r)
{ return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *f(struct ir_runtime *r, const struct ir_term *type, int total)
{ return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){total ? r->cbpv.total : r->cbpv.unspecified, r->cbpv.empty_effects, type}); }

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *certificate, int valid)
{
	assert(certificate);
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 1000000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "constructor expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0}; assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}

static const struct ir_term *planned(struct ir_runtime *r, const struct ir_term *request)
{
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_DONE);
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, work.term); assert(certificate);
	assert(ir_verifier_exportable(&r->verifier, certificate) == 1); check(r, certificate, 1); return certificate;
}

static struct definition define(struct ir_runtime *r, struct ir_elaborator *e, const struct ir_term *context,
	const struct ir_term *bound, const struct ir_term *raw_rows)
{
	struct definition d = {.seal = ir_declaration(&r->language)};
	const struct ir_term *raw_family = ir_datatype_family(&r->datatypes, d.seal, bound, r->datatypes.indices_empty, raw_rows);
	d.schemas = planned(r, ir_elaboration_datatype_schemas_request(&e->data,
		ir_elaboration_prove(&e->core, context), e->core.empty, raw_family));
	d.type = p2(r, r->data_rules.type, d.schemas, d.seal);
	struct ir_sequent type = check(r, d.type, 1);
	assert(ir_datatype_type_view(&r->datatypes, type.subject, &d.family, NULL)); return d;
}

static const struct ir_term *constructor_type(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, struct definition d, const struct ir_term *label)
{
	const struct ir_term *schemas, *body; const struct ir_object *self;
	assert(ir_datatype_family_view(&r->datatypes, d.family, NULL, NULL, NULL, &schemas));
	assert(ir_datatype_schema_lookup(&r->datatypes, schemas, label, &self, &body) == 1);
	body = ir_substitute(r->graph, body, 1, &(struct ir_binding){self, check(r, d.type, 1).subject});
	return planned(r, ir_elaboration_request(&e->core, context, e->core.empty, body));
}

static const struct ir_term *constructor(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, struct definition d, const struct ir_term *label)
{
	const struct ir_term *type = constructor_type(r, e, context, d, label);
	const struct ir_term *formed = p(r, r->data_rules.constructor_type, 3,
		(const struct ir_term *[]){d.schemas, d.seal, label});
	struct ir_sequent ordinary = check(r, p1(r, r->conversion.proof_normalize, type), 1);
	struct ir_sequent derived = check(r, p1(r, r->conversion.proof_normalize, formed), 1);
	assert(derived.kind == IR_COMPUTATION_TYPE && derived.classifier == ordinary.classifier &&
		ir_same_context(&derived, &ordinary) && ir_alpha_equal(derived.subject, ordinary.subject) == 1);
	return p(r, r->data_rules.constructor, 4, (const struct ir_term *[]){d.schemas, formed, d.seal, label});
}

static void type_producers(struct ir_runtime *r, struct ir_elaborator *e,
	struct definition d, const struct ir_term *label)
{
	struct ir_sequent rows = check(r, d.schemas, 1);
	const struct ir_term *wait = ir_language_intrinsic(&r->language, "test_constructor_type_wait_v1", &wait_owner);
	assert(wait && ir_verifier_compute(&r->verifier, (struct ir_rule){&wait_owner, (void *)wait, block}));
	const struct ir_term *blocked = ir_verifier_register(&r->verifier, "test_constructor_type_wait_proof_v1",
		&wait_proof_owner, 0, 0, (void *)wait, waiting);
	assert(blocked);
	for (int mode = 0; mode < 2; ++mode) {
		const struct ir_term *producer = p2(r, r->verifier.proof_require,
			mode ? blocked : ir_universe(&r->pi, "0"), d.schemas);
		const struct ir_term *described = ir_inferred_term(&r->inferred, producer, &rows);
		const struct ir_term *request = ir_elaboration_native(&e->core, r->data_rules.constructor_type, 3,
			(const struct ir_term *[]){described, d.seal, label}); assert(request);
		struct ir_compute work;
		ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
		assert(ir_compute_advance(&work, 10000) == IR_COMPUTE_DONE);
		const struct ir_term *claim = ir_inferred_claim(&r->inferred, work.term); assert(claim);
		struct ir_verification *verification = ir_verification_start(&r->verifier, claim); assert(verification);
		assert(ir_verification_advance(verification, 100000) == (mode ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR));
		ir_verification_destroy(verification);
	}
}

static void value_families(struct ir_runtime *r, struct ir_elaborator *e,
	struct definition box, const struct ir_term *label, const struct ir_term *v0,
	const struct ir_term *v1, const struct ir_term *quoted)
{
	const struct ir_term *empty = p1(r, r->data_rules.captures_empty, r->verifier.proof_empty_context);
	const struct ir_term *canonical = p1(r, r->conversion.proof_head, v0);
	const struct ir_term *raw_rows = p2(r, r->data_rules.capture, box.schemas,
		p2(r, r->data_rules.captures_push, v0, empty));
	const struct ir_term *normal_rows = p2(r, r->data_rules.capture, box.schemas,
		p2(r, r->data_rules.captures_push, canonical, empty));
	const struct ir_term *seal = ir_declaration(&r->language);
	const struct ir_term *type = p(r, r->data_rules.constructor_type, 3,
		(const struct ir_term *[]){raw_rows, seal, label});
	const struct ir_term *ctor = p(r, r->data_rules.constructor, 4,
		(const struct ir_term *[]){raw_rows, type, seal, label});
	const struct ir_term *literal = p1(r, r->conversion.proof_head,
		p1(r, r->cbpv_rules.extract, p2(r, r->pi_rules.application, ctor, quoted)));
	const struct ir_term *target = p2(r, r->data_rules.type, normal_rows, seal);
	const struct ir_term *converted = p2(r, r->conversion.proof_convert, literal, target);
	struct ir_sequent before = check(r, converted, 1);
	const struct ir_term *certificate = p1(r, r->data_rules.value_family, converted);
	struct ir_sequent after = check(r, certificate, 1);
	const struct ir_term *old_family, *family, *target_family, *fields, *old_fields, *field;
	assert(ir_datatype_value_view(&r->datatypes, before.subject, &old_family, NULL, &old_fields));
	assert(ir_datatype_value_view(&r->datatypes, after.subject, &family, NULL, &fields));
	assert(ir_datatype_type_view(&r->datatypes, after.classifier, &target_family, NULL));
	assert(family == target_family && family != old_family && fields == old_fields &&
		after.classifier == before.classifier && ir_same_context(&after, &before));
	assert(ir_datatype_arguments_view(&r->datatypes, fields, &field, NULL) &&
		field == check(r, quoted, 1).subject);
	assert(ir_alpha_equal(field, check(r, p1(r, r->conversion.proof_reduce, quoted), 1).subject) == 0);
	const struct ir_term *rebuilt = planned(r, ir_elaboration_request(&e->core,
		r->verifier.proof_empty_context, e->core.empty, after.subject));
	assert(ir_alpha_equal(check(r, rebuilt, 1).subject, after.subject) == 1);
	const struct ir_term *wrong_rows = p2(r, r->data_rules.capture, box.schemas,
		p2(r, r->data_rules.captures_push, v1, empty));
	check(r, p1(r, r->data_rules.value_family, p2(r, r->conversion.proof_convert,
		literal, p2(r, r->data_rules.type, wrong_rows, seal))), 0);
	check(r, p1(r, r->data_rules.value_family, p2(r, r->conversion.proof_convert,
		literal, p2(r, r->data_rules.type, normal_rows, ir_declaration(&r->language)))), 0);
	check(r, p1(r, r->data_rules.value_family, box.type), 0);
	check(r, p1(r, r->data_rules.value_family, v0), 0);
	const struct ir_term *wait = ir_language_intrinsic(&r->language, "test_value_family_wait_v1", &value_wait_owner);
	assert(wait && ir_verifier_compute(&r->verifier, (struct ir_rule){&value_wait_owner, (void *)wait, block}));
	const struct ir_term *blocked = ir_verifier_register(&r->verifier, "test_value_family_wait_proof_v1",
		&value_proof_owner, 0, 0, (void *)wait, waiting); assert(blocked);
	for (int mode = 0; mode < 2; ++mode) {
		const struct ir_term *producer = p2(r, r->verifier.proof_require,
			mode ? blocked : ir_universe(&r->pi, "0"), converted);
		const struct ir_term *described = ir_inferred_term(&r->inferred, producer, &before);
		const struct ir_term *request = ir_elaboration_native(&e->core, r->data_rules.value_family, 1, &described);
		struct ir_compute work;
		ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
		assert(ir_compute_advance(&work, 10000) == IR_COMPUTE_DONE);
		const struct ir_term *claim = ir_inferred_claim(&r->inferred, work.term); assert(claim);
		struct ir_verification *verification = ir_verification_start(&r->verifier, claim); assert(verification);
		assert(ir_verification_advance(verification, 100000) == (mode ? IR_COMPUTE_BLOCKED : IR_COMPUTE_ERROR));
		ir_verification_destroy(verification);
	}
}

static size_t reconstruction_allocations(size_t after)
{
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *self = key(&r), *x = key(&r);
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *row0 = ir_datatype_schema(&r.datatypes, zero, self->as.reference, f(&r, self, 1));
	const struct ir_term *row1 = ir_datatype_schema(&r.datatypes, succ, self->as.reference,
		ir_pi_type(&r.pi, self, x->as.reference, f(&r, self, 1)));
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, row0,
		ir_datatype_schemas_push(&r.datatypes, row1, r.datatypes.schemas_empty));
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language),
		ir_universe(&r.pi, "0"), r.datatypes.indices_empty, rows);
	const struct ir_term *v0 = ir_datatype_value(&r.datatypes, family, zero, r.datatypes.arguments_empty);
	const struct ir_term *input = ir_datatype_value(&r.datatypes, family, succ,
		ir_datatype_arguments_push(&r.datatypes, v0, r.datatypes.arguments_empty)); assert(input);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_elaboration_request(&e.core, r.verifier.proof_empty_context, e.core.empty, input);
	enum ir_compute_status status = IR_COMPUTE_FAULT;
	if (request) {
		struct ir_compute work;
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		status = ir_compute_advance(&work, 1000000);
	}
	int failed = ir_memory_end(&memory); size_t count = memory.attempts;
	if (after == SIZE_MAX) assert(!failed && status == IR_COMPUTE_DONE);
	else assert(failed == 1 && status == IR_COMPUTE_FAULT);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	struct ir_runtime r; struct ir_elaborator e; assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *g = r.verifier.proof_empty_context, *u0 = ir_universe(&r.pi, "0");
	const struct ir_term *self = key(&r), *n = key(&r), *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *r0 = ir_datatype_schema(&r.datatypes, zero, self->as.reference, f(&r, self, 1));
	const struct ir_term *r1 = ir_datatype_schema(&r.datatypes, succ, self->as.reference,
		ir_pi_type(&r.pi, self, n->as.reference, f(&r, self, 1)));
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes, r0,
		ir_datatype_schemas_push(&r.datatypes, r1, r.datatypes.schemas_empty));
	struct definition nat = define(&r, &e, g, u0, rows), other = define(&r, &e, g, u0, rows);
	type_producers(&r, &e, nat, zero);
	const struct ir_term *z = constructor(&r, &e, g, nat, zero), *s = constructor(&r, &e, g, nat, succ);
	const struct ir_term *v0 = p1(&r, r.cbpv_rules.extract, z);
	const struct ir_term *v1 = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, s, v0));
	const struct ir_term *v2 = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, s, v1));
	struct ir_sequent first = check(&r, p1(&r, r.conversion.proof_head, v2), 1);
	const struct ir_term *family, *label, *fields, *field;
	assert(first.kind == IR_VALUE && ir_alpha_equal(first.classifier, check(&r, nat.type, 1).subject) == 1);
	assert(ir_datatype_value_view(&r.datatypes, first.subject, &family, &label, &fields) && label == succ);
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &field, &fields) && fields == r.datatypes.arguments_empty);
	assert(ir_alpha_equal(field, check(&r, v1, 1).subject) == 1);
	struct ir_sequent full = check(&r, p1(&r, r.conversion.proof_reduce, v2), 1);
	const struct ir_term *cursor = full.subject;
	for (size_t i = 2; i; --i) {
		assert(ir_datatype_value_view(&r.datatypes, cursor, &family, &label, &fields) && label == succ);
		assert(ir_datatype_arguments_view(&r.datatypes, fields, &cursor, &fields) && fields == r.datatypes.arguments_empty);
	}
	assert(ir_datatype_value_view(&r.datatypes, cursor, &family, &label, &fields) && label == zero && fields == r.datatypes.arguments_empty);
	check(&r, p1(&r, r.conversion.proof_head, nat.type), 0);
	check(&r, p1(&r, r.conversion.proof_head, nat.schemas), 0);
	check(&r, p1(&r, r.conversion.proof_head, g), 0);
	check(&r, ir_sequent_term(&r.verifier, &full), 0);
	const struct ir_term *cz = constructor_type(&r, &e, g, nat, zero);
	check(&r, p(&r, r.data_rules.constructor_type, 3, (const struct ir_term *[]){nat.type, nat.seal, zero}), 0);
	check(&r, p(&r, r.data_rules.constructor_type, 3, (const struct ir_term *[]){nat.schemas, u0, zero}), 0);
	check(&r, p(&r, r.data_rules.constructor_type, 3, (const struct ir_term *[]){nat.schemas, nat.seal,
		ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "missing", 7)}), 0);
	check(&r, p(&r, r.data_rules.constructor, 4, (const struct ir_term *[]){nat.schemas, cz, other.seal, zero}), 0);
	check(&r, p(&r, r.data_rules.constructor, 4, (const struct ir_term *[]){nat.schemas, nat.type, nat.seal, zero}), 0);
	check(&r, p(&r, r.data_rules.constructor, 4, (const struct ir_term *[]){nat.schemas, cz, nat.seal, succ}), 0);
	check(&r, p(&r, r.data_rules.constructor, 4, (const struct ir_term *[]){nat.schemas, cz, nat.seal,
		ir_label(&r.scalars, IR_LABEL_COMPILE, "zero", 4)}), 0);
	check(&r, p2(&r, r.pi_rules.application, s, p1(&r, r.cbpv_rules.extract, constructor(&r, &e, g, other, zero))), 0);
	/* Dependent fields use ordinary Pi application: first a type A, then x:A. */
	const struct ir_term *a = key(&r), *x = key(&r), *pack_label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "pack", 4);
	const struct ir_term *pack_body = ir_pi_type(&r.pi, u0, a->as.reference,
		ir_pi_type(&r.pi, a, x->as.reference, f(&r, self, 1)));
	const struct ir_term *pack_row = ir_datatype_schema(&r.datatypes, pack_label, self->as.reference, pack_body);
	struct definition pack = define(&r, &e, g, ir_universe(&r.pi, "1"),
		ir_datatype_schemas_push(&r.datatypes, pack_row, r.datatypes.schemas_empty));
	const struct ir_term *pk = constructor(&r, &e, g, pack, pack_label);
	const struct ir_term *nat_value = p1(&r, r.pi_rules.type_value, nat.type);
	const struct ir_term *partial = p2(&r, r.pi_rules.application, pk, nat_value);
	struct ir_sequent partially = check(&r, p1(&r, r.conversion.proof_head, partial), 1);
	const struct ir_term *domain;
	assert(partially.kind == IR_COMPUTATION && ir_typed_lambda_view(&r.pi, partially.subject, &domain, NULL, NULL));
	assert(ir_alpha_equal(domain, check(&r, nat.type, 1).subject) == 1);
	const struct ir_term *packed = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, partial, v0));
	struct ir_sequent pv = check(&r, p1(&r, r.conversion.proof_head, packed), 1);
	assert(ir_datatype_value_view(&r.datatypes, pv.subject, &family, &label, &fields) && label == pack_label);
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &field, &fields) && ir_alpha_equal(field, check(&r, nat.type, 1).subject) == 1);
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &field, &fields) && fields == r.datatypes.arguments_empty);
	assert(ir_alpha_equal(field, check(&r, v0, 1).subject) == 1);
	check(&r, p2(&r, r.pi_rules.application, partial, p1(&r, r.cbpv_rules.extract, constructor(&r, &e, g, other, zero))), 0);
	const struct ir_term *reconstructed = planned(&r, ir_elaboration_request(&e.core, g, e.core.empty, pv.subject));
	assert(ir_alpha_equal(check(&r, reconstructed, 1).subject, pv.subject) == 1);
	/* Head reduction retains a reducible computation inside THUNK. */
	const struct ir_term *ui = p2(&r, r.pi_rules.universe, g, u0);
	const struct ir_term *returned = p1(&r, r.cbpv_rules.return_, p1(&r, r.pi_rules.type_value, ui));
	const struct ir_term *nested = p1(&r, r.cbpv_rules.thunk,
		p1(&r, r.cbpv_rules.force, p1(&r, r.cbpv_rules.thunk, returned)));
	struct ir_sequent h = check(&r, p1(&r, r.conversion.proof_head, nested), 1);
	struct ir_sequent nf = check(&r, p1(&r, r.conversion.proof_reduce, nested), 1);
	assert(ir_alpha_equal(h.subject, check(&r, nested, 1).subject) == 1 && ir_alpha_equal(h.subject, nf.subject) == 0);
	const struct ir_term *box_label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3);
	const struct ir_term *quoted = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1,
		(const struct ir_term *[]){f(&r, ir_universe(&r.pi, "1"), 1)});
	const struct ir_term *box_row = ir_datatype_schema(&r.datatypes, box_label, self->as.reference,
		ir_pi_type(&r.pi, quoted, x->as.reference, f(&r, self, 1)));
	struct definition box = define(&r, &e, g, ir_universe(&r.pi, "2"),
		ir_datatype_schemas_push(&r.datatypes, box_row, r.datatypes.schemas_empty));
	const struct ir_term *boxed = p1(&r, r.cbpv_rules.extract,
		p2(&r, r.pi_rules.application, constructor(&r, &e, g, box, box_label), nested));
	struct ir_sequent stored = check(&r, p1(&r, r.conversion.proof_head, boxed), 1);
	const struct ir_term *rebuilt = planned(&r, ir_elaboration_request(&e.core, g, e.core.empty, stored.subject));
	assert(ir_datatype_value_view(&r.datatypes, check(&r, rebuilt, 1).subject, NULL, NULL, &fields));
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &field, NULL) && ir_alpha_equal(field, h.subject) == 1);
	struct ir_sequent stored_nf = check(&r, p1(&r, r.conversion.proof_reduce, boxed), 1);
	assert(ir_alpha_equal(stored.subject, stored_nf.subject) == 0);
	value_families(&r, &e, box, box_label, v0, v1, nested);
	/* A partial computation is stored only through U/THUNK. Its force cannot
	 * be used as a value argument or extracted as if it were TOTAL. */
	const struct ir_term *partial_f = f(&r, ir_universe(&r.pi, "1"), 0);
	quoted = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &partial_f);
	box_row = ir_datatype_schema(&r.datatypes, box_label, self->as.reference,
		ir_pi_type(&r.pi, quoted, x->as.reference, f(&r, self, 1)));
	struct definition partial_box = define(&r, &e, g, ir_universe(&r.pi, "2"),
		ir_datatype_schemas_push(&r.datatypes, box_row, r.datatypes.schemas_empty));
	const struct ir_term *quoted_proof = planned(&r, ir_elaboration_request(&e.core, g, e.core.empty, quoted));
	const struct ir_term *q = key(&r);
	const struct ir_term *gq = p(&r, r.verifier.proof_context_extend, 3, (const struct ir_term *[]){g, quoted_proof, q});
	const struct ir_term *qv = p2(&r, r.verifier.proof_variable, gq, q);
	const struct ir_term *forced_q = p1(&r, r.cbpv_rules.force, qv);
	const struct ir_term *ctor_q = p2(&r, r.verifier.proof_weaken,
		constructor(&r, &e, g, partial_box, box_label), gq);
	const struct ir_term *thunk_q = p1(&r, r.cbpv_rules.thunk, forced_q);
	boxed = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, ctor_q, thunk_q));
	stored = check(&r, p1(&r, r.conversion.proof_head, boxed), 1);
	rebuilt = planned(&r, ir_elaboration_request(&e.core, gq, e.core.empty, stored.subject));
	assert(ir_datatype_value_view(&r.datatypes, check(&r, rebuilt, 1).subject, NULL, NULL, &fields));
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &field, NULL) && ir_alpha_equal(field, check(&r, thunk_q, 1).subject) == 1);
	check(&r, p1(&r, r.cbpv_rules.extract, forced_q), 0);
	check(&r, p2(&r, r.pi_rules.application, ctor_q, forced_q), 0);
	struct ir_compute head_work;
	ir_compute_init(&head_work, r.graph, r.verifier.computations, r.verifier.computation_count,
		ir_conversion_head_request(&r.conversion, h.subject), IR_WEAK_HEAD);
	assert(ir_compute_advance(&head_work, 10000) == IR_COMPUTE_DONE);
	assert(ir_conversion_head(&r.conversion, head_work.term, NULL) && !ir_conversion_normal(&r.conversion, head_work.term, NULL));
	check(&r, head_work.term, 0);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t count = reconstruction_allocations(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) reconstruction_allocations(i);
	printf("constructors: checked membership, dependent currying, nominal separation, capture congruence with exact quoted fields, producer guards, non-forcing head reduction and %zu reconstruction faults passed\n", count);
	return 0;
}
