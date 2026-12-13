#include "elaborator.h"
#include "declaration.h"
#include "datatype_signature.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>

static const struct ir_term *key(struct ir_runtime *r)
{
	const struct ir_object *binder = ir_object_create(r->graph, IR_BINDER, NULL, NULL);
	return binder ? ir_reference(r->graph, binder) : NULL;
}

static const struct ir_term *returning(struct ir_runtime *r, const struct ir_term *type)
{
	return ir_cbpv_apply(&r->cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r->cbpv.total, r->cbpv.empty_effects, type});
}

/* Inert descriptors exercise proposal construction, not proof admission.
 * The CLI suite independently checks actual bodies, results and rejection. */
static size_t trial(size_t after, int mode)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_datatypes *data = &r.datatypes;
	const struct ir_term *self = key(&r), *k = key(&r), *n = key(&r), *p = key(&r), *ih = key(&r);
	const struct ir_term *bound = ir_universe(&r.pi, "0");
	const struct ir_term *zero = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "zero", 4);
	const struct ir_term *succ = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "succ", 4);
	const struct ir_term *next = ir_label(&r.scalars, IR_LABEL_CONSTRUCTOR, "next", 4);
	const struct ir_term *rows = ir_datatype_schemas_push(data,
		ir_datatype_schema(data, zero, self->as.reference, returning(&r, self)),
		ir_datatype_schemas_push(data, ir_datatype_schema(data, succ, self->as.reference,
			ir_pi_type(&r.pi, self, k->as.reference, returning(&r, self))), data->schemas_empty));
	const struct ir_term *nat = ir_datatype_family(data, ir_declaration(&r.language), bound, data->indices_empty, rows);
	const struct ir_term *nat_type = ir_datatype_type(data, nat, data->indices_empty);
	const struct ir_term *at_zero = ir_datatype_value(data, nat, zero, data->arguments_empty);
	const struct ir_term *at_succ = ir_datatype_value(data, nat, succ,
		ir_datatype_arguments_push(data, k, data->arguments_empty));
	const struct ir_term *signature = ir_datatype_indices_push(data, nat_type, bound, n->as.reference, data->indices_empty);
	const struct ir_term *result = ir_datatype_code_apply(data, &r.cbpv, self,
		ir_datatype_arguments_push(data, at_succ, data->indices_empty));
	rows = ir_datatype_schemas_push(data, ir_datatype_schema(data, next, self->as.reference,
		ir_pi_type(&r.pi, nat_type, k->as.reference, returning(&r, result))), data->schemas_empty);
	const struct ir_term *family = ir_datatype_family(data, ir_declaration(&r.language), bound, signature, rows);
	const struct ir_term *fiber = ir_datatype_type(data, family,
		ir_datatype_arguments_push(data, mode == 6 ? n : at_zero, data->indices_empty));
	const struct ir_term *context = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_CONTEXT, r.verifier.empty_context, r.verifier.empty_context, r.verifier.no_classifier});
	const struct ir_term *value = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE, r.verifier.empty_context, p, fiber});
	const struct ir_term *expected = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_COMPUTATION_TYPE, r.verifier.empty_context,
			returning(&r, mode == 6 ? fiber : nat_type), bound});
	const struct ir_term *raw = ir_lambda(r.graph, k->as.reference, ir_lambda(r.graph, ih->as.reference,
		ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &at_zero)));
	const struct ir_term *branches = ir_datatype_branches_push(data, ir_datatype_branch(data, next, raw), data->branches_empty);
	const struct ir_term *match = ir_datatype_match(data, p, data->match_infer, branches);
	const struct ir_term *probe = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_COMPUTATION, r.verifier.empty_context, raw,
			ir_pi_type(&r.pi, nat_type, k->as.reference, returning(&r, nat_type))});
	const struct ir_term *lambda = ir_typed_lambda(&r.pi, fiber, p->as.reference, match);
	const struct ir_term *pi = ir_pi_type(&r.pi, fiber, p->as.reference, returning(&r, nat_type));
	const struct ir_term *function_type = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_COMPUTATION_TYPE, r.verifier.empty_context, pi, bound});
	const struct ir_term *quote_type = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &pi);
	const struct ir_term *quoted_expected = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE_TYPE, r.verifier.empty_context, quote_type, bound});
	const struct ir_term *quote = ir_elaboration_apply(&e.core, e.cbpv.source_quote, 1, &lambda);
	const struct ir_term *domain = ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
		&(struct ir_sequent){IR_VALUE_TYPE, r.verifier.empty_context, fiber, bound});
	if (mode == 7) {
		const struct ir_term *gamma = ir_context_extend(&r.verifier, r.verifier.empty_context, fiber, p->as.reference);
		const struct ir_term *body_type = gamma ? ir_inferred_term(&r.inferred, r.verifier.proof_empty_context,
			&(struct ir_sequent){IR_COMPUTATION_TYPE, gamma, returning(&r, nat_type), bound}) : NULL;
		const struct ir_term *certificate = body_type ? ir_proof(&r.verifier, r.pi_rules.pi_type, 3,
			(const struct ir_term *[]){ir_inferred_claim(&r.inferred, domain),
				ir_inferred_claim(&r.inferred, body_type), p}) : NULL;
		function_type = certificate ? ir_inferred_term(&r.inferred, certificate,
			&(struct ir_sequent){IR_COMPUTATION_TYPE, r.verifier.empty_context, pi, bound}) : NULL;
		assert(function_type);
	}
	const struct ir_term *request;
	if (mode < 2 || mode == 6) request = ir_elaboration_apply(&e.core,
		mode == 1 ? e.match.check_branch : e.match.check_scrutinee,
		mode == 1 ? 7 : 5, (const struct ir_term *[]){context, e.core.empty, branches, expected, value, next, probe});
	else if (mode == 2) request = ir_elaboration_check(&e.core, context, e.core.empty, quote, quoted_expected);
	else if (mode == 3 || mode == 7) request = ir_elaboration_check(&e.core, context, e.core.empty, lambda, function_type);
	else if (mode == 4) request = ir_elaboration_apply(&e.core, e.pi.check_domain, 6,
		(const struct ir_term *[]){context, e.core.empty, p, match, returning(&r, nat_type), domain});
	else request = ir_elaboration_check(&e.core, context, e.core.empty, match, expected);
	assert(request);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	struct ir_reduction out = {0}; int status;
	if (mode < 2 || mode == 6) status = ir_elaboration_match_check_reduce(&e.match, r.graph, request, &out);
	else {
		struct ir_rule rule = mode == 4 ? ir_elaboration_pi_rule(&e.pi) : ir_elaboration_rule(&e.core);
		status = rule.reduce(rule.state, r.graph, request, &out);
	}
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && status == 1 && out.term);
	else assert(failed && status < 0 && !out.term);
	size_t count = memory.attempts;
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r)); return count;
}

static void priority(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *x = key(&r), *bound = ir_universe(&r.pi, "0");
	const struct ir_term *lambda = ir_typed_lambda(&r.pi, bound, x->as.reference, x);
	const struct ir_term *match = ir_datatype_match(&r.datatypes, x,
		r.datatypes.match_infer, r.datatypes.branches_empty);
	const struct ir_term *explicit = ir_datatype_match(&r.datatypes, x,
		ir_lambda(r.graph, x->as.reference, bound), r.datatypes.branches_empty);
	assert(x && lambda && match && explicit);
	assert(ir_elaboration_check_first(&e.core, x) == 0);
	assert(ir_elaboration_check_first(&e.core, bound) == 0);
	assert(ir_elaboration_check_first(&e.core, lambda) == 1);
	assert(ir_elaboration_check_first(&e.core, match) == 1);
	assert(ir_elaboration_check_first(&e.core, explicit) == 0);
	const struct ir_term *neutral = ir_elaboration_apply(&e.core, e.cbpv.source_quote, 1, &x);
	assert(neutral && ir_elaboration_check_first(&e.core, neutral) == 0);
	const struct ir_term *quoted = lambda;
	for (size_t i = 0; i < 32768; ++i) {
		quoted = i % 2 ? ir_cbpv_apply(&r.cbpv, IR_CBPV_THUNK, 1, &quoted) :
			ir_elaboration_apply(&e.core, e.cbpv.source_quote, 1, &quoted);
		assert(quoted);
	}
	assert(ir_elaboration_check_first(&e.core, quoted) == 1);
	quoted = ir_elaboration_apply(&e.core, e.cbpv.source_quote, 1, &match);
	assert(quoted && ir_elaboration_check_first(&e.core, quoted) == 1);
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

static enum ir_compute_status evaluate(struct ir_runtime *r, const struct ir_term *request,
	const struct ir_term **result)
{
	assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 100000);
	if (result) *result = work.term;
	return status;
}

static enum ir_compute_status admit(struct ir_runtime *r, const struct ir_term *descriptor)
{
	const struct ir_term *certificate = ir_inferred_claim(&r->inferred, descriptor);
	struct ir_verification *verification = certificate ? ir_verification_start(&r->verifier, certificate) : NULL;
	assert(verification);
	enum ir_compute_status status = ir_verification_advance(verification, 100000);
	if (status == IR_COMPUTE_DONE) assert(ir_verification_result(verification, NULL));
	ir_verification_destroy(verification); return status;
}

static const char blocked_owner, proof_owner;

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

static void producer_and_capture(int mode)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *context, *expected, *result, *known;
	assert(evaluate(&r, ir_elaboration_prove_exact(&e.core, r.verifier.proof_empty_context), &context) == IR_COMPUTE_DONE);
	const struct ir_term *u0 = ir_universe(&r.pi, "0"), *p = key(&r), *x = key(&r);
	const struct ir_term *type = ir_pi_type(&r.pi, u0, p->as.reference, returning(&r, u0));
	assert(evaluate(&r, ir_elaboration_context(&e.core, context, e.core.empty, type), &expected) == IR_COMPUTE_DONE);
	assert(admit(&r, expected) == IR_COMPUTE_DONE);
	struct ir_sequent target;
	const struct ir_object *formal;
	assert(ir_inferred_view(&r.inferred, expected, NULL, &target) && ir_pi_view(&r.pi, target.subject, NULL, &formal, NULL));
	if (mode == 1 || mode == 2) {
		const struct ir_term *dependency = u0;
		if (mode == 2) {
			const struct ir_term *wait = ir_language_intrinsic(&r.language, "test_pi_wait_v1", &blocked_owner);
			assert(wait && ir_verifier_compute(&r.verifier, (struct ir_rule){&blocked_owner, (void *)wait, block}));
			dependency = ir_verifier_register(&r.verifier, "test_pi_wait_proof_v1", &proof_owner, 0, 0, (void *)wait, waiting);
		}
		const struct ir_term *certificate = ir_proof(&r.verifier, r.verifier.proof_require, 2,
			(const struct ir_term *[]){dependency, ir_inferred_claim(&r.inferred, expected)});
		expected = ir_inferred_term(&r.inferred, certificate, &target);
	}
	assert(ir_elaboration_pi_codomain(&e.core, &r.pi_rules, expected, formal, &known) == 1);
	enum ir_compute_status outcome = mode == 1 ? IR_COMPUTE_ERROR : mode == 2 ? IR_COMPUTE_BLOCKED : IR_COMPUTE_DONE;
	assert(admit(&r, known) == outcome);
	const struct ir_term *value = mode == 3 ? ir_reference(r.graph, formal) : x;
	const struct ir_term *body = ir_cbpv_apply(&r.cbpv, IR_CBPV_RETURN, 1, &value);
	const struct ir_term *lambda = ir_typed_lambda(&r.pi, u0, x->as.reference, body);
	int status = evaluate(&r, ir_elaboration_check(&e.core, context, e.core.empty, lambda, expected), &result);
	if (mode == 3) assert(status == IR_COMPUTE_ERROR);
	else { assert(status == IR_COMPUTE_DONE); assert(admit(&r, result) == outcome); }
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

int main(void)
{
	priority();
	for (int mode = 0; mode < 4; ++mode) producer_and_capture(mode);
	size_t total = 0;
	for (int mode = 0; mode < 8; ++mode) {
		size_t count = trial(SIZE_MAX, mode);
		printf("expected-checking-builder mode %d allocations=%zu\n", mode, count);
		for (size_t i = 0; i < count; ++i) trial(i, mode);
		total += count;
	}
	assert(total);
	printf("expected-checking-builders: owner-local checks, quoted/lambda bodies, empty-fiber type codes and %zu isolated allocation failures preserve failure and teardown\n", total);
	return 0;
}
