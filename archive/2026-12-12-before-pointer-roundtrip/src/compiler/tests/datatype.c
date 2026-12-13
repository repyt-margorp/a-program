#include "runtime.h"
#include "declaration.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a)
{ return ir_proof(&r->verifier, op, 1, &a); }
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return ir_proof(&r->verifier, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return ir_proof(&r->verifier, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *p4(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a,
	const struct ir_term *b, const struct ir_term *c, const struct ir_term *d)
{ return ir_proof(&r->verifier, op, 4, (const struct ir_term *[]){a, b, c, d}); }
static const struct ir_term *universe(struct ir_runtime *r, const struct ir_term *g, const char *level)
{ return p2(r, r->pi_rules.universe, g, ir_universe(&r->pi, level)); }
static const struct ir_term *variable(struct ir_runtime *r, const struct ir_term *g, const struct ir_term *x)
{ return p2(r, r->verifier.proof_variable, g, x); }
static const struct ir_term *f(struct ir_runtime *r, const struct ir_term *a)
{ return p3(r, r->cbpv_rules.f, a, r->cbpv.total, r->cbpv.empty_effects); }
static const struct ir_term *binder(struct ir_runtime *r)
{ return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL)); }

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *proof, int valid)
{
	assert(proof);
	struct ir_verification *v = ir_verification_start(&r->verifier, proof); assert(v);
	struct ir_sequent result = {0};
	enum ir_compute_status status = ir_verification_advance(v, 100000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "datatype expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}

int main(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *e = r.verifier.proof_empty_context, *u0 = universe(&r, e, "0");
	const struct ir_term *sig = p1(&r, r.data_rules.signature, u0);
	const struct ir_term *empty = p1(&r, r.data_rules.schemas_empty, sig);
	const struct ir_term *s = binder(&r), *x = binder(&r);
	const struct ir_term *gs = p3(&r, r.verifier.proof_context_extend, e, u0, s);
	const struct ir_term *self = p1(&r, r.pi_rules.value_type, variable(&r, gs, s));
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *one = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "one", 3);
	const struct ir_term *rz = p4(&r, r.data_rules.schema, sig, f(&r, self), zero, s);
	const struct ir_term *ro = p4(&r, r.data_rules.schema, sig, f(&r, self), one, s);
	const struct ir_term *rows = p2(&r, r.data_rules.schemas_push, rz, p2(&r, r.data_rules.schemas_push, ro, empty));
	const struct ir_term *seal_a = ir_declaration(&r.language), *seal_b = ir_declaration(&r.language);
	const struct ir_term *ta = p2(&r, r.data_rules.type, rows, seal_a), *tb = p2(&r, r.data_rules.type, rows, seal_b);
	struct ir_sequent a = check(&r, ta, 1), b = check(&r, tb, 1);
	assert(a.kind == IR_VALUE_TYPE && a.context == r.verifier.empty_context && a.classifier == ir_universe(&r.pi, "0"));
	assert(ir_alpha_equal(a.subject, b.subject) == 0 && seal_a != seal_b);
	assert(check(&r, p2(&r, r.data_rules.type, rows, seal_a), 1).subject == a.subject);
	const struct ir_term *family, *indices, *token, *bound, *schemas;
	assert(ir_datatype_type_view(&r.datatypes, a.subject, &family, &indices) && indices == r.datatypes.indices_empty);
	assert(ir_datatype_family_view(&r.datatypes, family, &token, &bound, &indices, &schemas) && token == seal_a && bound == a.classifier);
	/* A native identity cannot acquire a different seal by fixed conversion. */
	const struct ir_term *va = p1(&r, r.pi_rules.type_value, ta), *vb = p1(&r, r.pi_rules.type_value, tb);
	const struct ir_term *identity = p2(&r, r.hott_rules.reflexivity, u0, va);
	const struct ir_term *foreign = p3(&r, r.hott_rules.instance, p1(&r, r.hott_rules.diagonal, u0), va, vb);
	check(&r, identity, 1); check(&r, p2(&r, r.conversion.proof_convert, identity, foreign), 0);

	const struct ir_term *gx = p3(&r, r.verifier.proof_context_extend, gs, self, x);
	const struct ir_term *body = f(&r, p2(&r, r.verifier.proof_weaken, self, gx));
	const struct ir_term *ctor = p3(&r, r.pi_rules.pi_type, self, body, x);
	const struct ir_term *succ = p4(&r, r.data_rules.schema, sig, ctor, one, s);
	check(&r, p2(&r, r.data_rules.type, p2(&r, r.data_rules.schemas_push, succ, empty), seal_a), 1);
	check(&r, p2(&r, r.data_rules.schemas_push, rz, p2(&r, r.data_rules.schemas_push, rz, empty)), 0);
	check(&r, p2(&r, r.data_rules.type, rows, s), 0);
	check(&r, p4(&r, r.data_rules.schema, sig, ctor, one, binder(&r)), 0);
	check(&r, p4(&r, r.data_rules.schema, sig, ctor,
		ir_label(&r.scalars, IR_LABEL_COMPILE, "one", 3), s), 0);
	check(&r, p4(&r, r.data_rules.schema, sig,
		p3(&r, r.cbpv_rules.f, self, r.cbpv.unspecified, r.cbpv.empty_effects), zero, s), 0);
	/* Positive U(F TOTAL empty self) fields share the Acc position contract. */
	const struct ir_term *thunk_type = p1(&r, r.cbpv_rules.u, f(&r, self));
	const struct ir_term *gt = p3(&r, r.verifier.proof_context_extend, gs, thunk_type, x);
	const struct ir_term *nested = p3(&r, r.pi_rules.pi_type, thunk_type,
		f(&r, p2(&r, r.verifier.proof_weaken, self, gt)), x);
	assert(check(&r, nested, 1).classifier == ir_universe(&r.pi, "0"));
	check(&r, p4(&r, r.data_rules.schema, sig, nested, zero, s), 1);
	const struct ir_term *partial_thunk = p1(&r, r.cbpv_rules.u,
		p3(&r, r.cbpv_rules.f, self, r.cbpv.unspecified, r.cbpv.empty_effects));
	const struct ir_term *gp = p3(&r, r.verifier.proof_context_extend, gs, partial_thunk, x);
	const struct ir_term *partial_nested = p3(&r, r.pi_rules.pi_type, partial_thunk,
		f(&r, p2(&r, r.verifier.proof_weaken, self, gp)), x);
	check(&r, p4(&r, r.data_rules.schema, sig, partial_nested, zero, s), 0);
	/* A thunked function with self in its domain is a negative recursive field,
	 * even though its ordinary Pi/U formation has the correct universe. */
	const struct ir_term *y = binder(&r), *gy = p3(&r, r.verifier.proof_context_extend, gs, self, y);
	const struct ir_term *negative_field = p1(&r, r.cbpv_rules.u,
		p3(&r, r.pi_rules.pi_type, self, f(&r, p2(&r, r.verifier.proof_weaken, self, gy)), y));
	const struct ir_term *gn = p3(&r, r.verifier.proof_context_extend, gs, negative_field, x);
	const struct ir_term *negative = p3(&r, r.pi_rules.pi_type, negative_field,
		f(&r, p2(&r, r.verifier.proof_weaken, self, gn)), x);
	assert(check(&r, negative, 1).classifier == ir_universe(&r.pi, "0"));
	check(&r, p4(&r, r.data_rules.schema, sig, negative, zero, s), 0);
	/* Constructor universe closure uses the existing Pi/F maximum. */
	const struct ir_term *high_domain = universe(&r, gs, "0");
	const struct ir_term *gh = p3(&r, r.verifier.proof_context_extend, gs, high_domain, x);
	const struct ir_term *high = p3(&r, r.pi_rules.pi_type, high_domain,
		f(&r, p2(&r, r.verifier.proof_weaken, self, gh)), x);
	assert(check(&r, high, 1).classifier == ir_universe(&r.pi, "1"));
	check(&r, p4(&r, r.data_rules.schema, sig, high, zero, s), 0);

	/* Definitional direct recursion is recognized after shared normalization. */
	const struct ir_term *t = binder(&r), *dt = universe(&r, gs, "0");
	const struct ir_term *garg = p3(&r, r.verifier.proof_context_extend, gs, dt, t);
	const struct ir_term *id = p3(&r, r.pi_rules.lambda, dt, p1(&r, r.cbpv_rules.return_, variable(&r, garg, t)), t);
	const struct ir_term *expr = p1(&r, r.pi_rules.value_type, p1(&r, r.cbpv_rules.extract,
		p2(&r, r.pi_rules.application, id, variable(&r, gs, s))));
	const struct ir_term *ge = p3(&r, r.verifier.proof_context_extend, gs, expr, x);
	const struct ir_term *converted = p3(&r, r.pi_rules.pi_type, expr,
		f(&r, p2(&r, r.verifier.proof_weaken, self, ge)), x);
	struct ir_sequent row = check(&r, p4(&r, r.data_rules.schema, sig, converted, one, s), 1);
	const struct ir_term *normal, *domain;
	assert(ir_datatype_schema_view(&r.datatypes, row.subject, NULL, NULL, &normal));
	assert(ir_pi_view(&r.pi, normal, &domain, NULL, NULL) && domain == s);

	/* Ambient parameters remain normal edges and reindex through the common map. */
	const struct ir_term *parameter = binder(&r), *s1 = binder(&r), *x1 = binder(&r);
	const struct ir_term *u1 = universe(&r, e, "1"), *ga = p3(&r, r.verifier.proof_context_extend, e, u1, parameter);
	const struct ir_term *sig_a = p1(&r, r.data_rules.signature, universe(&r, ga, "1"));
	const struct ir_term *gas = p3(&r, r.verifier.proof_context_extend, ga, universe(&r, ga, "1"), s1);
	const struct ir_term *pa = p1(&r, r.pi_rules.value_type, variable(&r, gas, parameter));
	const struct ir_term *gax = p3(&r, r.verifier.proof_context_extend, gas, pa, x1);
	const struct ir_term *ps = p1(&r, r.pi_rules.value_type, variable(&r, gax, s1));
	const struct ir_term *param_row = p4(&r, r.data_rules.schema, sig_a,
		p3(&r, r.pi_rules.pi_type, pa, f(&r, ps), x1), zero, s1);
	const struct ir_term *param_rows = p2(&r, r.data_rules.schemas_push, param_row, p1(&r, r.data_rules.schemas_empty, sig_a));
	const struct ir_term *param_type = p2(&r, r.data_rules.type, param_rows, seal_a);
	a = check(&r, param_type, 1); assert(ir_free_occurs(a.subject, parameter->as.reference) == 1);
	const struct ir_term *map = p3(&r, r.maps.proof_extend, p1(&r, r.maps.proof_empty, e), ga, p1(&r, r.pi_rules.type_value, u0));
	b = check(&r, p2(&r, r.maps.proof_substitute, param_type, map), 1);
	assert(b.context == r.verifier.empty_context && ir_free_occurs(b.subject, parameter->as.reference) == 0);
	const struct ir_term *expected = ir_substitute(r.graph, a.subject, 1,
		&(struct ir_binding){parameter->as.reference, ir_universe(&r.pi, "0")});
	assert(expected && ir_alpha_equal(expected, b.subject) == 1);
	/* Data-shaped sequents grant neither signature nor schema admission. */
	struct ir_sequent displayed = check(&r, sig, 1); displayed.kind = IR_DATA;
	assert(!ir_datatype_signature_view(&r.data_rules, &displayed, NULL));
	check(&r, ir_sequent_term(&r.verifier, &displayed), 0);
	assert(ir_runtime_destroy(&r));
	puts("datatype: native schemas, nominal seals, fresh scope, universe/quality guards, normalized recursion and typed ambient reindexing passed");
	return 0;
}
