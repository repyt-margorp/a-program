#include "generate.h"
#include "stage_symbols.h"

#include <string.h>

static const struct ir_term *apply(struct ir_generator *generator, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(&generator->elaborator.core, operation, count, arguments);
}

static int conclude(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_generator *generator = state;
	struct ir_runtime *runtime = generator->runtime;
	struct ir_elaboration *elaboration = &generator->elaborator.core;
	if ((premises[0].kind != IR_VALUE_TYPE && premises[0].kind != IR_COMPUTATION_TYPE) ||
		premises[1].kind != (premises[0].kind == IR_VALUE_TYPE ? IR_VALUE : IR_COMPUTATION) ||
		!ir_same_context(&premises[0], &premises[1]) || !ir_label_view(arguments[2], IR_LABEL_REWRITE) ||
		!ir_label_view(arguments[3], IR_LABEL_REWRITE)) return 0;
	const struct ir_term *descriptors[2];
	for (size_t i = 0; i < 2; ++i) {
		descriptors[i] = ir_inferred_term(&runtime->inferred, arguments[i], &premises[i]);
		if (!descriptors[i]) return -1;
	}
	const struct ir_term *context = ir_proof(verifier, verifier->proof_context_of, 1, &arguments[1]);
	context = context ? ir_elaboration_prove(elaboration, context) : NULL;
	const struct ir_term *action = context ? apply(generator, elaboration->action_ready, 5,
		(const struct ir_term *[]){context, elaboration->empty, descriptors[1], elaboration->empty, descriptors[0]}) : NULL;
	const struct ir_term *program = ir_proof(verifier, generator->proof, 4, arguments);
	const struct ir_term *request = action && program ? apply(generator, generator->begin, 4,
		(const struct ir_term *[]){program, descriptors[0], descriptors[1], action}) : NULL;
	conclusion->computation = request ? ir_conversion_guard(&runtime->conversion, request, premises[0].subject, premises[1].classifier) : NULL;
	return conclusion->computation ? 2 : -1;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_generator *generator = state;
	struct ir_runtime *runtime = generator->runtime;
	const struct ir_term *head, *arguments[5], *inputs[4], *certificates[2];
	struct ir_sequent operand, witness;
	if (ir_spine(term, 1, &head, arguments) && head == generator->finish) {
		if (!ir_sequent_view(&runtime->verifier, arguments[0], &operand)) { out->argument = 0; return 2; }
		if (!ir_rewrite_view(&runtime->rewriter, &operand, NULL, NULL, NULL)) return -1;
		out->term = ir_sequent_term(&runtime->verifier, &(struct ir_sequent){IR_DATA,
			runtime->verifier.empty_context, arguments[0], generator->result});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == generator->begin) {
		if (!ir_inferred_view(&runtime->inferred, arguments[3], NULL, NULL)) { out->argument = 3; return 2; }
		if (ir_verifier_exportable(&runtime->verifier, arguments[3]) != 1) return -1;
		const struct ir_term *claim = ir_inferred_claim(&runtime->inferred, arguments[3]);
		const struct ir_term *checked = claim ? ir_application(graph, runtime->verifier.check, claim) : NULL;
		out->term = checked ? apply(generator, generator->admit, 5,
			(const struct ir_term *[]){arguments[0], arguments[1], arguments[2], arguments[3], checked}) : NULL;
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 5, &head, arguments) || head != generator->admit) return 0;
	if (!ir_sequent_view(&runtime->verifier, arguments[4], &witness)) { out->argument = 4; return 2; }
	if (!ir_spine(arguments[0], 4, &head, inputs) || head != generator->proof ||
		!ir_inferred_view(&runtime->inferred, arguments[1], &certificates[0], NULL) ||
		!ir_inferred_view(&runtime->inferred, arguments[2], &certificates[1], &operand) ||
		certificates[0] != inputs[0] || certificates[1] != inputs[1]) return -1;
	const char *root = ir_label_view(inputs[2], IR_LABEL_REWRITE), *type = ir_label_view(inputs[3], IR_LABEL_REWRITE);
	if (!root || !type) return -1;
	const struct ir_term *claim = ir_inferred_claim(&runtime->inferred, arguments[3]);
	const struct ir_term *record = claim ? ir_rewrite_request(&runtime->rewriter, certificates[1], certificates[0], claim, root, type) : NULL;
	const struct ir_term *checked = record ? ir_application(graph, runtime->verifier.check, record) : NULL;
	const struct ir_term *finished = checked ? apply(generator, generator->finish, 1, &checked) : NULL;
	const struct ir_term *prescribed = ir_hott_act(&runtime->hott, operand.subject);
	out->term = finished && prescribed ? ir_conversion_guard(&runtime->conversion, finished, witness.subject, prescribed) : NULL;
	return out->term ? 1 : -1;
}

int ir_generator_init(struct ir_generator *generator, struct ir_runtime *runtime)
{
	*generator = (struct ir_generator){.runtime = runtime};
	if (runtime->verifier.active || runtime->checkpoints.active || !ir_elaborator_init(&generator->elaborator, runtime)) return 0;
	generator->proof = ir_stage_symbol(&runtime->language, IR_STAGE_GENERATE_REWRITE);
	generator->begin = ir_stage_symbol(&runtime->language, IR_STAGE_GENERATE_BEGIN);
	generator->admit = ir_stage_symbol(&runtime->language, IR_STAGE_GENERATE_ADMIT);
	generator->finish = ir_stage_symbol(&runtime->language, IR_STAGE_GENERATE_FINISH);
	generator->result = ir_stage_symbol(&runtime->language, IR_STAGE_GENERATED_REWRITE);
	if (!generator->proof || !generator->begin || !generator->admit || !generator->finish || !generator->result ||
		!ir_verifier_program(&runtime->verifier, generator->proof, 4, 2, generator, conclude) ||
		!ir_verifier_compute(&runtime->verifier, (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_GENERATOR), generator, reduce})) return 0;
	runtime->checkpoints.freshness = &runtime->freshness;
	return 1;
}

int ir_generator_destroy(struct ir_generator *generator)
{
	if (generator->runtime && (generator->runtime->verifier.active || generator->runtime->checkpoints.active)) return 0;
	ir_elaborator_destroy(&generator->elaborator); return 1;
}

int ir_generated_rewrite_view(struct ir_generator *generator, const struct ir_sequent *data, struct ir_sequent *record)
{
	struct ir_runtime *runtime = generator->runtime;
	struct ir_sequent result;
	if (data->kind != IR_DATA || data->context != runtime->verifier.empty_context || data->classifier != generator->result ||
		!ir_sequent_view(&runtime->verifier, data->subject, &result) ||
		!ir_rewrite_view(&runtime->rewriter, &result, NULL, NULL, NULL)) return 0;
	if (record) *record = result;
	return 1;
}

const struct ir_term *ir_generate_rewrite(struct ir_generator *generator, const struct ir_term *source,
	const struct ir_term *type, const char *root_name, const char *type_name)
{
	struct ir_runtime *runtime = generator->runtime;
	const struct ir_term *root = ir_label(&runtime->scalars, IR_LABEL_REWRITE, root_name, strlen(root_name));
	const struct ir_term *type_label = ir_label(&runtime->scalars, IR_LABEL_REWRITE, type_name, strlen(type_name));
	return root && type_label ? ir_proof(&runtime->verifier, generator->proof, 4,
		(const struct ir_term *[]){type, source, root, type_label}) : NULL;
}
