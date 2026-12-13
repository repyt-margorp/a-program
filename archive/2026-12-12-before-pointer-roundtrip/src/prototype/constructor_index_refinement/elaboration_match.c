#include "elaboration_match.h"
#include "observed_hint.h"
#include "stage_symbols.h"

static const struct ir_term *apply(struct ir_elaboration_match *adapter, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{
	return ir_elaboration_apply(adapter->induction->datatype->source, op, count, arguments);
}

static const struct ir_term *infer(struct ir_elaboration_match *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *term, const struct ir_term *adapt)
{
	struct ir_elaboration *source = adapter->induction->datatype->source;
	const struct ir_term *request = ir_elaboration_context(source, context, environment, term);
	return request ? apply(adapter, adapt, 1, &request) : NULL;
}

static int row_view(struct ir_datatypes *data, const struct ir_term *list,
	const struct ir_term **label, const struct ir_term **body, const struct ir_term **tail)
{
	const struct ir_term *head, *entry[2], *row[2];
	if (!ir_spine(list, 2, &head, entry) || head != data->branches_push ||
		!ir_spine(entry[0], 2, &head, row) || head != data->branch ||
		!ir_label_view(row[0], IR_LABEL_CONSTRUCTOR)) return 0;
	*label = row[0]; *body = row[1]; *tail = entry[1]; return 1;
}

int ir_elaboration_match_constant_preimage(struct ir_elaboration_match *adapter,
	const struct ir_term *family, const struct ir_term *motive, const struct ir_term *classifier)
{
	struct ir_datatypes *data = adapter->induction->rules->formation->data;
	struct ir_graph *graph = data->language->graph;
	const struct ir_object *key = ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *constant = key ? ir_lambda(graph, key, classifier) : NULL;
	constant = constant ? ir_datatype_motive_lift(data, family, constant) : NULL;
	return constant ? ir_alpha_equal(motive, constant) : -1;
}

const struct ir_term *ir_elaboration_match_branch(struct ir_elaboration_match *adapter,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *family,
	const struct ir_term *label, const struct ir_term *raw)
{
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	const struct ir_term *constructor = ir_datatype_constructor(owner->rules->data, family, label);
	const struct ir_term *formed = constructor ? infer(adapter, context, environment, constructor, owner->source->as_computation) : NULL;
	return formed ? apply(adapter, adapter->branch_template, 6,
		(const struct ir_term *[]){context, environment, family, label, raw, formed}) : NULL;
}

const struct ir_term *ir_elaboration_match_lower_direct(struct ir_elaboration_match *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *family, const struct ir_term *motive,
	const struct ir_term *raw, const struct ir_term *value)
{
	struct ir_datatypes *data = adapter->induction->rules->formation->data;
	/* The shared induction producer checks the motive before annotating paired
	 * branch templates. Source and raw IR therefore use the same translation. */
	const struct ir_term *term = ir_datatype_induction(data, family, motive, raw, value);
	return term ? ir_elaboration_context(adapter->induction->datatype->source, context, environment, term) : NULL;
}

/* A dependent motive using the original scrutinee commonly needs its branch
 * constructor substitution. This only orders two checked proposals; it neither
 * equates a neutral value with its reconstruction nor changes native rules. */
static int refine_first(const struct ir_term *motive, const struct ir_term *raw, const struct ir_term *value)
{
	if (value->kind != IR_REFERENCE || value->as.reference->kind != IR_BINDER) return 0;
	int used = ir_free_occurs(raw, value->as.reference);
	if (used <= 0) return used;
	while (motive->kind == IR_LAMBDA) {
		used = ir_free_occurs(motive->as.lambda.body, motive->as.lambda.binder);
		if (used) return used;
		motive = motive->as.lambda.body;
	}
	return 0;
}

const struct ir_term *ir_elaboration_match_lower(struct ir_elaboration_match *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *family, const struct ir_term *motive,
	const struct ir_term *raw, const struct ir_term *value)
{
	/* Motive discovery can place this request under a continuation before
	 * Beta supplies its motive. Select the strategy in IR after substitution. */
	return apply(adapter, adapter->lower, 6,
		(const struct ir_term *[]){context, environment, family, motive, raw, value});
}

static const struct ir_term *lower_ready(struct ir_elaboration_match *adapter, const struct ir_term *context,
	const struct ir_term *environment, const struct ir_term *family, const struct ir_term *motive,
	const struct ir_term *raw, const struct ir_term *value)
{
	struct ir_elaboration *source = adapter->induction->datatype->source;
	int priority = refine_first(motive, raw, value);
	if (priority < 0) return NULL;
	const struct ir_term *direct = ir_elaboration_match_lower_direct(adapter, context, environment, family, motive, raw, value);
	const struct ir_term *checked = infer(adapter, context, environment, value, source->as_value);
	const struct ir_term *fallback = checked ? apply(adapter, adapter->refine, 6,
		(const struct ir_term *[]){context, environment, family, motive, raw, checked}) : NULL;
	return direct && fallback ? apply(adapter, source->attempt, 2,
		(const struct ir_term *[]){priority ? fallback : direct, priority ? direct : fallback}) : NULL;
}

int ir_elaboration_match_synthesize(struct ir_elaboration_match *adapter,
	const struct ir_elaboration_input *input, const struct ir_term **out)
{
	struct ir_elaboration *source = adapter->induction->datatype->source;
	const struct ir_term *head, *a[3];
	if (!ir_spine(input->term, 3, &head, a) || head != adapter->induction->rules->formation->data->match) return 0;
	const struct ir_term *value = infer(adapter, input->context, input->environment, a[0], source->as_value);
	*out = value ? apply(adapter, adapter->scrutinee, 5,
		(const struct ir_term *[]){input->context, input->environment, a[1], a[2], value}) : NULL;
	return *out ? 1 : -1;
}

int ir_elaboration_match_reduce(struct ir_elaboration_match *adapter, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	int checked = ir_elaboration_match_check_reduce(adapter, graph, term, out);
	if (checked) return checked;
	int refine = ir_elaboration_match_refine_reduce(adapter, graph, term, out);
	if (refine) return refine;
	int hint = ir_elaboration_match_hint_reduce(adapter, graph, term, out);
	if (hint) return hint;
	int index_action = ir_elaboration_match_index_reduce(adapter, graph, term, out);
	if (index_action) return index_action;
	int family_action = ir_elaboration_match_family_reduce(adapter, graph, term, out);
	if (family_action) return family_action;
	struct ir_elaboration_datatype *owner = adapter->induction->datatype;
	struct ir_elaboration *source = owner->source;
	struct ir_datatypes *data = owner->rules->data;
	struct ir_sequent value, type, branch;
	const struct ir_term *head, *a[9], *family;
	if (ir_spine(term, 6, &head, a) && head == adapter->lower) {
		if (a[3]->kind != IR_LAMBDA) { out->argument = 3; return 2; }
		out->term = lower_ready(adapter, a[0], a[1], a[2], a[3], a[4], a[5]);
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 6, &head, a) && head == adapter->branch_template) {
		if (!ir_inferred_view(source->inferred, a[5], NULL, &branch)) { out->argument = 5; return 2; }
		if (branch.kind != IR_COMPUTATION) return -1;
		const struct ir_term *annotated;
		if (ir_datatype_case_lambda_typed(adapter->induction->rules->compute,
			a[2], a[3], branch.classifier, a[4], &annotated) != 1) return -1;
		out->term = infer(adapter, a[0], a[1], annotated, source->as_computation);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 5, &head, a) && head == adapter->scrutinee) {
		if (!ir_inferred_view(source->inferred, a[4], NULL, &value)) { out->argument = 4; return 2; }
		if (value.kind != IR_VALUE || !ir_datatype_type_view(data, value.classifier, NULL, NULL)) return -1;
		const struct ir_term *formed = infer(adapter, a[0], a[1], value.classifier, source->as_type);
		out->term = formed ? apply(adapter, adapter->domain, 6,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], a[4], formed}) : NULL;
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 6, &head, a) && head == adapter->domain) {
		if (!ir_inferred_view(source->inferred, a[5], NULL, &type)) { out->argument = 5; return 2; }
		if (!ir_inferred_view(source->inferred, a[4], NULL, &value) || value.kind != IR_VALUE ||
			type.kind != IR_VALUE_TYPE || !ir_same_context(&type, &value) ||
			ir_alpha_equal(type.subject, value.classifier) != 1 ||
			!ir_datatype_type_view(data, type.subject, &family, NULL)) return -1;
		/* Every motive candidate reuses this exact typed observation. Re-inferring
		 * only its native subject would erase explicit named-call lineage. */
		a[1] = ir_elaboration_binding(source, a[1], value.subject, a[4]);
		if (!a[1]) return -2;
		if (owner->match_view) {
			int status = owner->match_view(owner->match_view_state, family, a[3], &a[3]);
			if (status != 1) return status;
		}
		if (a[2] != data->match_infer) {
			const struct ir_term *indices;
			if (!ir_datatype_type_view(data, value.classifier, NULL, &indices)) return -1;
			int status = ir_elaboration_match_parameters(adapter, family, indices, &a[2], &a[3]);
			if (status < 0) return status;
		}
		if (a[2] == data->match_infer) {
			const struct ir_term *last = ir_elaboration_match_family(adapter, a[0], a[1], family, a[3], value.subject);
			if (!last) return -1;
			const struct ir_term *cursor = a[3], *label, *raw, *tail;
			const struct ir_object *motive_key = ir_object_create(graph, IR_BINDER, NULL, NULL);
			const struct ir_term *motive = motive_key ? ir_reference(graph, motive_key) : NULL;
			const struct ir_term *lower = motive ? ir_elaboration_match_lower(adapter,
				a[0], a[1], family, motive, a[3], value.subject) : NULL;
			const struct ir_term *continuation = lower ? ir_lambda(graph, motive_key, lower) : NULL;
			while (cursor != data->branches_empty) {
				if (!row_view(data, cursor, &label, &raw, &tail)) return -1;
				const struct ir_term *candidate = continuation ? ir_elaboration_match_hint_observed(adapter,
					a[0], a[1], family, label, raw, continuation, a[4]) : NULL;
				last = candidate ? apply(adapter, source->attempt, 2, (const struct ir_term *[]){candidate, last}) : NULL;
				if (!last) return -1;
				cursor = tail;
			}
			cursor = a[3];
			/* The original family strategy remains the fallback. Index cases
			 * propose complete, independently checked ordinary motives. */
			const struct ir_term *signature;
			int indexed = ir_datatype_family_view(data, family, NULL, NULL, &signature, NULL) &&
				signature != data->indices_empty;
			while (indexed && cursor != data->branches_empty) {
				if (!row_view(data, cursor, &label, &raw, &tail)) return -1;
				int possible = ir_elaboration_match_index_possible(adapter, family, label);
				if (possible < 0) return -1;
				if (possible) {
					const struct ir_term *candidate = ir_elaboration_match_index(adapter,
						a[0], a[1], family, a[3], a[4], label, raw);
					last = candidate ? apply(adapter, source->attempt, 2, (const struct ir_term *[]){candidate, last}) : NULL;
					if (!last) return -1;
				}
				cursor = tail;
			}
			cursor = a[3];
			while (cursor != data->branches_empty) {
				if (!row_view(data, cursor, &label, &raw, &tail)) return -1;
				int status = ir_datatype_branch_nonrecursive(adapter->induction->rules->compute, family, label);
				if (status < 0) return -1;
				if (status) {
					const struct ir_term *candidate = ir_elaboration_match_branch(adapter, a[0], a[1], family, label, raw);
					const struct ir_term *first = candidate ? apply(adapter, adapter->candidate, 9,
						(const struct ir_term *[]){a[0], a[1], family, a[3], a[4], raw, candidate, label, a[5]}) : NULL;
					out->term = first ? apply(adapter, source->attempt, 2, (const struct ir_term *[]){first, last}) : NULL;
					return out->term ? 1 : -1;
				}
				cursor = tail;
			}
			out->term = last; return 1;
		}
		if (a[2]->kind != IR_LAMBDA) return -1;
		out->term = ir_elaboration_match_lower(adapter, a[0], a[1], family, a[2], a[3], value.subject);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 9, &head, a) && head == adapter->candidate) {
		if (!ir_inferred_view(source->inferred, a[6], NULL, &branch)) { out->argument = 6; return 2; }
		if (branch.kind != IR_COMPUTATION) return -1;
		if (!ir_inferred_view(source->inferred, a[4], NULL, &value) || value.kind != IR_VALUE) return -1;
		const struct ir_term *classifier = branch.classifier, *reversed = data->arguments_empty;
		size_t fields;
		if (!ir_datatype_branch_arity(adapter->induction->rules->compute, a[2], a[7], &fields)) return -1;
		for (size_t i = 0; i < fields; ++i) {
			const struct ir_object *field;
			if (!ir_pi_view(owner->pi->pi, classifier, NULL, &field, &classifier)) return -1;
			const struct ir_term *variable = ir_reference(graph, field);
			reversed = variable ? ir_datatype_arguments_push(data, variable, reversed) : NULL;
			if (!reversed) return -1;
		}
		const struct ir_term *arguments = data->arguments_empty;
		while (reversed != data->arguments_empty) {
			const struct ir_term *field;
			if (!ir_datatype_arguments_view(data, reversed, &field, &reversed)) return -1;
			arguments = ir_datatype_arguments_push(data, field, arguments);
			if (!arguments) return -1;
		}
		const struct ir_term *preimage = ir_datatype_branch_preimage(adapter->induction->rules->compute,
			a[2], a[7], arguments, classifier);
		const struct ir_term *fallback = preimage ? apply(adapter, adapter->domain, 6,
			(const struct ir_term *[]){a[0], a[1], preimage, a[3], a[4], a[8]}) : NULL;
		/* Rechecking in Gamma rejects classifiers escaping pattern scopes. */
		const struct ir_term *formed = infer(adapter, a[0], a[1], classifier, source->as_type);
		const struct ir_term *constant = formed ? apply(adapter, adapter->result_type, 6,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], value.subject, formed}) : NULL;
		int duplicate = preimage ? ir_elaboration_match_constant_preimage(adapter, a[2], preimage, classifier) : 0;
		if (duplicate < 0) return -1;
		out->term = duplicate ? constant : (constant && fallback ?
			apply(adapter, source->attempt, 2, (const struct ir_term *[]){constant, fallback}) : NULL);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 6, &head, a) && head == adapter->result_type) {
		if (!ir_inferred_view(source->inferred, a[5], NULL, &type)) { out->argument = 5; return 2; }
		if (type.kind != IR_COMPUTATION_TYPE) return -1;
		const struct ir_object *z = ir_object_create(graph, IR_BINDER, NULL, NULL);
		const struct ir_term *motive = z ? ir_lambda(graph, z, type.subject) : NULL;
		motive = motive ? ir_datatype_motive_lift(data, a[2], motive) : NULL;
		out->term = motive ? ir_elaboration_match_lower(adapter, a[0], a[1], a[2], motive, a[3], a[4]) : NULL;
		return out->term ? 1 : -1;
	}

	return 0;
}

int ir_elaboration_match_init(struct ir_elaboration_match *adapter, struct ir_elaboration_induction *induction)
{
	if (induction->datatype->match || induction->datatype->rules->verifier->active) return 0;
	*adapter = (struct ir_elaboration_match){.induction = induction};
	struct ir_language *language = induction->datatype->rules->data->language;
	adapter->scrutinee = ir_stage_symbol(language, IR_STAGE_MATCH_SCRUTINEE);
	adapter->domain = ir_stage_symbol(language, IR_STAGE_MATCH_DOMAIN);
	adapter->branch_template = ir_stage_symbol(language, IR_STAGE_MATCH_BRANCH_TEMPLATE);
	adapter->candidate = ir_stage_symbol(language, IR_STAGE_MATCH_CANDIDATE);
	adapter->result_type = ir_stage_symbol(language, IR_STAGE_MATCH_RESULT_TYPE);
	adapter->family_rows = ir_stage_symbol(language, IR_STAGE_MATCH_FAMILY_ROWS);
	adapter->family_branch = ir_stage_symbol(language, IR_STAGE_MATCH_FAMILY_BRANCH);
	adapter->family_code = ir_stage_symbol(language, IR_STAGE_MATCH_FAMILY_CODE);
	adapter->index_branch = ir_stage_symbol(language, IR_STAGE_MATCH_INDEX_BRANCH);
	adapter->index_ready = ir_stage_symbol(language, IR_STAGE_MATCH_INDEX_READY);
	adapter->index_rows = ir_stage_symbol(language, IR_STAGE_MATCH_INDEX_ROWS);
	adapter->index_code = ir_stage_symbol(language, IR_STAGE_MATCH_INDEX_CODE);
	adapter->hint_match = ir_stage_symbol(language, IR_STAGE_RESULT_MATCH);
	adapter->hint_probe = ir_stage_symbol(language, IR_STAGE_RESULT_PROBE);
	adapter->hint_branch = ir_stage_symbol(language, IR_STAGE_RESULT_BRANCH);
	adapter->hint_constant = ir_stage_symbol(language, IR_STAGE_RESULT_CONSTANT);
	adapter->refine = ir_stage_symbol(language, IR_STAGE_MATCH_REFINE);
	adapter->lower = ir_stage_symbol(language, IR_STAGE_MATCH_LOWER);
	adapter->refine_code = ir_stage_symbol(language, IR_STAGE_MATCH_REFINE_CODE);
	adapter->check_scrutinee = ir_stage_symbol(language, IR_STAGE_MATCH_CHECK_SCRUTINEE);
	adapter->check_branch = ir_stage_symbol(language, IR_STAGE_MATCH_CHECK_BRANCH);
	if (!adapter->scrutinee || !adapter->domain || !adapter->branch_template || !adapter->candidate || !adapter->result_type ||
		!adapter->family_rows || !adapter->family_branch || !adapter->family_code ||
		!adapter->index_branch || !adapter->index_ready || !adapter->index_rows || !adapter->index_code ||
		!adapter->hint_match || !adapter->hint_probe || !adapter->hint_branch || !adapter->hint_constant ||
		!adapter->lower || !adapter->refine || !adapter->refine_code || !adapter->check_scrutinee || !adapter->check_branch) return 0;
	induction->datatype->match = adapter; return 1;
}
