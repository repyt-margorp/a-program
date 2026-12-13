#include "elaboration_datatype.h"

static int independent(struct ir_elaboration *source, const struct ir_term *context, const struct ir_term *family)
{
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, context, NULL, &sequent) || sequent.kind != IR_CONTEXT) return -1;
	context = sequent.subject;
	while (context != verifier->empty_context) {
		const struct ir_object *binder;
		if (!ir_context_view(verifier, context, &context, NULL, &binder)) return -1;
		int occurs = ir_free_occurs(family, binder);
		if (occurs) return occurs < 0 ? -1 : 0;
	}
	return 1;
}

int ir_elaboration_datatype_act(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **result)
{
	struct ir_elaboration_datatype *adapter = state;
	if (!adapter->actions) return 0;
	struct ir_datatypes *data = adapter->rules->data;
	struct ir_hott_boundaries *boundaries = adapter->actions->boundaries;
	struct ir_sequent sequent;
	const struct ir_term *family, *label, *arguments;
	if (!ir_inferred_view(source->inferred, operand, NULL, &sequent)) return -1;
	int constructor = sequent.kind == IR_COMPUTATION && ir_datatype_constructor_view(data, sequent.subject, &family, &label);
	int value = !constructor && sequent.kind == IR_VALUE && boundary != source->empty &&
		ir_datatype_value_view(data, sequent.subject, &family, &label, &arguments);
	if (!constructor && !value) return 0;
	if (boundary != source->empty) {
		int fixed = independent(source, input->context, family);
		if (fixed != 1) return fixed < 0 ? -1 : 0;
	}
	const struct ir_term *candidate;
	if (constructor) {
		candidate = ir_elaboration_native(source, adapter->actions->constructor, 2,
			(const struct ir_term *[]){type, operand});
		if (boundary == source->empty) { *result = candidate; return candidate ? 1 : -1; }
		const struct ir_term *map = ir_elaboration_native(source, boundaries->proof_left, 1, &boundary);
		candidate = candidate && map ? ir_elaboration_native(source, boundaries->maps->proof_substitute, 2,
			(const struct ir_term *[]){candidate, map}) : NULL;
	} else {
		const struct ir_term *application = ir_datatype_constructor(data, family, label);
		application = application ? ir_datatype_apply_arguments(data, application, arguments) : NULL;
		candidate = application ? ir_elaboration_context(source, input->context, input->environment, application) : NULL;
		candidate = candidate ? ir_elaboration_apply(source, source->as_computation, 1, &candidate) : NULL;
		candidate = candidate ? ir_elaboration_action(source, input->context, input->environment, candidate, boundary) : NULL;
		candidate = candidate ? ir_elaboration_apply(source, source->as_value, 1, &candidate) : NULL;
	}
	const struct ir_term *acted_type = ir_elaboration_action(source, input->context, input->environment, type, boundary);
	*result = candidate && acted_type ? ir_elaboration_native(source, boundaries->proof_witness, 4,
		(const struct ir_term *[]){operand, boundary, acted_type, candidate}) : NULL;
	return *result ? 1 : -1;
}
