#include "runtime.h"
#include "datatype_signature.h"
#include "declaration.h"
#include "module.h"
#include "memory.h"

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
static const struct ir_term *weaken(struct ir_runtime *r, const struct ir_term *a, const struct ir_term *g)
{ return p2(r, r->verifier.proof_weaken, a, g); }
static const struct ir_term *variable(struct ir_runtime *r, const struct ir_term *g, const struct ir_term *x)
{ return p2(r, r->verifier.proof_variable, g, x); }
static const struct ir_term *extend(struct ir_runtime *r, const struct ir_term *g, const struct ir_term *a, const struct ir_term *x)
{ return p3(r, r->verifier.proof_context_extend, g, a, x); }
static const struct ir_term *f(struct ir_runtime *r, const struct ir_term *a)
{ return p3(r, r->cbpv_rules.f, a, r->cbpv.total, r->cbpv.empty_effects); }
static const struct ir_term *application(struct ir_runtime *r, const struct ir_term *fn, const struct ir_term *x)
{ return p2(r, r->pi_rules.application, fn, x); }
static const struct ir_term *apply_code(struct ir_runtime *r, const struct ir_term *code, const struct ir_term *index)
{
	const struct ir_term *applied = application(r, p1(r, r->cbpv_rules.force, code), index);
	return p1(r, r->cbpv_rules.extract, applied);
}
static const struct ir_term *fiber(struct ir_runtime *r, const struct ir_term *code, const struct ir_term *index)
{ return p1(r, r->pi_rules.value_type, p1(r, r->conversion.proof_head, apply_code(r, code, index))); }
static struct ir_sequent check_at(struct ir_runtime *r, const struct ir_term *proof, int valid, int line)
{
	assert(proof);
	struct ir_verification *v = ir_verification_start(&r->verifier, proof); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 1000000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "indexed induction line %d expected %d, status %d\n", line, valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0}; assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}
#define check(r, proof, valid) check_at(r, proof, valid, __LINE__)
static const struct ir_term *constructor(struct ir_runtime *r, const struct ir_term *rows, const struct ir_term *schema,
	const struct ir_term *self_context, const struct ir_term *code, const struct ir_term *seal, const struct ir_term *label)
{
	const struct ir_term *map = p3(r, r->maps.proof_extend, p1(r, r->maps.proof_empty, r->verifier.proof_empty_context), self_context, code);
	const struct ir_term *actual = p2(r, r->maps.proof_substitute, schema, map);
	return p(r, r->data_rules.constructor, 4, (const struct ir_term *[]){rows, actual, seal, label});
}
static const struct ir_term *induct(struct ir_runtime *r, const struct ir_term *frame, const struct ir_term *branches,
	const struct ir_term *type, const struct ir_term *value, const struct ir_term *result)
{ return p(r, r->induction_rules.induction, 5, (const struct ir_term *[]){frame, branches, type, value, result}); }

static size_t branch_allocations(size_t failure_after, int template)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *i = key(&r), *s = key(&r), *a = key(&r), *child = key(&r), *ih = key(&r), *z = key(&r);
	const struct ir_term *sig = ir_datatype_indices_push(&r.datatypes, ir_universe(&r.pi, "0"),
		ir_universe(&r.pi, "1"), i->as.reference, r.datatypes.indices_empty);
	const struct ir_term *indices = ir_datatype_arguments_push(&r.datatypes, a, r.datatypes.indices_empty);
	const struct ir_term *recursive = ir_datatype_code_apply(&r.datatypes, &r.cbpv, s, indices);
	const struct ir_term *result = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, recursive});
	const struct ir_term *body = ir_pi_type(&r.pi, ir_universe(&r.pi, "0"), a->as.reference,
		ir_pi_type(&r.pi, recursive, child->as.reference, result));
	const struct ir_term *label = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "node", 4);
	const struct ir_term *rows = ir_datatype_schemas_push(&r.datatypes,
		ir_datatype_schema(&r.datatypes, label, s->as.reference, body), r.datatypes.schemas_empty);
	const struct ir_term *family = ir_datatype_family(&r.datatypes, ir_declaration(&r.language), ir_universe(&r.pi, "1"), sig, rows);
	const struct ir_term *fiber = ir_datatype_type(&r.datatypes, family,
		ir_datatype_arguments_push(&r.datatypes, i, r.datatypes.indices_empty));
	result = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, fiber});
	const struct ir_term *motive = ir_lambda(r.graph, i->as.reference, ir_lambda(r.graph, z->as.reference, result));
	const struct ir_term *raw = ir_lambda(r.graph, child->as.reference,
		ir_lambda(r.graph, ih->as.reference, ir_cbpv_apply(&r.cbpv, IR_CBPV_FORCE, 1, &ih)));
	const struct ir_term *arguments = ir_datatype_arguments_push(&r.datatypes, a,
		ir_datatype_arguments_push(&r.datatypes, child, r.datatypes.arguments_empty));
	struct ir_memory_scope memory; ir_memory_begin(&memory, failure_after);
	int status = 0;
	if (template == 2) result = ir_datatype_branch_preimage(&r.data_compute, family, label, arguments, result);
	else if (template) status = ir_datatype_branch_lambda(&r.data_compute, family, label, motive, raw, &result);
	else result = ir_datatype_branch_type(&r.data_compute, family, label, motive);
	int failed = ir_memory_end(&memory);
	if (failure_after == SIZE_MAX) assert(!failed && result);
	else assert(failed && !result);
	if (template == 1) assert(status == (failed ? -1 : 1));
	size_t count = memory.attempts; assert(ir_runtime_destroy(&r)); return count;
}

int main(int argc, char **argv)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *g = r.verifier.proof_empty_context;
	const struct ir_term *i = key(&r), *s = key(&r), *a = key(&r), *child = key(&r), *ih = key(&r), *z = key(&r);
	const struct ir_term *u0 = p2(&r, r.pi_rules.universe, g, ir_universe(&r.pi, "0"));
	const struct ir_term *u1 = p2(&r, r.pi_rules.universe, g, ir_universe(&r.pi, "1"));
	const struct ir_term *gi = extend(&r, g, u1, i);
	const struct ir_term *sig = p3(&r, r.data_rules.signature_push, u1,
		p1(&r, r.data_rules.signature, p2(&r, r.pi_rules.universe, gi, ir_universe(&r.pi, "2"))), i);
	const struct ir_term *gs = extend(&r, g, p1(&r, r.data_rules.signature_kind, sig), s);
	const struct ir_term *domain = weaken(&r, u1, gs), *gsa = extend(&r, gs, domain, a);
	const struct ir_term *fa = p1(&r, r.pi_rules.value_type, apply_code(&r, variable(&r, gsa, s), variable(&r, gsa, a)));
	const struct ir_term *gsac = extend(&r, gsa, fa, child);
	const struct ir_term *index0 = p1(&r, r.pi_rules.type_value, u0);
	const struct ir_term *f0 = p1(&r, r.pi_rules.value_type, apply_code(&r, variable(&r, gsac, s), weaken(&r, index0, gsac)));
	const struct ir_term *schema[] = {
		p3(&r, r.pi_rules.pi_type, domain, f(&r, fa), a),
		p3(&r, r.pi_rules.pi_type, domain, p3(&r, r.pi_rules.pi_type, fa, f(&r, weaken(&r, fa, gsac)), child), a),
		p3(&r, r.pi_rules.pi_type, domain, p3(&r, r.pi_rules.pi_type, fa, f(&r, f0), child), a)
	};
	const struct ir_term *labels[] = {
		ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "box", 3),
		ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "node", 4),
		ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "shift", 5)
	};
	const struct ir_term *rows = p1(&r, r.data_rules.schemas_empty, sig);
	for (size_t n = 3; n; --n) {
		const struct ir_term *row = p(&r, r.data_rules.schema, 4, (const struct ir_term *[]){sig, schema[n - 1], labels[n - 1], s});
		rows = p2(&r, r.data_rules.schemas_push, row, rows);
	}
	check(&r, rows, 1);
	const struct ir_term *seal = ir_declaration(&r.language), *code = p2(&r, r.data_rules.code, rows, seal), *ctors[3];
	for (size_t n = 0; n < 3; ++n) { ctors[n] = constructor(&r, rows, schema[n], gs, code, seal, labels[n]); check(&r, ctors[n], 1); }
	const struct ir_term *ga = extend(&r, g, u1, a);
	fa = fiber(&r, weaken(&r, code, ga), variable(&r, ga, a));
	const struct ir_term *gaz = extend(&r, ga, fa, z);
	const struct ir_term *m = f(&r, weaken(&r, fa, gaz));
	const struct ir_term *frame = p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){rows, m, seal, z});
	struct ir_sequent checked_frame = check(&r, frame, 1);
	const struct ir_term *family, *motive;
	assert(ir_datatype_motive_view(&r.induction_rules, &checked_frame, &family, &motive, NULL));
	const struct ir_term *gac = extend(&r, ga, fa, child);
	const struct ir_term *ih_type = p1(&r, r.cbpv_rules.u, f(&r, weaken(&r, fa, gac)));
	const struct ir_term *gaci = extend(&r, gac, ih_type, ih);
	const struct ir_term *forced = p1(&r, r.cbpv_rules.extract, p1(&r, r.cbpv_rules.force, variable(&r, gaci, ih)));
	const struct ir_term *branches = p1(&r, r.induction_rules.empty, frame);
	for (size_t n = 0; n < 3; ++n) {
		const struct ir_term *context = n ? gaci : ga;
		const struct ir_term *body = application(&r, weaken(&r, ctors[n], context), variable(&r, context, a));
		const struct ir_term *result_type = n == 2 ? fiber(&r, weaken(&r, code, context), weaken(&r, index0, context)) : weaken(&r, fa, context);
		const struct ir_term *type = f(&r, result_type);
		if (n) {
			body = application(&r, body, forced);
			body = p3(&r, r.pi_rules.lambda, ih_type, body, ih);
			body = p3(&r, r.pi_rules.lambda, fa, body, child);
			type = p3(&r, r.pi_rules.pi_type, ih_type, type, ih);
			type = p3(&r, r.pi_rules.pi_type, fa, type, child);
		}
		body = p3(&r, r.pi_rules.lambda, u1, body, a);
		type = p3(&r, r.pi_rules.pi_type, u1, type, a);
		check(&r, type, 1);
		const struct ir_term *branch = p(&r, r.induction_rules.branch, 4, (const struct ir_term *[]){frame, type, body, labels[n]});
		check(&r, branch, 1); branches = p2(&r, r.induction_rules.push, branch, branches);
	}
	check(&r, branches, 1);
	const struct ir_term *index1 = p1(&r, r.pi_rules.type_value, p1(&r, r.cbpv_rules.u, f(&r, u0)));
	const struct ir_term *box1 = p1(&r, r.cbpv_rules.extract, application(&r, ctors[0], index1));
	const struct ir_term *node1 = p1(&r, r.cbpv_rules.extract, application(&r, application(&r, ctors[1], index1), box1));
	const struct ir_term *shift1 = p1(&r, r.cbpv_rules.extract, application(&r, application(&r, ctors[2], index1), node1));
	const struct ir_term *fiber0 = fiber(&r, code, index0), *fiber1 = fiber(&r, code, index1);
	const struct ir_term *formed = p3(&r, r.induction_rules.instance_type, frame, fiber0, shift1);
	struct ir_sequent instance = check(&r, formed, 1), ordinary = check(&r, f(&r, fiber0), 1);
	assert(instance.kind == IR_COMPUTATION_TYPE && instance.classifier == ordinary.classifier &&
		ir_alpha_equal(instance.subject, ordinary.subject) == 1);
	check(&r, p3(&r, r.induction_rules.instance_type, frame, fiber1, shift1), 0);
	check(&r, p3(&r, r.induction_rules.instance_type, frame, fiber0,
		p1(&r, r.cbpv_rules.return_, shift1)), 0);
	check(&r, p3(&r, r.induction_rules.instance_type, frame, weaken(&r, fiber0, ga), shift1), 0);
	const struct ir_term *higher = p2(&r, r.pi_rules.universe, g, ir_universe(&r.pi, "2"));
	const struct ir_term *higher_frame = p(&r, r.induction_rules.motive, 4,
		(const struct ir_term *[]){rows, f(&r, weaken(&r, higher, gaz)), seal, z});
	instance = check(&r, p3(&r, r.induction_rules.instance_type, higher_frame, fiber0, shift1), 1);
	ordinary = check(&r, f(&r, higher), 1);
	assert(instance.classifier == ordinary.classifier && ir_alpha_equal(instance.subject, ordinary.subject) == 1);
	const struct ir_term *proof = induct(&r, frame, branches, fiber0, shift1, f(&r, fiber0));
	check(&r, proof, 1);
	const struct ir_term *reduced = p1(&r, r.conversion.proof_reduce, proof);
	const struct ir_term *expected = p1(&r, r.conversion.proof_reduce, p2(&r, r.conversion.proof_convert,
		p1(&r, r.cbpv_rules.return_, shift1), f(&r, fiber0)));
	struct ir_sequent actual = check(&r, reduced, 1), want = check(&r, expected, 1);
	assert(actual.kind == IR_COMPUTATION && ir_alpha_equal(actual.subject, want.subject) == 1);
	assert(ir_alpha_equal(actual.classifier, want.classifier) == 1);
	check(&r, induct(&r, frame, branches, fiber1, shift1, f(&r, fiber0)), 0);
	check(&r, induct(&r, frame, branches, fiber0, shift1, f(&r, fiber1)), 0);
	check(&r, induct(&r, frame, p1(&r, r.induction_rules.empty, frame), fiber0, shift1, f(&r, fiber0)), 0);
	check(&r, p(&r, r.induction_rules.uniform_induction, 4, (const struct ir_term *[]){frame, branches, shift1, f(&r, fiber0)}), 0);
	const struct ir_term *foreign = p2(&r, r.data_rules.code, rows, ir_declaration(&r.language));
	check(&r, p3(&r, r.induction_rules.instance_type, frame, fiber(&r, foreign, index0), shift1), 0);
	check(&r, induct(&r, frame, branches, fiber(&r, foreign, index0), shift1, f(&r, fiber0)), 0);
	const struct ir_term *bad_gaz = extend(&r, ga, weaken(&r, u0, ga), z);
	check(&r, p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){rows, f(&r, weaken(&r, u0, bad_gaz)), seal, z}), 0);
	const struct ir_term *bad_ga = extend(&r, g, u0, a), *bad_z = extend(&r, bad_ga, weaken(&r, u0, bad_ga), z);
	check(&r, p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){rows, f(&r, weaken(&r, u0, bad_z)), seal, z}), 0);
	/* A partial motive supplies a partial IH; total extraction cannot be inferred. */
	const struct ir_term *partial_m = p3(&r, r.cbpv_rules.f, weaken(&r, fa, gaz), r.cbpv.unspecified, r.cbpv.empty_effects);
	const struct ir_term *partial_frame = p(&r, r.induction_rules.motive, 4, (const struct ir_term *[]){rows, partial_m, seal, z});
	struct ir_sequent partial = check(&r, partial_frame, 1);
	instance = check(&r, p3(&r, r.induction_rules.instance_type, partial_frame, fiber0, shift1), 1);
	ordinary = check(&r, p3(&r, r.cbpv_rules.f, fiber0, r.cbpv.unspecified, r.cbpv.empty_effects), 1);
	assert(instance.classifier == ordinary.classifier && ir_alpha_equal(instance.subject, ordinary.subject) == 1);
	assert(ir_datatype_motive_view(&r.induction_rules, &partial, NULL, &motive, NULL));
	const struct ir_term *branch_type = ir_datatype_branch_type(&r.data_compute, family, labels[1], motive), *parts[3], *quoted;
	assert(ir_pi_view(&r.pi, branch_type, NULL, NULL, &branch_type));
	assert(ir_pi_view(&r.pi, branch_type, NULL, NULL, &branch_type));
	assert(ir_pi_view(&r.pi, branch_type, &quoted, NULL, NULL));
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_U, quoted, parts));
	quoted = parts[0]; assert(ir_cbpv_view(&r.cbpv, IR_CBPV_F, quoted, parts) && parts[0] == r.cbpv.unspecified);
	const struct ir_term *partial_ih = p1(&r, r.cbpv_rules.u, p3(&r, r.cbpv_rules.f, weaken(&r, fa, gac), r.cbpv.unspecified, r.cbpv.empty_effects));
	const struct ir_term *partial_context = extend(&r, gac, partial_ih, ih);
	check(&r, p1(&r, r.cbpv_rules.extract, p1(&r, r.cbpv_rules.force, variable(&r, partial_context, ih))), 0);
	if (argc == 2) {
		struct ir_module module; ir_module_init(&module, &r.pi); module.artifact = 1;
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, "main", proof, NULL));
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, "reduced", reduced, NULL));
		assert(ir_module_emit(&module, NULL, IR_DEFINITION, "expected", expected, NULL));
		assert(ir_module_save(argv[1], &module, NULL)); ir_module_destroy(&module);
	} else assert(argc == 1);
	assert(ir_runtime_destroy(&r));
	size_t types = branch_allocations(SIZE_MAX, 0), templates = branch_allocations(SIZE_MAX, 1);
	size_t preimages = branch_allocations(SIZE_MAX, 2);
	for (size_t n = 0; n < types; ++n) branch_allocations(n, 0);
	for (size_t n = 0; n < templates; ++n) branch_allocations(n, 1);
	for (size_t n = 0; n < preimages; ++n) branch_allocations(n, 2);
	printf("induction-indexed: native motives/branches/fibers, recursive IH/result indices, partial quality, rejected wrong fibers/results/seals/coverage/contexts and %zu type/%zu template/%zu preimage allocation faults passed\n", types, templates, preimages);
	return 0;
}
