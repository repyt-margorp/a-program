#include "runtime.h"
#include "elaborator.h"
#include "compile.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct selection { struct ir_runtime *runtime; const struct ir_term *certificate; };

static struct ir_sequent check(struct ir_runtime *r, const struct ir_term *certificate)
{
	struct ir_verification *v = ir_verification_start(&r->verifier, certificate); assert(v);
	struct ir_sequent result;
	assert(ir_verification_advance(v, 1000000) == IR_COMPUTE_DONE && ir_verification_result(v, &result));
	ir_verification_destroy(v); return result;
}

static int select_case(void *state, const struct ir_proof_rule *rule, const struct ir_term *const *arguments)
{
	struct selection *selection = state;
	struct ir_runtime *r = selection->runtime;
	if (rule->operation != r->cbpv_rules.extract) return 0;
	const struct ir_term *certificate = ir_proof(&r->verifier, rule->operation, rule->arity, arguments);
	struct ir_sequent value = check(r, certificate);
	const struct ir_term *computation, *head, *a[4];
	if (!ir_cbpv_view(&r->cbpv, IR_CBPV_EXTRACT, value.subject, &computation) ||
		!ir_spine(computation, 4, &head, a) || head != r->datatypes.induction) return 0;
	selection->certificate = certificate; return 1;
}

int main(void)
{
	struct ir_runtime r; struct ir_elaborator e = {0}; struct ir_compiler c = {0};
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	assert(ir_compiler_init(&c, &e.core, &r.scalars, 0, NULL) && ir_compiler_profile(&c, &r.checkpoints));
	const char source[] = "Bool := @{false:*;true:*;}; Pair := @{pair:Bool->Bool->*;};"
		"before := \\m:#U (#F #TOTAL #empty_effects Bool) => \\p:Pair => "
		"#EXTRACT (p @pair x y => #BIND (#FORCE m) (\\z:Bool => #RETURN y));";
	struct ir_module input, compiled; ir_module_init(&input, &r.pi); ir_module_init(&compiled, &r.pi);
	struct ir_diagnostic diagnostic;
	assert(ir_module_read(&input, source, strlen(source), 0, NULL, &diagnostic));
	assert(ir_compile_module(&c, &input, &compiled, &diagnostic));
	const struct ir_term *before = ir_module_export(&compiled, "before", 6), *found;
	struct selection selection = {.runtime = &r};
	assert(before && ir_proof_find(&r.verifier, ir_inferred_claim(&r.inferred, before), select_case, &selection, &found) == 1);
	const struct ir_term *normalized = ir_proof(&r.verifier, r.conversion.proof_reduce, 1, &selection.certificate);
	struct ir_sequent value = check(&r, normalized);
	const struct ir_term *head, *arguments[4];
	assert(value.kind == IR_VALUE && value.context != r.verifier.empty_context);
	assert(ir_spine(value.subject, 4, &head, arguments) && head == r.datatypes.observation);
	const struct ir_term *context = ir_proof(&r.verifier, r.verifier.proof_context_of, 1, &normalized);
	const struct ir_term *request = ir_elaboration_request(&e.core, context, e.core.empty, value.subject);
	struct ir_compute work; ir_compute_init(&work, r.graph, r.verifier.computations,
		r.verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_DONE);
	const struct ir_term *claim = ir_inferred_claim(&r.inferred, work.term); assert(claim);
	struct ir_sequent inferred = check(&r, claim);
	assert(inferred.kind == value.kind && ir_alpha_equal(inferred.context, value.context) == 1);
	assert(ir_alpha_equal(inferred.subject, value.subject) == 1 && ir_alpha_equal(inferred.classifier, value.classifier) == 1);
	ir_module_destroy(&input); ir_module_destroy(&compiled); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	puts("observation-source: normalized open case re-infers through ordinary checked induction/extraction with no saved-classifier authority");
	return 0;
}
