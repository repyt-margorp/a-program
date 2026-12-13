#include "elaborator.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *p(struct ir_runtime *r, const struct ir_term *op, size_t n, const struct ir_term *const *args)
{ return ir_proof(&r->verifier, op, n, args); }
static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a)
{ return p(r, op, 1, &a); }
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return p(r, op, 2, (const struct ir_term *[]){a, b}); }
static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *proof)
{
	assert(proof);
	struct ir_verification *v = ir_verification_start(&r->verifier, proof); assert(v);
	struct ir_sequent result;
	assert(ir_verification_advance(v, 1000000) == IR_COMPUTE_DONE && ir_verification_result(v, &result));
	ir_verification_destroy(v); return result;
}

static size_t trial(size_t after, int form)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *g = r.verifier.proof_empty_context, *u = ir_universe(&r.pi, "0");
	const struct ir_term *type = p2(&r, r.pi_rules.universe, g, u);
	const struct ir_term *family = p1(&r, r.hott_rules.diagonal, type);
	const struct ir_term *value = p1(&r, r.hott_rules.family_value, family);
	const struct ir_term *returned = p1(&r, r.cbpv_rules.return_, value), *input = returned;
	if (form == 1) input = family;
	else if (form == 2) input = value;
	else if (form == 3) input = p1(&r, r.pi_rules.type_value, type);
	else if (form == 4) input = p1(&r, r.cbpv_rules.thunk, returned);
	else if (form == 5) input = p1(&r, r.cbpv_rules.force, p1(&r, r.cbpv_rules.thunk, returned));
	else if (form == 6) {
		const struct ir_term *upper = p2(&r, r.pi_rules.universe, g, ir_universe(&r.pi, "1"));
		const struct ir_term *index = p1(&r, r.pi_rules.type_value, type);
		const struct ir_term *identity = p(&r, r.hott_rules.instance, 3,
			(const struct ir_term *[]){p1(&r, r.hott_rules.diagonal, upper), index, index});
		const struct ir_term *partial = p(&r, r.cbpv_rules.f, 3,
			(const struct ir_term *[]){identity, r.cbpv.unspecified, r.cbpv.empty_effects});
		const struct ir_term *key = ir_reference(r.graph, ir_object_create(r.graph, IR_BINDER, NULL, NULL));
		const struct ir_term *context = p(&r, r.verifier.proof_context_extend, 3,
			(const struct ir_term *[]){g, p1(&r, r.cbpv_rules.u, partial), key});
		input = p1(&r, r.cbpv_rules.force, p2(&r, r.verifier.proof_variable, context, key));
	}
	struct ir_sequent supplied = check(&r, input);
	const struct ir_term *descriptor = ir_inferred_term(&r.inferred, input, &supplied); assert(descriptor);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *request = ir_elaboration_apply(&e.core, e.hott.family, 1, &descriptor);
	enum ir_compute_status status = IR_COMPUTE_FAULT; struct ir_compute work;
	if (request) {
		ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		status = ir_compute_advance(&work, 1000000);
	}
	int failed = ir_memory_end(&memory);
	if (after != SIZE_MAX) {
		if (!failed || status != IR_COMPUTE_FAULT) fprintf(stderr, "family value allocation %zu: failure=%d status=%d\n", after, failed, status);
		assert(failed && status == IR_COMPUTE_FAULT);
	} else if (form == 3 || form == 4 || form == 6) assert(!failed && status == IR_COMPUTE_ERROR);
	else {
		assert(!failed && status == IR_COMPUTE_DONE);
		const struct ir_term *certificate = ir_inferred_claim(&r.inferred, work.term); assert(certificate);
		assert(ir_verifier_exportable(&r.verifier, certificate) == 1);
		struct ir_sequent result = check(&r, certificate); enum ir_judgement phase;
		const struct ir_term *left, *right;
		assert(ir_hott_family_view(&r.hott_rules, &result, &phase, &left, &right, NULL));
		assert(phase == IR_VALUE_TYPE && left == u && right == u);
		const struct ir_term *actual = p1(&r, r.conversion.proof_reduce, p1(&r, r.hott_rules.family_value, certificate));
		const struct ir_term *expected = p1(&r, r.conversion.proof_reduce, value);
		assert(ir_alpha_equal(check(&r, actual).subject, check(&r, expected).subject) == 1);
	}
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	for (int form = 1; form <= 6; ++form) trial(SIZE_MAX, form);
	size_t count = trial(SIZE_MAX, 0); assert(count);
	for (size_t after = 0; after < count; ++after) trial(after, 0);
	printf("hott-family-values: native chosen-family evidence through total returning computations, direct/forced values, rejected arbitrary/quoted/partial operands and %zu allocation faults passed\n", count);
	return 0;
}
