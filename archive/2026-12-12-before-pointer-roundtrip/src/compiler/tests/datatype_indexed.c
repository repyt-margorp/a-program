#include "elaborator.h"
#include "datatype_signature.h"
#include "declaration.h"
#include "module.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *p(struct ir_runtime *r, const struct ir_term *op, size_t n, const struct ir_term *const *a)
{ return ir_proof(&r->verifier, op, n, a); }
static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a)
{ return p(r, op, 1, &a); }
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return p(r, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return p(r, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *key(struct ir_runtime *r)
{ return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *universe(struct ir_runtime *r, const struct ir_term *g, const char *level)
{ return p2(r, r->pi_rules.universe, g, ir_universe(&r->pi, level)); }
static const struct ir_term *variable(struct ir_runtime *r, const struct ir_term *g, const struct ir_term *x)
{ return p2(r, r->verifier.proof_variable, g, x); }
static const struct ir_term *f(struct ir_runtime *r, const struct ir_term *a)
{ return p3(r, r->cbpv_rules.f, a, r->cbpv.total, r->cbpv.empty_effects); }
static const struct ir_term *apply_code(struct ir_runtime *r, const struct ir_term *code, const struct ir_term *value)
{ return p1(r, r->cbpv_rules.extract, p2(r, r->pi_rules.application, p1(r, r->cbpv_rules.force, code), value)); }
static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *certificate, int valid)
{
	assert(certificate);
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 1000000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "indexed expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0}; assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}
static const struct ir_term *constructor(struct ir_runtime *r, const struct ir_term *rows, const struct ir_term *schema,
	const struct ir_term *self_context, const struct ir_term *code, const struct ir_term *seal, const struct ir_term *label)
{
	const struct ir_term *map = p3(r, r->maps.proof_extend, p1(r, r->maps.proof_empty, r->verifier.proof_empty_context), self_context, code);
	const struct ir_term *actual = p2(r, r->maps.proof_substitute, schema, map); check(r, actual, 1);
	const struct ir_term *derived = p3(r, r->data_rules.constructor_type, rows, seal, label);
	struct ir_sequent old = check(r, p1(r, r->conversion.proof_normalize, actual), 1);
	struct ir_sequent formed = check(r, p1(r, r->conversion.proof_normalize, derived), 1);
	assert(formed.kind == IR_COMPUTATION_TYPE && formed.classifier == old.classifier &&
		ir_same_context(&formed, &old) && ir_alpha_equal(formed.subject, old.subject) == 1);
	return p(r, r->data_rules.constructor, 4, (const struct ir_term *[]){rows, derived, seal, label});
}

static struct ir_sequent reconstruct(struct ir_runtime *r, struct ir_elaborator *e, const struct ir_term *input, int valid)
{
	const struct ir_term *task = ir_elaboration_request(&e->core, r->verifier.proof_empty_context, e->core.empty, input); assert(task);
	struct ir_compute work; ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, task, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 1000000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "indexed reconstruction expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	if (!valid) return (struct ir_sequent){0};
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, work.term); assert(certificate);
	return check(r, certificate, 1);
}

int main(int argc, char **argv)
{
	struct ir_runtime r; struct ir_elaborator elaborator; assert(ir_runtime_init(&r) && ir_elaborator_init(&elaborator, &r));
	const struct ir_term *e = r.verifier.proof_empty_context, *i = key(&r), *s = key(&r), *a = key(&r), *child = key(&r);
	const struct ir_term *u0 = universe(&r, e, "0"), *u1 = universe(&r, e, "1"), *u2 = universe(&r, e, "2");
	const struct ir_term *gi = p3(&r, r.verifier.proof_context_extend, e, u1, i);
	const struct ir_term *sig = p3(&r, r.data_rules.signature_push, u1, p1(&r, r.data_rules.signature, universe(&r, gi, "2")), i);
	const struct ir_term *kind = p1(&r, r.data_rules.signature_kind, sig);
	const struct ir_term *gs = p3(&r, r.verifier.proof_context_extend, e, kind, s);
	const struct ir_term *domain = p2(&r, r.verifier.proof_weaken, u1, gs);
	const struct ir_term *gsa = p3(&r, r.verifier.proof_context_extend, gs, domain, a);
	const struct ir_term *fiber = p1(&r, r.pi_rules.value_type, apply_code(&r, variable(&r, gsa, s), variable(&r, gsa, a)));
	const struct ir_term *box_schema = p3(&r, r.pi_rules.pi_type, domain, f(&r, fiber), a);
	const struct ir_term *gsac = p3(&r, r.verifier.proof_context_extend, gsa, fiber, child);
	const struct ir_term *node_schema = p3(&r, r.pi_rules.pi_type, domain,
		p3(&r, r.pi_rules.pi_type, fiber, f(&r, p2(&r, r.verifier.proof_weaken, fiber, gsac)), child), a);
	const struct ir_term *box = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3), *node = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "node", 4);
	const struct ir_term *box_row = p(&r, r.data_rules.schema, 4, (const struct ir_term *[]){sig, box_schema, box, s});
	const struct ir_term *node_row = p(&r, r.data_rules.schema, 4, (const struct ir_term *[]){sig, node_schema, node, s});
	check(&r, box_row, 1); check(&r, node_row, 1);
	const struct ir_term *rows = p2(&r, r.data_rules.schemas_push, box_row, p2(&r, r.data_rules.schemas_push, node_row, p1(&r, r.data_rules.schemas_empty, sig)));
	const struct ir_term *seal = ir_declaration(&r.language), *code = p2(&r, r.data_rules.code, rows, seal);
	struct ir_sequent c = check(&r, code, 1);
	assert(c.kind == IR_VALUE && ir_alpha_equal(c.classifier, check(&r, kind, 1).subject) == 1);
	check(&r, p1(&r, r.pi_rules.value_type, code), 0); check(&r, p2(&r, r.data_rules.type, rows, seal), 0);
	const struct ir_term *bc = constructor(&r, rows, box_schema, gs, code, seal, box), *nc = constructor(&r, rows, node_schema, gs, code, seal, node);
	check(&r, bc, 1); check(&r, nc, 1);
	const struct ir_term *index0 = p1(&r, r.pi_rules.type_value, u0), *index1 = p1(&r, r.pi_rules.type_value, p1(&r, r.cbpv_rules.u, f(&r, u0)));
	const struct ir_term *fiber0 = p1(&r, r.pi_rules.value_type, p1(&r, r.conversion.proof_head, apply_code(&r, code, index0)));
	struct ir_sequent t = check(&r, fiber0, 1);
	const struct ir_term *indices, *value, *tail;
	assert(t.classifier == ir_universe(&r.pi, "2") && ir_datatype_type_view(&r.datatypes, t.subject, NULL, &indices));
	assert(ir_datatype_arguments_view(&r.datatypes, indices, &value, &tail) && value == ir_universe(&r.pi, "0") && tail == r.datatypes.indices_empty);
	const struct ir_term *box0 = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, bc, index0)), *box1 = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, bc, index1));
	check(&r, box0, 1); check(&r, box1, 1);
	const struct ir_term *literal0 = p2(&r, r.conversion.proof_convert,
		p1(&r, r.conversion.proof_head, box0), fiber0);
	struct ir_sequent unchanged = check(&r, p1(&r, r.data_rules.value_family, literal0), 1);
	assert(unchanged.subject == check(&r, literal0, 1).subject && unchanged.classifier == t.subject);
	const struct ir_term *fiber1 = p1(&r, r.pi_rules.value_type,
		p1(&r, r.conversion.proof_head, apply_code(&r, code, index1)));
	check(&r, p1(&r, r.data_rules.value_family, p2(&r, r.conversion.proof_convert, literal0, fiber1)), 0);
	const struct ir_term *partial = p2(&r, r.pi_rules.application, nc, index0);
	const struct ir_term *node0 = p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, partial, box0));
	struct ir_sequent n = check(&r, p1(&r, r.conversion.proof_reduce, node0), 1);
	const struct ir_term *label, *fields;
	assert(ir_datatype_value_view(&r.datatypes, n.subject, NULL, &label, &fields) && label == node);
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &value, &fields) && value == ir_universe(&r.pi, "0"));
	assert(ir_datatype_arguments_view(&r.datatypes, fields, &value, &fields) && fields == r.datatypes.arguments_empty);
	assert(ir_datatype_value_view(&r.datatypes, value, NULL, &label, NULL) && label == box);
	check(&r, p2(&r, r.pi_rules.application, partial, box1), 0);
	check(&r, apply_code(&r, code, p1(&r, r.pi_rules.type_value, u1)), 0);
	check(&r, p2(&r, r.pi_rules.application, bc, p1(&r, r.pi_rules.type_value, u1)), 0);
	const struct ir_term *foreign_seal = ir_declaration(&r.language), *foreign_code = p2(&r, r.data_rules.code, rows, foreign_seal);
	const struct ir_term *foreign_bc = constructor(&r, rows, box_schema, gs, foreign_code, foreign_seal, box);
	check(&r, p2(&r, r.pi_rules.application, partial, p1(&r, r.cbpv_rules.extract, p2(&r, r.pi_rules.application, foreign_bc, index0))), 0);
	const struct ir_term *wrong_result = p3(&r, r.pi_rules.pi_type, domain, f(&r, universe(&r, gsa, "1")), a);
	check(&r, p(&r, r.data_rules.schema, 4, (const struct ir_term *[]){sig, wrong_result, box, s}), 0);
	check(&r, p2(&r, r.data_rules.schemas_push, box_row, p1(&r, r.data_rules.schemas_empty, p1(&r, r.data_rules.signature, u2))), 0);
	const struct ir_term *map = p3(&r, r.maps.proof_extend, p1(&r, r.maps.proof_empty, e), gs, code);
	check(&r, p2(&r, r.data_hott.constructor, p2(&r, r.maps.proof_substitute, box_schema, map), bc), 1);
	struct ir_sequent rebuilt = reconstruct(&r, &elaborator, c.subject, 1);
	assert(rebuilt.kind == IR_VALUE && ir_alpha_equal(rebuilt.classifier, c.classifier) == 1);
	rebuilt = reconstruct(&r, &elaborator, t.subject, 1);
	assert(rebuilt.kind == IR_VALUE_TYPE && ir_alpha_equal(rebuilt.subject, t.subject) == 1);
	rebuilt = reconstruct(&r, &elaborator, check(&r, nc, 1).subject, 1);
	assert(rebuilt.kind == IR_COMPUTATION);
	rebuilt = reconstruct(&r, &elaborator, n.subject, 1);
	assert(rebuilt.kind == IR_VALUE && ir_alpha_equal(rebuilt.subject, n.subject) == 1);
	const struct ir_term *family;
	assert(ir_datatype_type_view(&r.datatypes, t.subject, &family, NULL));
	reconstruct(&r, &elaborator, ir_datatype_type(&r.datatypes, family, r.datatypes.indices_empty), 0);
	reconstruct(&r, &elaborator, ir_datatype_type(&r.datatypes, family,
		ir_datatype_arguments_push(&r.datatypes, ir_universe(&r.pi, "1"), r.datatypes.indices_empty)), 0);
	/* Reconstruct a genuinely dependent index telescope A:U1, x:A. */
	const struct ir_term *ga = p3(&r, r.verifier.proof_context_extend, e, u1, a);
	const struct ir_term *at = p1(&r, r.pi_rules.value_type, variable(&r, ga, a));
	const struct ir_term *gax = p3(&r, r.verifier.proof_context_extend, ga, at, child);
	const struct ir_term *dependent = p3(&r, r.data_rules.signature_push, u1,
		p3(&r, r.data_rules.signature_push, at, p1(&r, r.data_rules.signature, universe(&r, gax, "0")), child), a);
	const struct ir_term *dependent_code = p2(&r, r.data_rules.code, p1(&r, r.data_rules.schemas_empty, dependent), seal);
	struct ir_sequent dc = check(&r, dependent_code, 1);
	rebuilt = reconstruct(&r, &elaborator, dc.subject, 1);
	assert(ir_alpha_equal(rebuilt.classifier, dc.classifier) == 1);
	const struct ir_term *checked_signature = check(&r, sig, 1).subject, *sig_domain, *sig_tail;
	const struct ir_object *sig_binder;
	assert(ir_datatype_indices_view(&r.datatypes, checked_signature, &sig_domain, NULL, &sig_binder, &sig_tail));
	const struct ir_term *forged_signature = ir_datatype_indices_push(&r.datatypes, sig_domain, ir_universe(&r.pi, "0"), sig_binder, sig_tail);
	const struct ir_term *forged_family = ir_datatype_family(&r.datatypes, seal, ir_universe(&r.pi, "2"), forged_signature, r.datatypes.schemas_empty);
	reconstruct(&r, &elaborator, ir_datatype_code(&r.datatypes, forged_family, r.datatypes.indices_empty), 0);
	if (argc == 2) {
		struct ir_module module; ir_module_init(&module, &r.pi); module.artifact = 1;
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, "main", p1(&r, r.conversion.proof_reduce, node0), NULL));
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, "T", fiber0, NULL));
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, "code", code, NULL));
		assert(ir_module_save(argv[1], &module, NULL)); ir_module_destroy(&module);
	} else assert(argc == 1);
	ir_elaborator_destroy(&elaborator); assert(ir_runtime_destroy(&r));
	puts("datatype-indexed: declared codes, dependent fibers, recursive fields, shared raw reconstruction, constructor reduction and rejected wrong indices/seals/signatures/phases/action passed");
	return 0;
}
