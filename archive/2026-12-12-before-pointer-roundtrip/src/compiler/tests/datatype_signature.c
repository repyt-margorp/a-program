#include "runtime.h"
#include "datatype_signature.h"
#include "memory.h"
#include "declaration.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *proof(struct ir_runtime *r, const struct ir_term *op,
	size_t count, const struct ir_term *const *a)
{ return ir_proof(&r->verifier, op, count, a); }
static const struct ir_term *p1(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a)
{ return proof(r, op, 1, &a); }
static const struct ir_term *p2(struct ir_runtime *r, const struct ir_term *op, const struct ir_term *a, const struct ir_term *b)
{ return proof(r, op, 2, (const struct ir_term *[]){a, b}); }
static const struct ir_term *p3(struct ir_runtime *r, const struct ir_term *op,
	const struct ir_term *a, const struct ir_term *b, const struct ir_term *c)
{ return proof(r, op, 3, (const struct ir_term *[]){a, b, c}); }
static const struct ir_term *key(struct ir_runtime *r)
{ return ir_reference(r->graph, ir_object_create(r->graph, IR_BINDER, NULL, NULL)); }
static const struct ir_term *universe(struct ir_runtime *r, const struct ir_term *g, const char *level)
{ return p2(r, r->pi_rules.universe, g, ir_universe(&r->pi, level)); }
static const struct ir_term *variable(struct ir_runtime *r, const struct ir_term *g, const struct ir_term *x)
{ return p2(r, r->verifier.proof_variable, g, x); }

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *certificate, int valid)
{
	assert(certificate);
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	enum ir_compute_status status = ir_verification_advance(v, 100000);
	if (status != (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR)) fprintf(stderr, "signature expected %d, status %d\n", valid, status);
	assert(status == (valid ? IR_COMPUTE_DONE : IR_COMPUTE_ERROR));
	struct ir_sequent result = {0}; assert(ir_verification_result(v, &result) == valid);
	ir_verification_destroy(v); return result;
}

static size_t allocation_trial(size_t failure_after)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *a = key(&r), *x = key(&r), *kind, *bound;
	const struct ir_term *fiber = ir_universe(&r.pi, "0");
	const struct ir_term *sig = ir_datatype_indices_push(&r.datatypes, a, ir_universe(&r.pi, "1"), x->as.reference, r.datatypes.indices_empty);
	sig = ir_datatype_indices_push(&r.datatypes, ir_universe(&r.pi, "1"), ir_universe(&r.pi, "2"), a->as.reference, sig);
	/* A deep telescope exercises iterative construction and arena growth,
	 * beyond the small dependent example used for logical checking below. */
	for (size_t i = 0; i < 1024; ++i) {
		const struct ir_term *index = key(&r);
		sig = ir_datatype_indices_push(&r.datatypes, ir_universe(&r.pi, "1"), ir_universe(&r.pi, "2"), index->as.reference, sig);
		assert(sig);
	}
	assert(sig && fiber);
	struct ir_memory_scope memory; ir_memory_begin(&memory, failure_after);
	int status = ir_datatype_signature_kind(&r.datatypes, &r.pi, &r.cbpv, sig, fiber, &kind, &bound);
	int failed = ir_memory_end(&memory);
	if (failure_after == SIZE_MAX) assert(!failed && status == 1 && kind && bound == ir_universe(&r.pi, "2"));
	else assert(failed && status == -1 && !kind && !bound);
	size_t count = memory.attempts; assert(ir_runtime_destroy(&r)); return count;
}

int main(void)
{
	struct ir_runtime r; assert(ir_runtime_init(&r));
	const struct ir_term *e = r.verifier.proof_empty_context, *a = key(&r), *x = key(&r), *c = key(&r), *z = key(&r);
	const struct ir_term *u0 = universe(&r, e, "0"), *u1 = universe(&r, e, "1");
	const struct ir_term *ga = p3(&r, r.verifier.proof_context_extend, e, u1, a);
	const struct ir_term *at = p1(&r, r.pi_rules.value_type, variable(&r, ga, a));
	const struct ir_term *gax = p3(&r, r.verifier.proof_context_extend, ga, at, x);
	const struct ir_term *tail = p1(&r, r.data_rules.signature, universe(&r, gax, "0"));
	const struct ir_term *sx = p3(&r, r.data_rules.signature_push, at, tail, x);
	const struct ir_term *sig = p3(&r, r.data_rules.signature_push, u1, sx, a);
	const struct ir_term *kind = p1(&r, r.data_rules.signature_kind, sig);
	struct ir_sequent k = check(&r, kind, 1), s = check(&r, sig, 1);
	assert(k.kind == IR_VALUE_TYPE && k.classifier == ir_universe(&r.pi, "2"));
	assert(ir_free_occurs(k.subject, a->as.reference) == 0 && ir_free_occurs(k.subject, x->as.reference) == 0);
	assert(ir_datatype_indices_view(&r.datatypes, s.subject, NULL, NULL, NULL, NULL));
	check(&r, proof(&r, r.verifier.proof_claim, 5, (const struct ir_term *[]){kind,
		r.verifier.sorts[IR_VALUE_TYPE], r.verifier.empty_context, k.subject, ir_universe(&r.pi, "1")}), 0);
	const struct ir_term *domain, *domain_bound, *rest;
	const struct ir_object *index;
	assert(ir_datatype_indices_view(&r.datatypes, s.subject, &domain, &domain_bound, &index, &rest));
	assert(domain_bound == ir_universe(&r.pi, "2"));
	const struct ir_term *forged = ir_datatype_indices_push(&r.datatypes, domain, ir_universe(&r.pi, "0"), index, rest);
	check(&r, proof(&r, r.verifier.proof_claim, 5, (const struct ir_term *[]){sig,
		r.verifier.sorts[IR_LOCAL], r.verifier.empty_context, forged, s.classifier}), 0);
	const struct ir_term *empty = p1(&r, r.data_rules.signature, u0);
	assert(check(&r, p1(&r, r.data_rules.signature_kind, empty), 1).subject == ir_universe(&r.pi, "0"));
	check(&r, p3(&r, r.data_rules.signature_push, u1, empty, a), 0);
	check(&r, p1(&r, r.data_rules.signature_kind, s.subject), 0);
	const struct ir_term *indexed_rows = p1(&r, r.data_rules.schemas_empty, sig);
	check(&r, indexed_rows, 1);
	check(&r, p2(&r, r.data_rules.type, indexed_rows, ir_declaration(&r.language)), 0);
	/* Existing Pi/F/U rules apply the two dependent indices. A partial code
	 * cannot be promoted by its universe bound or by forgetting its U/Pi. */
	const struct ir_term *gc = p3(&r, r.verifier.proof_context_extend, e, kind, c);
	const struct ir_term *forced = p1(&r, r.cbpv_rules.force, variable(&r, gc, c));
	const struct ir_term *arg = p1(&r, r.pi_rules.type_value, u0);
	const struct ir_term *first = p2(&r, r.pi_rules.application, forced, p2(&r, r.verifier.proof_weaken, arg, gc));
	const struct ir_term *partial = p1(&r, r.cbpv_rules.extract, first);
	check(&r, partial, 1); check(&r, p1(&r, r.pi_rules.value_type, partial), 0);
	check(&r, p1(&r, r.pi_rules.type_value, forced), 0);
	const struct ir_term *gcz = p3(&r, r.verifier.proof_context_extend, gc, universe(&r, gc, "0"), z);
	const struct ir_term *function = p1(&r, r.cbpv_rules.force, p2(&r, r.verifier.proof_weaken, partial, gcz));
	const struct ir_term *applied = p2(&r, r.pi_rules.application, function, variable(&r, gcz, z));
	struct ir_sequent instance = check(&r, p1(&r, r.pi_rules.value_type, p1(&r, r.cbpv_rules.extract, applied)), 1);
	assert(instance.kind == IR_VALUE_TYPE && instance.classifier == ir_universe(&r.pi, "0"));
	check(&r, p2(&r, r.pi_rules.application, function, p2(&r, r.verifier.proof_weaken, arg, gcz)), 0);
	/* Reindex the signature and its projected kind with the common map. */
	const struct ir_term *map = p3(&r, r.maps.proof_extend, p1(&r, r.maps.proof_empty, e), ga, arg);
	const struct ir_term *projected = p1(&r, r.data_rules.signature_kind, p2(&r, r.maps.proof_substitute, sx, map));
	struct ir_sequent left = check(&r, projected, 1);
	struct ir_sequent right = check(&r, p2(&r, r.maps.proof_substitute, p1(&r, r.data_rules.signature_kind, sx), map), 1);
	assert(ir_alpha_equal(left.subject, right.subject) == 1 && ir_alpha_equal(left.classifier, right.classifier) == 1);
	assert(ir_free_occurs(left.subject, a->as.reference) == 0);
	assert(ir_runtime_destroy(&r));
	size_t count = allocation_trial(SIZE_MAX); assert(count);
	for (size_t i = 0; i < count; ++i) allocation_trial(i);
	printf("datatype-signature: dependent index-code kinds, native Pi/F/U application, rejected phase/domain/context/erasure, common reindexing and %zu construction faults passed\n", count);
	return 0;
}
