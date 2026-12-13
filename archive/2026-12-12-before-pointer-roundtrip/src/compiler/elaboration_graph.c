#include "elaboration_graph_plan.h"
#include "elaboration_graph_scope.h"
#include "declaration.h"
#include "stage_symbols.h"

#include <string.h>

static const struct ir_term *apply(struct ir_elaboration_graph *owner, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{ return ir_elaboration_apply(owner->datatype->source, op, count, arguments); }

static const struct ir_term *result(struct ir_elaboration_graph *owner, const struct ir_term *const *fields)
{
	const struct ir_term *probe = ir_elaboration_graph_registry_projection(owner, fields[3], 2);
	if (!probe) return apply(owner, owner->result, 4, fields);
	probe = ir_conversion_request(owner->datatype->source->conversion, probe);
	return probe ? apply(owner, owner->probe_ready, 5,
		(const struct ir_term *[]){fields[0], fields[1], fields[2], fields[3], probe}) : NULL;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_elaboration_graph *owner = state;
	struct ir_elaboration *source = owner->datatype->source;
	const struct ir_term *head, *a[6];
	struct ir_sequent view;
	int planned = ir_elaboration_graph_plan_reduce(owner, graph, term, out);
	if (planned) return planned;
	if (ir_spine(term, 1, &head, a) && head == owner->project) {
		const struct ir_term *function, *schema, *witness;
		if (!ir_elaboration_graph_view(owner, a[0], &function, &schema, &witness)) { out->argument = 0; return 2; }
		const struct ir_term *premise = ir_elaboration_native(source, source->inferred->verifier->proof_require, 2,
			(const struct ir_term *[]){function, witness});
		out->term = premise ? ir_elaboration_native(source, source->inferred->verifier->proof_require, 2,
			(const struct ir_term *[]){premise, schema}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->start) {
		if (!ir_declaration_view(a[2])) return -1;
		const struct ir_term *function = ir_elaboration_context(source, a[0], a[1], a[3]);
		function = function ? apply(owner, source->as_value, 1, &function) : NULL;
		out->term = function ? apply(owner, owner->ready, 4,
			(const struct ir_term *[]){a[0], a[1], a[2], function}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->ready) {
		if (!ir_inferred_view(source->inferred, a[0], NULL, &view)) { out->argument = 0; return 2; }
		if (view.kind != IR_CONTEXT) return -1;
		if (!ir_inferred_view(source->inferred, a[3], NULL, &view)) { out->argument = 3; return 2; }
		const struct ir_term *base, *arguments;
		int partial = ir_elaboration_graph_partial_view(owner, a[3], &base, &arguments);
		if (partial < 0) return -2;
		if (partial) {
			base = apply(owner, source->as_value, 1, &base);
			const struct ir_term *request = base ? apply(owner, owner->ready, 4,
				(const struct ir_term *[]){a[0], a[1], a[2], base}) : NULL;
			out->term = request ? apply(owner, owner->partial, 4,
				(const struct ir_term *[]){a[0], a[3], arguments, request}) : NULL;
			return out->term ? 1 : -2;
		}
		const struct ir_term *plan = ir_elaboration_graph_plan_request(owner, a[0], a[1], a[2], a[3]);
		if (!plan) return -1;
		out->term = apply(owner, owner->planned, 5,
			(const struct ir_term *[]){a[0], a[1], a[2], a[3], plan});
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->partial) {
		const struct ir_term *function, *schema, *witness, *arguments = a[2], *argument;
		struct ir_sequent context;
		if (!ir_inferred_view(source->inferred, a[0], NULL, &context) || context.kind != IR_CONTEXT) return -1;
		if (!ir_elaboration_graph_view(owner, a[3], &function, &schema, &witness)) { out->argument = 3; return 2; }
		const struct ir_term *values = owner->datatype->rules->data->arguments_empty;
		const struct ir_term *runtime = values;
		while (arguments != owner->datatype->rules->data->arguments_empty) {
			if (!ir_datatype_arguments_view(owner->datatype->rules->data, arguments, &argument, &arguments)) return -1;
			struct ir_sequent parameter;
			if (!ir_inferred_view(source->inferred, argument, NULL, &parameter) || !ir_value_judgement(&parameter)) return -1;
			runtime = ir_datatype_arguments_push(owner->datatype->rules->data, parameter.subject, runtime);
			if (!runtime) return -2;
			if (parameter.context != context.subject) {
				argument = ir_elaboration_native(source, source->inferred->verifier->proof_weaken, 2,
					(const struct ir_term *[]){argument, a[0]});
				if (!argument) return -2;
			}
			values = ir_datatype_arguments_push(owner->datatype->rules->data, argument, values);
			if (!values) return -2;
		}
		values = ir_datatype_arguments_reverse(owner->datatype->rules->data, values, owner->datatype->rules->data->arguments_empty);
		schema = values ? ir_elaboration_apply_arguments(source, schema, values) : NULL;
		schema = schema ? apply(owner, source->as_value, 1, &schema) : NULL;
		witness = values ? ir_elaboration_apply_arguments(source, witness, values) : NULL;
		runtime = ir_datatype_arguments_reverse(owner->datatype->rules->data, runtime, owner->datatype->rules->data->arguments_empty);
		const struct ir_term *registry = runtime ? ir_elaboration_graph_registry_partial(owner,
			ir_elaboration_graph_registry(owner, a[3]), runtime) : NULL;
		if (!schema || !witness || !registry) return -2;
		out->term = apply(owner, owner->partial_ready, 4, (const struct ir_term *[]){a[1], schema, witness, registry});
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->partial_ready) {
		for (size_t i = 0; i < 3; ++i) if (!ir_inferred_view(source->inferred, a[i], NULL, NULL)) { out->argument = i; return 2; }
		out->term = result(owner, a);
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 5, &head, a) && head == owner->planned) {
		if (!ir_elaboration_graph_plan_complete(owner, a[4])) { out->argument = 4; return 2; }
		if (!ir_inferred_view(source->inferred, a[3], NULL, &view)) return -1;
		const struct ir_term *declaration = ir_elaboration_graph_declaration(owner, a[0], a[2], a[3], a[4]);
		if (!declaration) return -1;
		const struct ir_term *environment = ir_elaboration_graph_plan_environment(owner, a[1], a[4]);
		environment = environment ? ir_elaboration_binding(source, environment, view.subject, a[3]) : NULL;
		const struct ir_term *formed = environment ? ir_elaboration_context(source, a[0], environment, declaration) : NULL;
		out->term = formed ? apply(owner, owner->formed, 5,
			(const struct ir_term *[]){a[0], environment, a[3], a[4], formed}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 5, &head, a) && head == owner->formed) {
		if (!ir_inferred_view(source->inferred, a[4], NULL, &view)) { out->argument = 4; return 2; }
		const struct ir_term *witness, *type;
		if (!ir_elaboration_graph_witness(owner, a[2], a[3], view.subject, &witness, &type)) return -1;
		const struct ir_term *environment = ir_elaboration_binding(source, a[1], view.subject, a[4]);
		type = environment && type ? ir_elaboration_context(source, a[0], environment, type) : NULL;
		type = type ? apply(owner, source->as_type, 1, &type) : NULL;
		const struct ir_term *checked = witness && type ? ir_elaboration_check(source, a[0], environment, witness, type) : NULL;
		const struct ir_term *plan[4];
		if (!ir_spine(a[3], 4, &head, plan) || head != owner->plan) return -1;
		out->term = checked ? apply(owner, owner->finish, 4,
			(const struct ir_term *[]){a[2], a[4], checked, plan[3]}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->finish) {
		if (!ir_inferred_view(source->inferred, a[2], NULL, NULL)) { out->argument = 2; return 2; }
		out->term = result(owner, a);
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 5, &head, a) && head == owner->probe_ready) {
		const struct ir_term *probe;
		if (!ir_conversion_normal(source->conversion, a[4], &probe)) { out->argument = 4; return 2; }
		a[3] = ir_elaboration_graph_registry_probe_set(owner, a[3], probe);
		out->term = a[3] ? apply(owner, owner->result, 4, a) : NULL;
		return out->term ? 1 : -2;
	}
	return 0;
}

static int synthesize(void *state, struct ir_elaboration *source,
	const struct ir_elaboration_input *input, const struct ir_term **result)
{
	(void)source;
	struct ir_elaboration_graph *owner = state;
	const struct ir_term *head, *a[2];
	if (!ir_spine(input->term, 2, &head, a) || head != owner->syntax) return 0;
	if (!ir_declaration_view(a[0])) return -1;
	const struct ir_term *request = ir_elaboration_graph_request(owner, input->context, input->environment, a[0], a[1]);
	*result = request ? apply(owner, owner->project, 1, &request) : NULL;
	return *result ? 1 : -2;
}

/* The archived source spelling names the same unique opaque constructor.
 * The native schema, seal, fields and coverage requirements stay canonical. */
static int match_view(void *state, const struct ir_term *family,
	const struct ir_term *branches, const struct ir_term **result)
{
	struct ir_elaboration_graph *owner = state;
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *seal, *rows, *row, *label;
	*result = branches;
	if (!ir_datatype_family_view(data, family, &seal, NULL, NULL, &rows) || seal != owner->opaque_origin) return 1;
	rows = ir_datatype_schema_rows(data, rows);
	if (!rows || !ir_datatype_schemas_view(data, rows, &row, &rows) || rows != data->schemas_empty ||
		!ir_datatype_schema_view(data, row, &label, NULL, NULL)) return -1;
	const char *name = ir_label_view(label, IR_LABEL_CONSTRUCTOR);
	if (!name || strcmp(name, "call")) return -1;
	const struct ir_term *reverse = data->branches_empty;
	while (branches != data->branches_empty) {
		const struct ir_term *head, *entry[2], *source_label, *body;
		if (!ir_spine(branches, 2, &head, entry) || head != data->branches_push ||
			!ir_datatype_branch_view(data, entry[0], &source_label, &body)) return -1;
		name = ir_label_view(source_label, IR_LABEL_CONSTRUCTOR);
		if (!name) return -1;
		row = !strcmp(name, "case0") ? ir_datatype_branch(data, label, body) : entry[0];
		reverse = row ? ir_datatype_branches_push(data, row, reverse) : NULL;
		if (!reverse) return -2;
		branches = entry[1];
	}
	*result = ir_datatype_branches_reverse(data, reverse);
	return *result ? 1 : -2;
}

int ir_elaboration_graph_init(struct ir_elaboration_graph *owner, struct ir_elaboration_datatype *datatype)
{
	if (datatype->match_view) return 0;
	*owner = (struct ir_elaboration_graph){.datatype = datatype};
	struct ir_language *language = datatype->source->inferred->verifier->language;
	owner->prepare = ir_stage_symbol(language, IR_STAGE_GRAPH_PREPARE);
	owner->helper = ir_stage_symbol(language, IR_STAGE_GRAPH_HELPER);
	owner->callee = ir_stage_symbol(language, IR_STAGE_GRAPH_CALLEE);
	owner->named_call = ir_stage_symbol(language, IR_STAGE_GRAPH_NAMED_CALL);
	owner->trace_join = ir_stage_symbol(language, IR_STAGE_GRAPH_TRACE_JOIN);
	owner->partial = ir_stage_symbol(language, IR_STAGE_GRAPH_PARTIAL);
	owner->partial_ready = ir_stage_symbol(language, IR_STAGE_GRAPH_PARTIAL_READY);
	owner->case_context = ir_stage_symbol(language, IR_STAGE_GRAPH_CASE_CONTEXT);
	owner->resume_context = ir_stage_symbol(language, IR_STAGE_GRAPH_RESUME_CONTEXT);
	owner->recursive_callee = ir_stage_symbol(language, IR_STAGE_GRAPH_RECURSIVE_CALLEE);
	owner->recursive_call = ir_stage_symbol(language, IR_STAGE_GRAPH_RECURSIVE_CALL);
	owner->recursive_bind = ir_stage_symbol(language, IR_STAGE_GRAPH_RECURSIVE_BIND);
	owner->recursive_bound = ir_stage_symbol(language, IR_STAGE_GRAPH_RECURSIVE_BOUND);
	owner->hypothesis = ir_stage_symbol(language, IR_STAGE_GRAPH_HYPOTHESIS);
	owner->observation = ir_stage_symbol(language, IR_STAGE_GRAPH_OBSERVATION);
	owner->observed = ir_stage_symbol(language, IR_STAGE_GRAPH_OBSERVED);
	owner->probe_phase = ir_stage_symbol(language, IR_STAGE_GRAPH_PROBE_PHASE);
	owner->probe_ready = ir_stage_symbol(language, IR_STAGE_GRAPH_PROBE_READY);
	owner->start = ir_stage_symbol(language, IR_STAGE_GRAPH_START);
	owner->ready = ir_stage_symbol(language, IR_STAGE_GRAPH_READY);
	owner->formed = ir_stage_symbol(language, IR_STAGE_GRAPH_FORMED);
	owner->plan = ir_stage_symbol(language, IR_STAGE_GRAPH_PLAN);
	owner->planned = ir_stage_symbol(language, IR_STAGE_GRAPH_PLANNED);
	owner->scan = ir_stage_symbol(language, IR_STAGE_GRAPH_SCAN);
	owner->applied = ir_stage_symbol(language, IR_STAGE_GRAPH_APPLIED);
	owner->code = ir_stage_symbol(language, IR_STAGE_GRAPH_CODE);
	owner->split = ir_stage_symbol(language, IR_STAGE_GRAPH_SPLIT);
	owner->join = ir_stage_symbol(language, IR_STAGE_GRAPH_JOIN);
	owner->built = ir_stage_symbol(language, IR_STAGE_GRAPH_BUILT);
	owner->node = ir_stage_symbol(language, IR_STAGE_GRAPH_NODE);
	owner->rows = ir_stage_symbol(language, IR_STAGE_GRAPH_ROWS);
	owner->finish = ir_stage_symbol(language, IR_STAGE_GRAPH_FINISH);
	owner->result = ir_stage_symbol(language, IR_STAGE_GRAPH_RESULT);
	owner->syntax = ir_stage_symbol(language, IR_STAGE_GRAPH_SOURCE);
	owner->project = ir_stage_symbol(language, IR_STAGE_GRAPH_PROJECT);
	owner->opaque_origin = ir_stage_graph_origin(language);
	int ready = owner->observation && owner->observed && owner->probe_phase && owner->probe_ready && owner->prepare && owner->helper && owner->callee && owner->named_call && owner->trace_join && owner->partial && owner->partial_ready && owner->case_context && owner->resume_context && owner->recursive_callee && owner->recursive_call && owner->recursive_bind && owner->recursive_bound && owner->hypothesis && owner->start && owner->ready && owner->formed && owner->plan && owner->planned && owner->scan && owner->applied && owner->code && owner->split &&
		owner->join && owner->built && owner->node && owner->rows && owner->finish && owner->result && owner->syntax && owner->project &&
		ir_declaration_view(owner->opaque_origin) &&
		ir_elaboration_owner(datatype->source, (struct ir_elaboration_owner){
			.owner = ir_stage_owner(IR_STAGE_DOMAIN_GRAPH), .state = owner, .synthesize = synthesize});
	if (ready) { datatype->match_view_state = owner; datatype->match_view = match_view; }
	return ready;
}

const struct ir_term *ir_elaboration_graph_request(struct ir_elaboration_graph *owner,
	const struct ir_term *context, const struct ir_term *environment,
	const struct ir_term *origin, const struct ir_term *function)
{
	return context && environment && origin && function ? apply(owner, owner->start, 4,
		(const struct ir_term *[]){context, environment, origin, function}) : NULL;
}

int ir_elaboration_graph_view(const struct ir_elaboration_graph *owner, const struct ir_term *term,
	const struct ir_term **function, const struct ir_term **schema, const struct ir_term **witness)
{
	const struct ir_term *head, *a[4];
	if ((!ir_spine(term, 4, &head, a) && !ir_spine(term, 3, &head, a)) || head != owner->result) return 0;
	if (function) *function = a[0];
	if (schema) *schema = a[1];
	if (witness) *witness = a[2];
	return 1;
}

struct ir_rule ir_elaboration_graph_rule(struct ir_elaboration_graph *owner)
{ return (struct ir_rule){ir_stage_owner(IR_STAGE_DOMAIN_GRAPH), owner, reduce}; }

const struct ir_term *ir_elaboration_graph_registry(const struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *fields[4];
	return ir_spine(term, 4, &head, fields) && head == owner->result ? fields[3] :
		owner->datatype->rules->data->arguments_empty;
}
