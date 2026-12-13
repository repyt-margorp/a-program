#include "elaborator.h"

int ir_elaborator_init(struct ir_elaborator *elaborator, struct ir_runtime *runtime)
{
	*elaborator = (struct ir_elaborator){0};
	if (!ir_elaboration_init(&elaborator->core, &runtime->inferred, &runtime->conversion) ||
		!ir_elaboration_cbpv_init(&elaborator->cbpv, &elaborator->core, &runtime->cbpv_rules, &runtime->pi_rules) ||
		!ir_elaboration_pi_init(&elaborator->pi, &elaborator->core, &runtime->pi_rules, &runtime->cbpv_rules) ||
		!ir_elaboration_application_init(&elaborator->application, &elaborator->pi, &runtime->datatypes) ||
		!ir_elaboration_datatype_init(&elaborator->data, &elaborator->core, &runtime->data_rules, &runtime->pi_rules, &runtime->cbpv_rules) ||
		!ir_elaboration_induction_init(&elaborator->induction, &elaborator->data, &runtime->induction_rules) ||
		!ir_elaboration_declaration_init(&elaborator->declaration, &elaborator->data) ||
		!ir_elaboration_graph_init(&elaborator->graph, &elaborator->data) ||
		!ir_elaboration_match_init(&elaborator->match, &elaborator->induction) ||
		!ir_elaboration_hott_init(&elaborator->hott, &elaborator->core, &runtime->boundaries) ||
		!ir_elaboration_cbpv_actions(&elaborator->cbpv, &runtime->cbpv_hott) ||
		!ir_elaboration_pi_action_init(&elaborator->pi_action, &elaborator->pi, &runtime->pi_families)) return 0;
	elaborator->data.actions = &runtime->data_hott;
	elaborator->data.maps = &runtime->maps;
	const struct ir_rule rules[] = {ir_elaboration_rule(&elaborator->core), ir_elaboration_pi_rule(&elaborator->pi),
		ir_elaboration_cbpv_rule(&elaborator->cbpv), ir_elaboration_hott_rule(&elaborator->hott),
		ir_elaboration_datatype_rule(&elaborator->data),
		ir_elaboration_graph_rule(&elaborator->graph),
		ir_elaboration_pi_action_rule(&elaborator->pi_action), ir_verifier_rule(&runtime->verifier),
		ir_pi_rule(&runtime->pi), ir_cbpv_rule(&runtime->cbpv), ir_datatype_compute_rule(&runtime->data_compute),
		ir_conversion_rule(&runtime->conversion)};
	return ir_verifier_extend(&runtime->verifier, sizeof(rules)/sizeof(*rules), rules);
}

void ir_elaborator_destroy(struct ir_elaborator *elaborator)
{
	ir_elaboration_destroy(&elaborator->core);
}
