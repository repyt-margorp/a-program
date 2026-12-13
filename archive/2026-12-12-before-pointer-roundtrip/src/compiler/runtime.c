#include "runtime.h"
#include "stage_symbols.h"
#include "declaration.h"

static const char policy_owner;

static int runtime_roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct ir_runtime *runtime = state;
	for (size_t i = 0; i < runtime->language.intrinsics.count; ++i)
		if (!visit(work, runtime->language.intrinsics.items[i].term)) return 0;
	return 1;
}

int ir_runtime_init(struct ir_runtime *runtime)
{
	*runtime = (struct ir_runtime){.graph = ir_graph_create()};
	ir_language_init(&runtime->language, runtime->graph);
	if (!runtime->graph || !ir_scalars_init(&runtime->scalars, &runtime->language) ||
		!ir_declarations_init(&runtime->language) || !ir_datatypes_init(&runtime->datatypes, &runtime->language) ||
		!ir_stage_symbols_init(&runtime->language) || !ir_freshness_init(&runtime->freshness, &runtime->language) ||
		!ir_pi_init(&runtime->pi, &runtime->language) || !ir_cbpv_init(&runtime->cbpv, &runtime->language) ||
		!ir_datatype_compute_init(&runtime->data_compute, &runtime->datatypes, &runtime->pi, &runtime->cbpv) ||
		!ir_pi_families_init(&runtime->pi_families, &runtime->pi) || !ir_hott_init(&runtime->hott, &runtime->language) ||
		!ir_pi_actions(&runtime->pi, &runtime->hott) || !ir_cbpv_actions(&runtime->cbpv, &runtime->hott) ||
		!ir_datatype_actions(&runtime->data_compute, &runtime->hott) ||
		!ir_verifier_init(&runtime->verifier, &runtime->language) ||
		!ir_conversion_init(&runtime->conversion, &runtime->verifier, 5, (const struct ir_rule []){
			ir_pi_rule(&runtime->pi), ir_cbpv_rule(&runtime->cbpv), ir_hott_conversion_rule(&runtime->hott),
			ir_pi_family_rule(&runtime->pi_families), ir_datatype_compute_rule(&runtime->data_compute)}) ||
		!ir_context_maps_init(&runtime->maps, &runtime->verifier, &runtime->conversion) ||
		!ir_pi_verifier_init(&runtime->pi_rules, &runtime->verifier, &runtime->pi, &runtime->conversion) ||
		!ir_cbpv_verifier_init(&runtime->cbpv_rules, &runtime->verifier, &runtime->cbpv, &runtime->pi, &runtime->conversion) ||
		!ir_datatype_verifier_init(&runtime->data_rules, &runtime->datatypes, &runtime->pi_rules, &runtime->cbpv_rules) ||
		!ir_datatype_induction_verifier_init(&runtime->induction_rules, &runtime->data_rules, &runtime->data_compute) ||
		!ir_hott_verifier_init(&runtime->hott_rules, &runtime->verifier, &runtime->hott, &runtime->pi, &runtime->cbpv_rules, &runtime->conversion) ||
		!ir_hott_boundaries_init(&runtime->boundaries, &runtime->hott_rules, &runtime->maps) ||
		!ir_pi_families_verify_init(&runtime->pi_families, &runtime->boundaries) ||
		!ir_cbpv_hott_init(&runtime->cbpv_hott, &runtime->cbpv_rules, &runtime->boundaries) ||
		!ir_datatype_hott_init(&runtime->data_hott, &runtime->data_rules, &runtime->boundaries) ||
		!ir_inferred_init(&runtime->inferred, &runtime->verifier) ||
		!ir_rewriter_init(&runtime->rewriter, &runtime->inferred, &runtime->hott_rules, &runtime->scalars)) return 0;
	const struct ir_object *object = ir_object_create(runtime->graph, IR_SEMANTIC, &policy_owner, NULL);
	const struct ir_term *policy = object ? ir_reference(runtime->graph, object) : NULL;
	/* This version commits to the native engine, pure equations and strategy.
	 * Observable semantic changes require a version bump, not a hash shortcut. */
	return policy && ir_language_register(&runtime->language, "native_verification_policy", policy) &&
		ir_checkpoints_init(&runtime->checkpoints, &runtime->verifier, &runtime->scalars, policy, 81) &&
		ir_graph_roots_begin(runtime->graph, &runtime->roots, runtime, runtime_roots);
}

int ir_runtime_destroy(struct ir_runtime *runtime)
{
	if (runtime->checkpoints.active || runtime->verifier.active) return 0;
	ir_graph_roots_end(&runtime->roots);
	ir_conversion_destroy(&runtime->conversion); ir_verifier_destroy(&runtime->verifier);
	ir_hott_destroy(&runtime->hott); ir_language_destroy(&runtime->language); ir_graph_destroy(runtime->graph);
	*runtime = (struct ir_runtime){0}; return 1;
}
