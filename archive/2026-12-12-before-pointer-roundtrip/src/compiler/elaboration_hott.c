#include "elaboration_hott.h"
#include "stage_symbols.h"
#include "cbpv_verify.h"


static const struct ir_term *child(struct ir_elaboration *source, const struct ir_elaboration_input *input, const struct ir_term *term)
{
	return ir_elaboration_context(source, input->context, input->environment, term);
}

static const struct ir_term *endpoint(struct ir_elaboration *source, enum ir_judgement phase, const struct ir_term *task)
{
	return ir_elaboration_apply(source, phase == IR_VALUE_TYPE ? source->as_value : source->as_computation, 1, &task);
}

static int synthesize(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input, const struct ir_term **out)
{
	struct ir_elaboration_hott *adapter = state;
	struct ir_hott *hott = adapter->hott->hott;
	const struct ir_term *head, *arguments[2];
	if (ir_spine(input->term, 1, &head, arguments) && head == hott->act) {
		*out = ir_elaboration_apply(source, adapter->act_operand, 3,
			(const struct ir_term *[]){input->context, input->environment, child(source, input, arguments[0])});
		return *out ? 1 : -1;
	}
	if (ir_spine(input->term, 2, &head, arguments)) {
		if (head == hott->equal) {
			const struct ir_term *left = child(source, input, arguments[0]), *right = child(source, input, arguments[1]);
			left = ir_elaboration_apply(source, source->as_term, 1, &left); right = ir_elaboration_apply(source, source->as_term, 1, &right);
			*out = ir_elaboration_apply(source, adapter->equal, 4, (const struct ir_term *[]){input->context, input->environment, left, right});
			return *out ? 1 : -1;
		}
		for (size_t i = 0; i < IR_HOTT_FIELD_COUNT; ++i) {
			if (head != hott->fields[i]) continue;
			const struct ir_term *family = child(source, input, arguments[0]), *value = child(source, input, arguments[1]);
			family = ir_elaboration_apply(source, adapter->family, 1, &family); value = ir_elaboration_apply(source, source->as_value, 1, &value);
			*out = ir_elaboration_apply(source, adapter->field, 3, (const struct ir_term *[]){adapter->hott->fields[i], family, value});
			return *out ? 1 : -1;
		}
	}
	return 0;
}

static int adapt(void *state, struct ir_elaboration *source, const struct ir_term *operation, const struct ir_term *descriptor, const struct ir_term **out)
{
	struct ir_elaboration_hott *adapter = state;
	const struct ir_term *certificate;
	struct ir_sequent sequent; enum ir_judgement phase;
	if (!ir_inferred_view(source->inferred, descriptor, &certificate, &sequent) ||
		!ir_hott_family_view(adapter->hott, &sequent, &phase, NULL, NULL, NULL) || phase != IR_VALUE_TYPE ||
		(operation != source->as_value && operation != source->as_term && operation != source->as_computation)) return -1;
	const struct ir_term *proof = ir_proof(source->inferred->verifier, adapter->hott->family_value, 1, &certificate);
	*out = proof ? ir_elaboration_prove(source, proof) : NULL;
	if (*out && operation == source->as_computation) *out = ir_elaboration_apply(source, operation, 1, out);
	return *out ? 1 : -1;
}

static int eliminate(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *function, const struct ir_term **out)
{
	struct ir_elaboration_hott *adapter = state;
	struct ir_sequent sequent; enum ir_judgement phase;
	if (!ir_inferred_view(source->inferred, function, NULL, &sequent)) return -1;
	if (sequent.kind == IR_VALUE) {
		const struct ir_term *family = ir_elaboration_apply(source, adapter->family, 1, &function);
		*out = ir_elaboration_apply(source, source->callee, 4, (const struct ir_term *[]){input->context, input->environment, input->term, family});
		return *out ? 1 : -1;
	}
	const struct ir_term *operation;
	if (ir_hott_family_view(adapter->hott, &sequent, &phase, NULL, NULL, NULL)) operation = adapter->hott->apply_left;
	else if (ir_hott_partial_view(adapter->hott, &sequent, &phase, NULL, NULL, NULL, NULL)) operation = adapter->hott->apply_right;
	else return 0;
	const struct ir_term *argument = child(source, input, input->term);
	argument = endpoint(source, phase, argument);
	*out = ir_elaboration_apply(source, adapter->application, 3, (const struct ir_term *[]){operation, function, argument});
	return *out ? 1 : -1;
}

static int action(void *state, struct ir_elaboration *source, const struct ir_elaboration_input *input,
	const struct ir_term *operand, const struct ir_term *type, const struct ir_term *boundary, const struct ir_term **out)
{
	struct ir_elaboration_hott *adapter = state;
	struct ir_verifier *verifier = source->inferred->verifier;
	const struct ir_term *certificate, *type_certificate, *boundary_certificate;
	struct ir_sequent sequent;
	if (!ir_inferred_view(source->inferred, operand, &certificate, &sequent)) return -1;
	const struct ir_term *proof;
	if (boundary != source->empty) {
		if (sequent.kind == IR_VALUE_TYPE && source->abstract_computation && source->apply_computation) {
			const struct ir_term *direct = ir_elaboration_native(source, adapter->boundaries->proof_scope, 2,
				(const struct ir_term *[]){operand, boundary});
			const struct ir_term *derived = ir_elaboration_apply(source, adapter->type_begin, 2,
				(const struct ir_term *[]){operand, boundary});
			*out = direct && derived ? ir_elaboration_apply(source, source->attempt, 2,
				(const struct ir_term *[]){direct, derived}) : NULL;
			return *out ? 1 : -2;
		}
		if (sequent.kind == IR_COMPUTATION) {
			const struct ir_term *map = ir_elaboration_native(source, adapter->boundaries->proof_left, 1, &boundary);
			const struct ir_term *left = map ? ir_elaboration_native(source, adapter->boundaries->maps->proof_substitute, 2,
				(const struct ir_term *[]){operand, map}) : NULL;
			const struct ir_term *left_type = map ? ir_elaboration_native(source, adapter->boundaries->maps->proof_substitute, 2,
				(const struct ir_term *[]){type, map}) : NULL;
			const struct ir_term *candidate = left && left_type ? ir_elaboration_native(source, adapter->hott->reflexivity, 2,
				(const struct ir_term *[]){left_type, left}) : NULL;
			const struct ir_term *family = ir_elaboration_action(source, input->context, input->environment, type, boundary);
			*out = candidate && family ? ir_elaboration_native(source, adapter->boundaries->proof_witness, 4,
				(const struct ir_term *[]){operand, boundary, family, candidate}) : NULL;
			return *out ? 1 : -1;
		}
		if (!ir_inferred_view(source->inferred, boundary, &boundary_certificate, NULL)) return -1;
		proof = ir_proof(verifier, adapter->boundaries->proof_scope, 2, (const struct ir_term *[]){certificate, boundary_certificate});
	} else if (sequent.kind == IR_VALUE_TYPE || sequent.kind == IR_COMPUTATION_TYPE) proof = ir_proof(verifier, adapter->hott->diagonal, 1, &certificate);
	else {
		if (!ir_inferred_view(source->inferred, type, &type_certificate, NULL)) return -1;
		proof = ir_proof(verifier, adapter->hott->reflexivity, 2, (const struct ir_term *[]){type_certificate, certificate});
	}
	*out = proof ? ir_elaboration_prove(source, proof) : NULL; return *out ? 1 : -1;
}

static int type_action(struct ir_elaboration_hott *adapter, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_cbpv_verifier *cbpv = adapter->hott->cbpv_rules;
	const struct ir_term *head, *a[4];
	if (ir_spine(term, 2, &head, a) && head == adapter->type_finish) {
		struct ir_sequent value; const struct ir_term *expected;
		if (!ir_inferred_view(source->inferred, a[0], NULL, &value)) { out->argument = 0; return 2; }
		if (!ir_conversion_normal(source->conversion, a[1], &expected)) { out->argument = 1; return 2; }
		if (value.kind != IR_VALUE) return -1;
		const struct ir_term *claimed = ir_elaboration_native(source, verifier->proof_claim, 5,
			(const struct ir_term *[]){a[0], verifier->sorts[IR_VALUE], value.context, expected, value.classifier});
		out->term = claimed ? ir_elaboration_native(source, adapter->hott->value_family_proof, 1, &claimed) : NULL;
		return out->term ? 1 : -2;
	}
	int begin = ir_spine(term, 2, &head, a) && head == adapter->type_begin;
	int conclude = !begin && ir_spine(term, 3, &head, a) && head == adapter->type_conclude;
	if (!begin && !conclude && (!ir_spine(term, 4, &head, a) || head != adapter->type_apply)) return 0;
	struct ir_sequent type, boundary;
	if (!ir_inferred_view(source->inferred, a[0], NULL, &type)) { out->argument = 0; return 2; }
	if (!ir_inferred_view(source->inferred, a[1], NULL, &boundary)) { out->argument = 1; return 2; }
	struct ir_hott_boundary_view view;
	if (type.kind != IR_VALUE_TYPE || !ir_universe_level(type.classifier, NULL) ||
		!ir_hott_boundary_match(adapter->boundaries, type.context, &boundary, &view)) return -1;
	const struct ir_term *destination = ir_elaboration_native(source, verifier->proof_context_of, 1, &a[1]);
	const struct ir_term *gamma = ir_elaboration_native(source, verifier->proof_context_of, 1, &a[0]);
	if (!destination || !gamma) return -2;
	if (begin) {
		const struct ir_term *value = ir_elaboration_apply(source, source->as_value, 1, a);
		const struct ir_term *body = value ? ir_elaboration_native(source, cbpv->return_, 1, &value) : NULL;
		const struct ir_term *universe = ir_elaboration_context(source, gamma, source->empty, type.classifier);
		const struct ir_term *body_type = universe ? ir_elaboration_native(source, cbpv->f, 3,
			(const struct ir_term *[]){universe, cbpv->cbpv->total, cbpv->cbpv->empty_effects}) : NULL;
		const struct ir_object *keys[2]; const struct ir_term *values[2];
		for (size_t i = 0; i < 2; ++i) {
			keys[i] = ir_object_create(verifier->language->graph, IR_BINDER, NULL, NULL);
			values[i] = keys[i] ? ir_reference(verifier->language->graph, keys[i]) : NULL;
			if (!values[i]) return -2;
		}
		const struct ir_term *acted = ir_elaboration_native(source, adapter->hott->reflexivity, 2,
			(const struct ir_term *[]){values[1], values[0]});
		acted = acted ? ir_elaboration_native(source, verifier->proof_weaken, 2,
			(const struct ir_term *[]){acted, destination}) : NULL;
		const struct ir_term *applied = acted ? ir_elaboration_apply(source, adapter->type_apply, 4,
			(const struct ir_term *[]){a[0], a[1], type.context, acted}) : NULL;
		const struct ir_term *continuation = applied ? ir_elaboration_apply(source, adapter->type_conclude, 3,
			(const struct ir_term *[]){a[0], a[1], applied}) : NULL;
		for (size_t i = 2; continuation && i; --i)
			continuation = ir_lambda(verifier->language->graph, keys[i - 1], continuation);
		out->term = body && body_type && continuation ?
			ir_elaboration_abstract_computation(source, body, body_type, continuation) : NULL;
		return out->term ? 1 : -2;
	}
	size_t position = conclude ? 2 : 3;
	if (!ir_inferred_view(source->inferred, a[position], NULL, NULL)) { out->argument = position; return 2; }
	const struct ir_term *function;
	if (!conclude) {
		if (a[2] == verifier->empty_context) { out->term = a[3]; return 1; }
		const struct ir_term *parent; const struct ir_object *binder;
		if (!ir_context_view(verifier, a[2], &parent, NULL, &binder)) return -1;
		const struct ir_term *prefix = ir_elaboration_apply(source, adapter->type_apply, 4,
			(const struct ir_term *[]){a[0], a[1], parent, a[3]});
		function = prefix ? ir_elaboration_native(source, source->conversion->proof_normalize, 1, &prefix) : NULL;
		const struct ir_term *variable = ir_reference(verifier->language->graph, binder);
		const struct ir_term *value = variable ? ir_elaboration_native(source, verifier->proof_variable, 2,
			(const struct ir_term *[]){gamma, variable}) : NULL;
		const struct ir_term *maps[2] = {
			ir_elaboration_native(source, adapter->boundaries->proof_left, 1, &a[1]),
			ir_elaboration_native(source, adapter->boundaries->proof_right, 1, &a[1])};
		const struct ir_term *arguments[3];
		for (size_t i = 0; i < 2; ++i)
			arguments[i] = value && maps[i] ? ir_elaboration_native(source, adapter->boundaries->maps->proof_substitute, 2,
				(const struct ir_term *[]){value, maps[i]}) : NULL;
		arguments[2] = value ? ir_elaboration_native(source, adapter->boundaries->proof_scope, 2,
			(const struct ir_term *[]){value, a[1]}) : NULL;
		for (size_t i = 0; i < 3; ++i) {
			if (!function || !arguments[i]) return -2;
			function = ir_elaboration_apply_computation(source, function, arguments[i]);
			if (i != 2 && function) function = ir_elaboration_native(source, source->conversion->proof_normalize, 1, &function);
		}
		out->term = function;
		return out->term ? 1 : -2;
	}
	function = ir_elaboration_native(source, source->conversion->proof_normalize, 1, &a[2]);
	if (!function) return -2;
	const struct ir_term *value = ir_elaboration_native(source, cbpv->extract, 1, &function);
	value = value ? ir_elaboration_native(source, source->conversion->proof_reduce, 1, &value) : NULL;
	const struct ir_term *ends[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct ir_term *map = ir_elaboration_native(source,
			i ? adapter->boundaries->proof_right : adapter->boundaries->proof_left, 1, &a[1]);
		ends[i] = map ? ir_elaboration_native(source, adapter->boundaries->maps->proof_substitute, 2,
			(const struct ir_term *[]){a[0], map}) : NULL;
		ends[i] = ends[i] ? ir_elaboration_apply(source, source->as_value, 1, &ends[i]) : NULL;
	}
	const struct ir_term *universe = ir_elaboration_context(source, destination, source->empty, type.classifier);
	const struct ir_term *diagonal = universe ? ir_elaboration_native(source, adapter->hott->diagonal, 1, &universe) : NULL;
	const struct ir_term *identity = diagonal && ends[0] && ends[1] ? ir_elaboration_native(source, adapter->hott->instance, 3,
		(const struct ir_term *[]){diagonal, ends[0], ends[1]}) : NULL;
	identity = identity ? ir_elaboration_native(source, source->conversion->proof_normalize, 1, &identity) : NULL;
	value = value && identity ? ir_elaboration_native(source, source->conversion->proof_convert, 2,
		(const struct ir_term *[]){value, identity}) : NULL;
	const struct ir_term *expected = ir_hott_boundary_action(adapter->boundaries, &view, type.context, type.subject);
	expected = expected ? ir_conversion_request(source->conversion, expected) : NULL;
	out->term = value && expected ? ir_elaboration_apply(source, adapter->type_finish, 2,
		(const struct ir_term *[]){value, expected}) : NULL;
	return out->term ? 1 : -2;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct ir_elaboration_hott *adapter = state;
	int typed_action = type_action(adapter, term, out);
	if (typed_action) return typed_action;
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	const struct ir_term *head, *arguments[5], *certificate, *left_certificate, *right_certificate;
	struct ir_sequent sequent, left;
	if (ir_spine(term, 1, &head, arguments) && head == adapter->family) {
		if (!ir_inferred_view(source->inferred, arguments[0], &certificate, &sequent)) { out->argument = 0; return 2; }
		if (ir_hott_family_view(adapter->hott, &sequent, NULL, NULL, NULL, NULL)) { out->term = arguments[0]; return 1; }
		if (sequent.kind != IR_VALUE) {
			const struct ir_term *value = ir_elaboration_apply(source, source->as_value, 1, arguments);
			out->term = value ? ir_elaboration_apply(source, adapter->family, 1, &value) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_term *proof = ir_proof(verifier, adapter->hott->value_family_proof, 1, &certificate);
		out->term = proof ? ir_elaboration_prove(source, proof) : NULL; return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && head == adapter->act_operand) {
		if (!ir_inferred_view(source->inferred, arguments[2], &certificate, &sequent)) { out->argument = 2; return 2; }

		if (sequent.kind == IR_LOCAL) {
			const struct ir_term *value = ir_elaboration_apply(source, source->as_value, 1, &arguments[2]);
			out->term = ir_elaboration_apply(source, adapter->act_operand, 3, (const struct ir_term *[]){arguments[0], arguments[1], value});
			return out->term ? 1 : -1;
		}
		out->term = ir_elaboration_action(source, arguments[0], arguments[1], arguments[2], source->empty);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && (head == adapter->application || head == adapter->field)) {
		if (!ir_inferred_view(source->inferred, arguments[1], &left_certificate, NULL)) { out->argument = 1; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[2], &right_certificate, NULL)) { out->argument = 2; return 2; }
		const struct ir_term *proof = ir_proof(verifier, arguments[0], 2, (const struct ir_term *[]){left_certificate, right_certificate});
		out->term = proof ? ir_elaboration_prove(source, proof) : NULL; return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, arguments) && head == adapter->equal) {
		if (!ir_inferred_view(source->inferred, arguments[2], NULL, &left)) { out->argument = 2; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[3], NULL, NULL)) { out->argument = 3; return 2; }
		const struct ir_term *type = ir_elaboration_context(source, arguments[0], arguments[1], left.classifier);
		type = ir_elaboration_apply(source, source->as_type, 1, &type);
		out->term = ir_elaboration_apply(source, adapter->identity, 3, (const struct ir_term *[]){type, arguments[2], arguments[3]});
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 3, &head, arguments) && head == adapter->identity) {
		if (!ir_inferred_view(source->inferred, arguments[0], &certificate, &sequent)) { out->argument = 0; return 2; }
		if (!ir_inferred_view(source->inferred, arguments[1], &left_certificate, NULL) ||
			!ir_inferred_view(source->inferred, arguments[2], &right_certificate, NULL)) return -1;
		const struct ir_term *family = ir_proof(verifier, adapter->hott->diagonal, 1, &certificate);
		const struct ir_term *partial = family ? ir_proof(verifier, adapter->hott->apply_left, 2,
			(const struct ir_term *[]){family, left_certificate}) : NULL;
		out->term = partial ? ir_elaboration_apply(source, adapter->application, 3, (const struct ir_term *[]){
			adapter->hott->apply_right, ir_elaboration_prove(source, partial), endpoint(source, sequent.kind, arguments[2])}) : NULL;
		return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_hott_init(struct ir_elaboration_hott *adapter, struct ir_elaboration *source, struct ir_hott_boundaries *boundaries)
{
	struct ir_hott_verifier *hott = boundaries->hott;
	*adapter = (struct ir_elaboration_hott){.source = source, .hott = hott, .boundaries = boundaries};
	adapter->act_operand = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_ACT);
	adapter->family = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_FAMILY);
	adapter->application = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_APPLICATION);
	adapter->field = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_FIELD);
	adapter->equal = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_EQUAL);
	adapter->identity = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_IDENTITY);
	adapter->type_begin = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_TYPE_BEGIN);
	adapter->type_apply = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_TYPE_APPLY);
	adapter->type_conclude = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_TYPE_CONCLUDE);
	adapter->type_finish = ir_stage_symbol(source->inferred->verifier->language, IR_STAGE_HOTT_TYPE_FINISH);
	return adapter->act_operand && adapter->family && adapter->application && adapter->field && adapter->equal && adapter->identity &&
		adapter->type_begin && adapter->type_apply && adapter->type_conclude && adapter->type_finish &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = hott->hott->act->as.reference->owner, .state = adapter, .synthesize = synthesize, .apply = eliminate}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = hott->hott->equal->as.reference->owner, .state = adapter, .synthesize = synthesize}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.owner = hott->value_family->as.reference->owner, .state = adapter, .apply = eliminate, .adapt = adapt}) &&
		ir_elaboration_owner(source, (struct ir_elaboration_owner){.state = adapter, .action = action});
}

struct ir_rule ir_elaboration_hott_rule(struct ir_elaboration_hott *adapter) { return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_HOTT), adapter, reduce}; }
