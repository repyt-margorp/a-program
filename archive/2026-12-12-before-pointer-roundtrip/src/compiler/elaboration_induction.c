#include "elaboration_induction.h"
#include "stage_symbols.h"

static const struct ir_term *apply(struct ir_elaboration_induction *a, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{ return ir_elaboration_apply(a->datatype->source, op, count, arguments); }

static const struct ir_term *infer(struct ir_elaboration_induction *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *term, const struct ir_term *adapt)
{
	struct ir_elaboration *source = adapter->datatype->source;
	const struct ir_term *request = ir_elaboration_context(source, context, environment, term);
	return request ? apply(adapter, adapt, 1, &request) : NULL;
}

static const struct ir_term *computed_type(struct ir_elaboration_induction *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *type)
{
	struct ir_elaboration *source = adapter->datatype->source;
	const struct ir_term *request = ir_elaboration_normalized_context(source, context, environment, type);
	return request ? apply(adapter, source->as_type, 1, &request) : NULL;
}

int ir_elaboration_induction_synthesize(struct ir_elaboration_induction *adapter,
	const struct ir_elaboration_input *input, const struct ir_term **out)
{
	const struct ir_term *head, *a[4];
	struct ir_elaboration *source = adapter->datatype->source;
	if (ir_spine(input->term, 4, &head, a) && head == adapter->rules->formation->data->observation) {
		const struct ir_term *expanded = ir_datatype_observation_expand(adapter->rules->compute, input->term);
		const struct ir_term *request = expanded ? ir_elaboration_context(source, input->context, input->environment, expanded) : NULL;
		*out = request ? ir_elaboration_native(source, source->conversion->proof_reduce, 1, &request) : NULL;
		return *out ? 1 : -1;
	}
	if (!ir_spine(input->term, 4, &head, a) || head != adapter->rules->formation->data->induction) return 0;
	if (a[1]->kind != IR_LAMBDA) return -1;
	const struct ir_term *schemas = ir_elaboration_datatype_schemas_request(adapter->datatype,
		input->context, input->environment, a[0]);
	*out = schemas ? apply(adapter, adapter->rows, 7,
		(const struct ir_term *[]){input->context, input->environment, a[0], a[1], a[2], a[3], schemas}) : NULL;
	return *out ? 1 : -1;
}

int ir_elaboration_induction_reduce(struct ir_elaboration_induction *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_datatype *owner = adapter->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatype_induction_verifier *rules = adapter->rules;
	struct ir_datatypes *data = rules->formation->data;
	struct ir_verifier *verifier = rules->formation->verifier;
	const struct ir_term *head, *a[13], *bound, *family, *motive;
	struct ir_sequent context, sequent;
	if (ir_spine(term, 7, &head, a) && head == adapter->rows) {
		if (!ir_inferred_view(source->inferred, a[0], NULL, &context)) { out->argument = 0; return 2; }
		if (!ir_inferred_view(source->inferred, a[6], NULL, &sequent)) { out->argument = 6; return 2; }
		const struct ir_term *seal, *signature, *code;
		if (context.kind != IR_CONTEXT || !ir_datatype_schemas_type_view(rules->formation, &sequent, &bound) ||
			ir_alpha_equal(context.subject, sequent.context) != 1 || a[3]->kind != IR_LAMBDA ||
			!ir_datatype_family_view(data, a[2], &seal, NULL, NULL, NULL) ||
			ir_datatype_family_code(rules->formation, &sequent, seal, &bound, &family, &code) != 1 ||
			!ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL)) return -1;
		const struct ir_term *formed = ir_elaboration_native(source, rules->formation->code, 2,
			(const struct ir_term *[]){a[6], seal});
		out->term = formed ? apply(adapter, adapter->indices, 12,
			(const struct ir_term *[]){a[0], a[1], family, seal, a[4], a[5], a[6], formed, signature, a[3], data->indices_empty, a[0]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 12, &head, a) && head == adapter->indices) {
		if (!ir_inferred_view(source->inferred, a[7], NULL, &sequent)) { out->argument = 7; return 2; }
		if (a[9]->kind != IR_LAMBDA) return -1;
		const struct ir_term *environment = a[1];
		if (a[10] == data->indices_empty) {
			environment = ir_elaboration_binding(source, environment, sequent.subject, a[7]);
			if (!environment) return -1;
		}
		if (a[8] != data->indices_empty) {
			const struct ir_term *domain;
			if (!ir_datatype_indices_view(data, a[8], &domain, NULL, NULL, NULL)) return -1;
			const struct ir_term *formed = infer(adapter, a[11], environment, domain, source->as_domain);
			out->term = formed ? apply(adapter, adapter->index, 13,
				(const struct ir_term *[]){a[0], environment, a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], formed}) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_object *old = a[9]->as.lambda.binder;
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
		const struct ir_term *z = fresh ? ir_reference(graph, fresh) : NULL;
		const struct ir_term *body = z ? ir_substitute(graph, a[9]->as.lambda.body, 1, &(struct ir_binding){old, z}) : NULL;
		const struct ir_term *code = ir_elaboration_native(source, verifier->proof_weaken, 2, (const struct ir_term *[]){a[7], a[11]});
		const struct ir_term *fiber = code ? apply(adapter, owner->code_apply, 4,
			(const struct ir_term *[]){a[11], environment, a[10], code}) : NULL;
		fiber = fiber ? apply(adapter, source->as_domain, 1, &fiber) : NULL;
		out->term = body && fiber ? apply(adapter, adapter->domain, 10,
			(const struct ir_term *[]){a[0], environment, a[3], a[4], a[5], a[6], a[11], z, body, fiber}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 13, &head, a) && head == adapter->index) {
		if (!ir_inferred_view(source->inferred, a[12], NULL, &sequent)) { out->argument = 12; return 2; }
		const struct ir_term *level, *tail;
		const struct ir_object *binder;
		if (sequent.kind != IR_VALUE_TYPE || a[9]->kind != IR_LAMBDA ||
			!ir_datatype_indices_view(data, a[8], NULL, &level, &binder, &tail) || level != sequent.classifier) return -1;
		const struct ir_object *old = a[9]->as.lambda.binder;
		const struct ir_object *fresh = ir_object_create(graph, IR_BINDER, old->owner, old->payload);
		const struct ir_term *key = fresh ? ir_reference(graph, fresh) : NULL;
		tail = key ? ir_substitute(graph, tail, 1, &(struct ir_binding){binder, key}) : NULL;
		const struct ir_term *body = key ? ir_substitute(graph, a[9]->as.lambda.body, 1, &(struct ir_binding){old, key}) : NULL;
		const struct ir_term *prefix = key ? ir_datatype_arguments_append(data, a[10], data->indices_empty, key) : NULL;
		const struct ir_term *extended = key ? ir_elaboration_native(source, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){a[11], a[12], key}) : NULL;
		out->term = tail && body && prefix && extended ? apply(adapter, adapter->indices, 12,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], tail, body, prefix, extended}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 10, &head, a) && head == adapter->domain) {
		if (!ir_inferred_view(source->inferred, a[9], NULL, &sequent)) { out->argument = 9; return 2; }
		if (sequent.kind != IR_VALUE_TYPE || a[7]->kind != IR_REFERENCE || a[7]->as.reference->kind != IR_BINDER) return -1;
		const struct ir_term *extended = ir_elaboration_native(source, verifier->proof_context_extend, 3,
			(const struct ir_term *[]){a[6], a[9], a[7]});
		const struct ir_term *environment = ir_elaboration_binding(source, a[1], sequent.subject, a[9]);
		const struct ir_term *formed = extended && environment ? infer(adapter, extended, environment, a[8], source->as_type) : NULL;
		out->term = formed ? apply(adapter, adapter->body, 8,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], a[5], a[7], formed}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 8, &head, a) && head == adapter->body) {
		if (!ir_inferred_view(source->inferred, a[7], NULL, &sequent)) { out->argument = 7; return 2; }
		const struct ir_term *formed = a[7];
		if (sequent.kind == IR_VALUE_TYPE) formed = ir_elaboration_native(source, owner->cbpv->f, 3,
			(const struct ir_term *[]){formed, owner->cbpv->cbpv->total, owner->cbpv->cbpv->empty_effects});
		else if (sequent.kind != IR_COMPUTATION_TYPE) return -1;
		const struct ir_term *frame = formed ? ir_elaboration_native(source, rules->motive, 4,
			(const struct ir_term *[]){a[5], formed, a[2], a[6]}) : NULL;
		out->term = frame ? apply(adapter, adapter->frame, 5,
			(const struct ir_term *[]){a[0], a[1], a[3], a[4], frame}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->frame) {
		if (!ir_inferred_view(source->inferred, a[0], NULL, &context)) { out->argument = 0; return 2; }
		if (!ir_inferred_view(source->inferred, a[4], NULL, &sequent)) { out->argument = 4; return 2; }
		if (context.kind != IR_CONTEXT || !ir_datatype_motive_view(rules, &sequent, NULL, NULL, NULL) ||
			ir_alpha_equal(context.subject, sequent.context) != 1) return -1;
		const struct ir_term *branches = apply(adapter, adapter->branches, 4, (const struct ir_term *[]){a[0], a[1], a[4], a[2]});
		const struct ir_term *value = infer(adapter, a[0], a[1], a[3], source->as_value);
		out->term = branches && value ? apply(adapter, adapter->scrutinee, 5,
			(const struct ir_term *[]){a[0], a[1], a[4], branches, value}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 4, &head, a) && head == adapter->branches) {
		if (!ir_inferred_view(source->inferred, a[2], NULL, &sequent)) { out->argument = 2; return 2; }
		if (!ir_datatype_motive_view(rules, &sequent, &family, &motive, NULL)) return -1;
		if (a[3] == data->branches_empty) {
			out->term = ir_elaboration_native(source, rules->empty, 1, &a[2]); return out->term ? 1 : -1;
		}
		const struct ir_term *entry[2], *row[2];
		if (!ir_spine(a[3], 2, &head, entry) || head != data->branches_push ||
			!ir_spine(entry[0], 2, &head, row) || head != data->branch || !ir_label_view(row[0], IR_LABEL_CONSTRUCTOR)) return -1;
		const struct ir_term *type = ir_datatype_branch_type(rules->compute, family, row[0], motive);
		const struct ir_term *type_request = type ? computed_type(adapter, a[0], a[1], type) : NULL;
		const struct ir_term *branch = type_request ? apply(adapter, adapter->branch_body, 6,
			(const struct ir_term *[]){a[0], a[1], a[2], row[0], row[1], type_request}) : NULL;
		const struct ir_term *tail = apply(adapter, adapter->branches, 4, (const struct ir_term *[]){a[0], a[1], a[2], entry[1]});
		out->term = branch && tail ? ir_elaboration_native(source, rules->push, 2, (const struct ir_term *[]){branch, tail}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 6, &head, a) && head == adapter->branch_body) {
		struct ir_sequent type;
		if (!ir_inferred_view(source->inferred, a[5], NULL, &type)) { out->argument = 5; return 2; }
		if (type.kind != IR_COMPUTATION_TYPE || !ir_inferred_view(source->inferred, a[2], NULL, &sequent) ||
			!ir_datatype_motive_view(rules, &sequent, &family, &motive, NULL)) return -1;
		const struct ir_term *expression = a[4];
		if (expression->kind == IR_LAMBDA && ir_datatype_branch_lambda_typed(rules->compute,
			family, a[3], motive, type.subject, expression, &expression) != 1) return -1;
		const struct ir_term *body = ir_elaboration_check(source, a[0], a[1], expression, a[5]);
		out->term = body ? ir_elaboration_native(source, rules->branch, 4,
			(const struct ir_term *[]){a[2], a[5], body, a[3]}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->scrutinee) {
		if (!ir_inferred_view(source->inferred, a[2], NULL, &sequent)) { out->argument = 2; return 2; }
		if (!ir_datatype_motive_view(rules, &sequent, NULL, &motive, NULL)) return -1;
		if (!ir_inferred_view(source->inferred, a[3], NULL, NULL)) { out->argument = 3; return 2; }
		struct ir_sequent value;
		if (!ir_inferred_view(source->inferred, a[4], NULL, &value)) { out->argument = 4; return 2; }
		if (value.kind != IR_VALUE) return -1;
		const struct ir_term *fiber = infer(adapter, a[0], a[1], value.classifier, source->as_domain);
		const struct ir_term *formed = fiber ? ir_elaboration_native(source, rules->instance_type, 3,
			(const struct ir_term *[]){a[2], fiber, a[4]}) : NULL;
		out->term = formed && fiber ? ir_elaboration_native(source, rules->induction, 5,
			(const struct ir_term *[]){a[2], a[3], fiber, a[4], formed}) : NULL;
		return out->term ? 1 : -1;
	}
	return 0;
}

int ir_elaboration_induction_init(struct ir_elaboration_induction *adapter,
	struct ir_elaboration_datatype *datatype, struct ir_datatype_induction_verifier *rules)
{
	if (datatype->rules != rules->formation || datatype->induction || datatype->source->inferred->verifier->active) return 0;
	*adapter = (struct ir_elaboration_induction){.datatype = datatype, .rules = rules};
	struct ir_language *language = rules->formation->data->language;
	adapter->rows = ir_stage_symbol(language, IR_STAGE_INDUCTION_ROWS);
	adapter->domain = ir_stage_symbol(language, IR_STAGE_INDUCTION_DOMAIN);
	adapter->frame = ir_stage_symbol(language, IR_STAGE_INDUCTION_FRAME);
	adapter->branches = ir_stage_symbol(language, IR_STAGE_INDUCTION_BRANCHES);
	adapter->scrutinee = ir_stage_symbol(language, IR_STAGE_INDUCTION_SCRUTINEE);
	adapter->indices = ir_stage_symbol(language, IR_STAGE_INDUCTION_INDICES);
	adapter->index = ir_stage_symbol(language, IR_STAGE_INDUCTION_INDEX);
	adapter->body = ir_stage_symbol(language, IR_STAGE_INDUCTION_BODY);
	adapter->branch_body = ir_stage_symbol(language, IR_STAGE_INDUCTION_BRANCH_BODY);
	if (!adapter->rows || !adapter->domain || !adapter->frame || !adapter->branches || !adapter->scrutinee ||
		!adapter->indices || !adapter->index || !adapter->body || !adapter->branch_body) return 0;
	datatype->induction = adapter; return 1;
}
