#include "elaborator.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	const struct ir_term *u0 = ir_universe(&r.pi, "0"), *u1 = ir_universe(&r.pi, "1");
	const struct ir_object *key = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *variable = key ? ir_reference(r.graph, key) : NULL; assert(variable);
	const struct ir_term *computation = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, u0});
	const struct ir_term *quoted = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &computation);
	const struct ir_term *values[] = {u0, u1, r.verifier.no_classifier,
		r.cbpv.empty_effects, r.datatypes.schemas_empty, variable, computation,
		quoted, ir_lambda(r.graph, key, variable), ir_hott_act(&r.hott, u0)};
	size_t cases = 0, candidates = 0, faults = 0, pending = 0, blocked = 0;
	for (size_t i = 0; i < r.verifier.rule_count; ++i) {
		const struct ir_proof_rule *rule = &r.verifier.rules[i];
		if (rule->kind != IR_PROOF_RULE || !rule->premise_count) continue;
		const struct ir_term **arguments = malloc(rule->arity * sizeof(*arguments)); assert(arguments);
		for (size_t kind = 0; kind < IR_JUDGEMENT_COUNT; ++kind) {
			for (size_t variant = 0; variant < sizeof(values)/sizeof(*values); ++variant) {
				for (size_t layout = 0; layout < IR_JUDGEMENT_COUNT; ++layout) {
					/* The certificate establishes CONTEXT empty, whereas no displayed
					 * subject here is the empty context. Every premise claim is false. */
					for (size_t j = 0; j < rule->arity; ++j) {
						struct ir_sequent displayed = {(enum ir_judgement)((kind + j * layout) % IR_JUDGEMENT_COUNT),
							variant & 1 ? u0 : r.verifier.empty_context, values[variant],
							values[(variant + kind + j + 1) % (sizeof(values)/sizeof(*values))]};
						arguments[j] = j < rule->premise_count ?
							ir_inferred_term(&r.inferred, r.verifier.proof_empty_context, &displayed) :
							values[(variant + j) % (sizeof(values)/sizeof(*values))];
						assert(arguments[j]);
					}
					const struct ir_term *request = ir_elaboration_native(&e.core, rule->operation, rule->arity, arguments); assert(request);
					struct ir_compute work;
					ir_compute_init(&work, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
					enum ir_compute_status status = ir_compute_advance(&work, 1000); ++cases;
					if (status == IR_COMPUTE_DONE) {
						const struct ir_term *claim = ir_inferred_claim(&r.inferred, work.term); assert(claim);
						struct ir_verification *check = ir_verification_start(&r.verifier, claim); assert(check);
						assert(ir_verification_advance(check, 1000) == IR_COMPUTE_ERROR && !ir_verification_result(check, NULL));
						ir_verification_destroy(check); ++candidates;
					} else if (status == IR_COMPUTE_FAULT) {
						if (faults < 12) fprintf(stderr, "proposal metadata operational failure: %s kind=%zu variant=%zu\n",
							ir_language_name(&r.language, rule->operation->as.reference), kind, variant);
						++faults;
					} else if (status == IR_COMPUTE_PENDING) ++pending;
					else if (status == IR_COMPUTE_BLOCKED) ++blocked;
					else assert(status == IR_COMPUTE_ERROR);
				}
			}
		}
		free(arguments);
	}
	ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	assert(!faults);
	printf("proposal-metadata: %zu false-premise cases, %zu candidate claims rejected independently, %zu operational failures, %zu pending, %zu blocked passed\n",
		cases, candidates, faults, pending, blocked);
	return 0;
}
