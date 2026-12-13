#include "elaboration_graph_plan.h"
#include "constructor_pattern.h"
#include "pattern.h"
#include "elaboration_graph_expression.h"
#include "elaboration_graph_recursion.h"
#include "elaboration_graph_scope.h"
#include "elaboration_graph_observation.h"
#include "elaboration_induction.h"
#include "declaration.h"
#include "stage_symbols.h"
#include "store.h"
#include "memory.h"

#include <stdio.h>
#include <stdlib.h>

static const struct ir_term *apply(struct ir_elaboration_graph *owner, const struct ir_term *op,
	size_t count, const struct ir_term *const *arguments)
{ return ir_elaboration_apply(owner->datatype->source, op, count, arguments); }

static const struct ir_term *key(struct ir_graph *graph)
{
	const struct ir_object *binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
	return binder ? ir_reference(graph, binder) : NULL;
}

static const struct ir_term *number(struct ir_elaboration_graph *owner, uint64_t value)
{
	struct ir_scalars scalars = {owner->datatype->pi->pi->language};
	return ir_u64(&scalars, value);
}

static const struct ir_term *arguments_concat(struct ir_datatypes *data,
	const struct ir_term *prefix, const struct ir_term *tail)
{
	prefix = ir_datatype_arguments_reverse(data, prefix, data->arguments_empty);
	while (prefix && tail && prefix != data->arguments_empty) {
		const struct ir_term *value;
		if (!ir_datatype_arguments_view(data, prefix, &value, &prefix)) return NULL;
		tail = ir_datatype_arguments_push(data, value, tail);
	}
	return prefix ? tail : NULL;
}

static const struct ir_term *fiber(struct ir_elaboration_graph *owner, const struct ir_term *family,
	const struct ir_term *function, const struct ir_term *arguments, const struct ir_term *runtime)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	const struct ir_term *forced = ir_cbpv_apply(cbpv, IR_CBPV_FORCE, 1, &function);
	const struct ir_term *call = forced ? ir_datatype_apply_arguments(data, forced, runtime) : NULL;
	const struct ir_term *value = call ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &call) : NULL;
	const struct ir_term *type = value ? ir_datatype_apply_arguments(data, family, arguments) : NULL;
	return type ? ir_application(data->language->graph, type, value) : NULL;
}

static const struct ir_term *captures(struct ir_elaboration_graph *owner, const struct ir_term *context,
	const struct ir_term *function, const struct ir_term *classifier,
	const struct ir_term *signature, const struct ir_term *rows)
{
	struct ir_verifier *verifier = owner->datatype->source->inferred->verifier;
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *list = NULL;
	struct ir_binding *fields = NULL;
	size_t count = 0, capacity = 0;
	unsigned char *selected = NULL;
	while (context != verifier->empty_context) {
		const struct ir_object *binder;
		const struct ir_term *type;
		if (!ir_context_view(verifier, context, &context, &type, &binder) ||
			!ir_reserve((void **)&fields, &capacity, count + 1, sizeof(*fields))) goto done;
		fields[count++] = (struct ir_binding){binder, type};
	}
	if (count) { selected = ir_calloc(count, 1); if (!selected) goto done; }
	if (ir_free_closure(4, (const struct ir_term *[]){function, classifier, signature, rows}, count, fields, selected) != 1) goto done;
	list = data->captures_empty; int present = 0;
	for (size_t i = 0; i < count; ++i) if (selected[i]) {
		const struct ir_term *value = ir_reference(verifier->language->graph, fields[i].binder);
		if (value == function) present = 1;
		list = value ? ir_datatype_captures_push(data, value, list) : NULL;
		if (!list) goto done;
	}
	if (!present) list = ir_datatype_captures_push(data, function, list);
done:
	free(fields); free(selected); return list;
}

static int node_view(struct ir_elaboration_graph *owner, const struct ir_term *term, const struct ir_term **a)
{
	const struct ir_term *head;
	return ir_spine(term, 3, &head, a) && head == owner->node;
}

int ir_elaboration_graph_plan_complete(const struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *a[4];
	return ir_spine(term, 4, &head, a) && head == owner->plan && a[2]->kind == IR_LAMBDA;
}

static const struct ir_term *row_label(struct ir_elaboration_graph *owner, const struct ir_term *counter,
	int opaque, const struct ir_term **next)
{
	uint64_t ordinal;
	*next = NULL;
	if (!ir_u64_view(counter, &ordinal) || ordinal == UINT64_MAX) return NULL;
	char name[96];
	int length = opaque ? snprintf(name, sizeof(name), "constructor_label_v1_call") :
		snprintf(name, sizeof(name), "constructor_label_v1_case%llu", (unsigned long long)ordinal);
	*next = number(owner, ordinal + 1);
	return *next && length > 0 && (size_t)length < sizeof(name) ?
		ir_language_resolve(owner->datatype->rules->data->language, name, (size_t)length) : NULL;
}

static const struct ir_term *leaf(struct ir_elaboration_graph *owner, const struct ir_term *type,
	const struct ir_term *arguments, const struct ir_term *self, const struct ir_term *value,
	const struct ir_term *counter, int opaque)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct graph_scope scope = {0};
	const struct ir_term *result = NULL;
	if (ir_elaboration_graph_scope_view(owner, type, &scope) != 1 || !self || self->kind != IR_REFERENCE || self->as.reference->kind != IR_BINDER) goto done;
	const struct ir_term *next, *label = row_label(owner, counter, opaque, &next);
	const struct ir_term *row = ir_datatype_apply_arguments(data, self, arguments);
	row = row ? ir_application(data->language->graph, row, value) : NULL;
	row = row ? ir_pi_parameters(pi, 0, scope.count, scope.parameters, row) : NULL;
	row = row && label ? ir_datatype_schema(data, label, self->as.reference, row) : NULL;
	const struct ir_term *member = label ? apply(owner, data->member, 2, (const struct ir_term *[]){self, label}) : NULL;
	const struct ir_term *witness = member ? ir_elaboration_graph_apply_parameters(data->language->graph, member, scope.count, scope.parameters) : NULL;
	witness = witness ? ir_pi_parameters(pi, 1, scope.count, scope.parameters, witness) : NULL;
	result = row && witness && next ? apply(owner, owner->node, 3, (const struct ir_term *[]){row, witness, next}) : NULL;
done:
	free(scope.parameters); return result;
}

static const struct ir_term *call_leaf(struct ir_elaboration_graph *owner, const struct ir_term *const *a)
{
	const struct ir_term *next, *label = row_label(owner, a[6], 0, &next);
	return label && next ? ir_elaboration_graph_expression(owner,
		&(struct ir_graph_expression_input){.type = a[0], .arguments = a[1], .self = a[2],
			.body = a[4], .registry = a[7], .label = label, .next = next, .counter = a[6]}) : NULL;
}

/* Align only classifier domains here. Implementation Lambdas are consumed by
 * explicit staged Core beta below, preserving call boundaries in their bodies. */
static const struct ir_term *begin(struct ir_elaboration_graph *owner,
	const struct ir_term *origin, const struct ir_term *descriptor,
	const struct ir_term *projected, const struct ir_term *registry, const struct ir_term *probe)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_graph *graph = pi->language->graph;
	struct ir_sequent function;
	const struct ir_term *type, *body = NULL, *result = NULL;
	if (!ir_declaration_view(origin) || !ir_elaboration_graph_function_view(owner, descriptor, &function, &type)) return NULL;
	int transparent = origin != owner->opaque_origin && ir_cbpv_view(cbpv, IR_CBPV_THUNK, projected, &body);
	if (!transparent && origin != owner->opaque_origin &&
		(function.subject->kind != IR_REFERENCE || function.subject->as.reference->kind != IR_BINDER)) return NULL;
	struct ir_pi_parameter *parameters = NULL;
	struct ir_binding *formals = NULL;
	size_t count = 0, capacity = 0, formal_capacity = 0;
	const struct ir_term *domain, *tail, *returns[3];
	const struct ir_object *formal;
	while (ir_pi_view(pi, type, &domain, &formal, &tail)) {
		domain = ir_substitute(graph, domain, count, formals);
		const struct ir_term *input = key(graph);
		if (!domain || !input || !ir_reserve((void **)&parameters, &capacity, count + 1, sizeof(*parameters)) ||
			!ir_reserve((void **)&formals, &formal_capacity, count + 1, sizeof(*formals))) goto done;
		parameters[count] = (struct ir_pi_parameter){domain, input->as.reference};
		formals[count++] = (struct ir_binding){formal, input}; type = tail;
	}
	if (!count || !ir_cbpv_total_f(cbpv, type, returns)) goto done;
	type = ir_substitute(graph, type, count, formals);
	type = type ? ir_pi_parameters(pi, 0, count, parameters, type) : NULL;
	const struct ir_term *arguments = data->arguments_empty;
	for (size_t i = count; arguments && i; --i) arguments = ir_datatype_arguments_push(data, formals[i - 1].value, arguments);
	const struct ir_term *self = key(graph), *counter = number(owner, 0), *node = NULL;
	if (!type || !arguments || !self || !counter) goto done;
	if (transparent) {
		const struct ir_term *record = apply(owner, owner->code, 3, (const struct ir_term *[]){origin, projected, probe});
		registry = record ? ir_datatype_arguments_push(data, record, registry) : NULL;
		if (!registry) goto done;
		const struct ir_term *recursive = apply(owner, owner->recursive_callee, 3,
			(const struct ir_term *[]){origin, descriptor, self});
		registry = recursive ? ir_datatype_arguments_push(data, recursive, registry) : NULL;
		if (!registry) goto done;
	}
	if (transparent) node = apply(owner, owner->scan, 9,
		(const struct ir_term *[]){type, arguments, self, function.subject, apply(owner, owner->code, 1, &body), arguments, counter, registry, arguments});
	else {
		const struct ir_term *call = ir_datatype_apply_arguments(data, function.subject, arguments);
		const struct ir_term *value = call ? ir_cbpv_apply(cbpv, IR_CBPV_EXTRACT, 1, &call) : NULL;
		node = value ? leaf(owner, type, arguments, self, value, counter, 1) : NULL;
	}
	result = node ? apply(owner, owner->built, 4, (const struct ir_term *[]){type, self, node, registry}) : NULL;
done:
	free(parameters); free(formals); return result;
}

struct graph_projection {
	struct ir_elaboration_graph *owner;
	struct ir_table bindings, selected;
	const struct ir_term *entries, *observations;
};

static int index_binding(void *state, const struct ir_term *key_, const struct ir_term *descriptor)
{
	(void)key_;
	struct graph_projection *p = state;
	return ir_table_put(&p->bindings, descriptor, NULL, 0, descriptor) ? 0 : -1;
}

static int binding_descriptor(struct ir_elaboration_graph *owner, const struct ir_term *descriptor,
	struct ir_table *bindings, const struct ir_term **selected)
{
	struct ir_elaboration *source = owner->datatype->source;
	const struct ir_term *origin, *operation, *head, *a[2];
	for (;;) {
		if (ir_inferred_binding_view(source->inferred, descriptor, &origin, NULL)) { *selected = descriptor; return 1; }
		struct ir_entry *entry = ir_table_find(bindings, descriptor, NULL, 0);
		if (entry && entry->first) return -1;
		int status = ir_inferred_derivation_view(source->inferred, descriptor, &operation);
		if (status < 0) return -2;
		if (!status) return 0;
		if (ir_spine(operation, 1, &head, a) && head == source->conversion->proof_normalize) operation = a[0];
		if (ir_spine(operation, 2, &head, a) && (head == source->inferred->verifier->proof_weaken || head == source->conversion->proof_convert))
			descriptor = a[0];
		else return 0;
	}
}

static int select_callee(void *state, const struct ir_term *descriptor, const struct ir_term **result)
{
	struct graph_projection *p = state;
	struct ir_elaboration_graph *owner = p->owner;
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *named, *type;
	int selected = binding_descriptor(owner, descriptor, &p->bindings, &named);
	if (selected <= 0) return selected;
	struct ir_entry *entry = ir_table_find(&p->bindings, named, NULL, 0);
	struct ir_sequent function;
	if (!entry || !entry->first || !ir_inferred_view(owner->datatype->source->inferred, named, NULL, &function) ||
		(function.kind != IR_COMPUTATION && !ir_elaboration_graph_function_view(owner, named, &function, &type)) ||
		function.context != owner->datatype->source->inferred->verifier->empty_context) return -1;
	entry = ir_table_find(&p->selected, named, NULL, 0);
	const struct ir_term *identity = entry && entry->first ? entry->value : key(data->language->graph);
	if (!identity) return -2;
	if (!entry || !entry->first) {
		const struct ir_term *record = apply(owner, owner->callee, 2, (const struct ir_term *[]){identity, named});
		p->entries = record ? ir_datatype_arguments_push(data, record, p->entries) : NULL;
		if (!p->entries || !ir_table_put(&p->selected, named, NULL, 0, identity)) return -2;
	}
	const struct ir_term *marker = apply(owner, owner->named_call, 1, &identity);
	*result = marker && function.kind == IR_VALUE ? ir_cbpv_apply(owner->datatype->cbpv->cbpv, IR_CBPV_THUNK, 1, &marker) : marker;
	return *result ? 1 : -2;
}

static int observe_code(void *state, const struct ir_term *descriptor, const struct ir_term *operation,
	size_t count, const struct ir_sequent *premises, const struct ir_term *code, const struct ir_term **observation)
{
	struct graph_projection *p = state;
	const struct ir_term *record = NULL;
	int status = ir_elaboration_graph_observe(p->owner, descriptor, operation, count, premises, code, observation, &record);
	if (record) {
		p->observations = ir_datatype_arguments_push(p->owner->datatype->rules->data, record, p->observations);
		if (!p->observations) return -2;
	}
	return status;
}

const struct ir_term *ir_elaboration_graph_plan_request(struct ir_elaboration_graph *owner,
	const struct ir_term *context, const struct ir_term *environment,
	const struct ir_term *origin, const struct ir_term *descriptor)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct graph_projection projection = {.owner = owner, .entries = data->arguments_empty, .observations = data->arguments_empty};
	const struct ir_term *code = NULL, *probe = NULL, *unused, *result = NULL;
	if (ir_elaboration_find(owner->datatype->source, environment, index_binding, &projection, &unused) != 0 ||
		ir_elaboration_code_pair(owner->datatype->source, descriptor, select_callee, &projection,
			observe_code, &projection, &code, &probe) != 1) goto done;
	result = apply(owner, owner->prepare, 8, (const struct ir_term *[]){context, environment, origin,
		descriptor, code, projection.entries, projection.observations, probe});
done:
	free(projection.bindings.entries); free(projection.selected.entries); return result;
}

const struct ir_term *ir_elaboration_graph_plan_environment(struct ir_elaboration_graph *owner,
	const struct ir_term *environment, const struct ir_term *plan)
{
	const struct ir_term *head, *fields[5];
	if (!ir_spine(plan, 4, &head, fields) || head != owner->plan) return NULL;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_elaboration *source = owner->datatype->source;
	const struct ir_term *list = fields[3], *record;
	while (list != data->arguments_empty) {
		if (!ir_datatype_arguments_view(data, list, &record, &list)) return NULL;
		if ((ir_spine(record, 3, &head, fields) && head == owner->recursive_callee) ||
			(ir_spine(record, 2, &head, fields) && (head == owner->hypothesis || head == owner->code)) ||
			(ir_spine(record, 3, &head, fields) && (head == owner->code || head == owner->observed))) continue;
		if (!ir_elaboration_graph_callee_view(owner, record, fields)) return NULL;
		for (size_t i = 1; i < 4; ++i) {
			struct ir_sequent sequent;
			if (!ir_inferred_view(source->inferred, fields[i], NULL, &sequent)) return NULL;
			environment = ir_elaboration_binding(source, environment, sequent.subject, fields[i]);
			if (!environment) return NULL;
		}
	}
	return environment;
}

/* A row rope keeps joins constant-sized. Materialize it once for formation,
 * rather than repeatedly copying all preceding branches into a flat list. */
static const struct ir_term *rows(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term **stack = NULL, **ordered = NULL;
	size_t count = 0, capacity = 0, amount = 0, ordered_capacity = 0;
	const struct ir_term *result = NULL;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = term;
	while (count) {
		term = stack[--count];
		if (term == data->schemas_empty) continue;
		const struct ir_term *head, *a[2];
		if (ir_spine(term, 2, &head, a) && head == owner->rows) {
			if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
			stack[count++] = a[1]; stack[count++] = a[0];
		} else {
			if (!ir_datatype_schema_view(data, term, NULL, NULL, NULL) ||
				!ir_reserve((void **)&ordered, &ordered_capacity, amount + 1, sizeof(*ordered))) goto done;
			ordered[amount++] = term;
		}
	}
	result = data->schemas_empty;
	for (size_t i = amount; result && i; --i) result = ir_datatype_schemas_push(data, ordered[i - 1], result);
done:
	free(stack); free(ordered); return result;
}

const struct ir_term *ir_elaboration_graph_declaration(struct ir_elaboration_graph *owner,
	const struct ir_term *context, const struct ir_term *origin,
	const struct ir_term *descriptor, const struct ir_term *term)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_sequent function, ambient;
	struct graph_scope scope = {0};
	const struct ir_term *head, *a[4], *type, *result = NULL;
	if (!ir_spine(term, 4, &head, a) || head != owner->plan ||
		!ir_elaboration_graph_function_view(owner, descriptor, &function, &type) || ir_elaboration_graph_scope_view(owner, a[0], &scope) != 1 ||
		!ir_inferred_view(owner->datatype->source->inferred, context, NULL, &ambient) || ambient.kind != IR_CONTEXT) goto done;
	const struct ir_term *output = key(pi->language->graph), *list = rows(owner, a[1]);
	const struct ir_term *signature = output ? ir_pi_type(pi, scope.output, output->as.reference, data->indices_empty) : NULL;
	signature = signature ? ir_pi_parameters(pi, 0, scope.count, scope.parameters, signature) : NULL;
	const struct ir_term *capture = signature && list ? captures(owner, ambient.subject,
		function.subject, function.classifier, signature, list) : NULL;
	result = capture ? apply(owner, data->declaration, 4, (const struct ir_term *[]){origin, capture, signature, list}) : NULL;
done:
	free(scope.parameters); return result;
}

int ir_elaboration_graph_witness(struct ir_elaboration_graph *owner, const struct ir_term *descriptor,
	const struct ir_term *term, const struct ir_term *family, const struct ir_term **witness, const struct ir_term **type)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct graph_scope scope = {0};
	struct ir_sequent function;
	const struct ir_term *head, *a[4], *classifier;
	int result = 0;
	if (!ir_spine(term, 4, &head, a) || head != owner->plan || a[2]->kind != IR_LAMBDA ||
		!ir_elaboration_graph_function_view(owner, descriptor, &function, &classifier) || ir_elaboration_graph_scope_view(owner, a[0], &scope) != 1) goto done;
	*witness = ir_substitute(data->language->graph, a[2]->as.lambda.body, 1, &(struct ir_binding){a[2]->as.lambda.binder, family});
	const struct ir_term *arguments = data->arguments_empty;
	for (size_t i = scope.count; arguments && i; --i) {
		const struct ir_term *value = ir_reference(data->language->graph, scope.parameters[i - 1].binder);
		arguments = value ? ir_datatype_arguments_push(data, value, arguments) : NULL;
	}
	*type = arguments ? fiber(owner, family, function.subject, arguments, arguments) : NULL;
	*type = *type ? ir_pi_parameters(pi, 0, scope.count, scope.parameters, *type) : NULL;
	result = *witness && *type;
done:
	free(scope.parameters); return result;
}

struct graph_split {
	struct graph_scope scope;
	size_t selected, prefix, index_count, capacity, actual_count;
	size_t *indices;
	const struct ir_term *pattern;
};

static void split_destroy(struct graph_split *split)
{
	free(split->scope.parameters); free(split->indices);
}

static int split_target(const struct graph_split *split, size_t position)
{
	if (position == split->selected) return 1;
	for (size_t i = 0; i < split->index_count; ++i) if (split->indices[i] == position) return 1;
	return 0;
}

/* Index patterns designate earlier scoped variables as holes. The common
 * matcher proposes constructor substitutions; native admission remains
 * responsible for every generated schema and witness. */
static int split_view(struct ir_elaboration_graph *owner, const struct ir_term *type,
	const struct ir_term *selection, const struct ir_term *family, struct graph_split *split)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	uint64_t selected;
	if (!ir_u64_view(selection, &selected) || ir_elaboration_graph_scope_view(owner, type, &split->scope) != 1 || selected >= split->scope.count) return 0;
	split->selected = split->prefix = (size_t)selected;
	const struct ir_term *found, *indices;
	if (!ir_datatype_type_view(data, split->scope.parameters[selected].domain, &found, &indices) ||
		(found != family && ir_alpha_equal(found, family) != 1)) return 0;
	split->pattern = indices;
	while (indices != data->indices_empty) {
		const struct ir_term *index;
		if (!ir_datatype_arguments_view(data, indices, &index, &indices)) return 0;
		++split->actual_count;
	}
	struct ir_binding *keys = selected ? ir_calloc(selected, sizeof(*keys)) : NULL;
	unsigned char *used = selected ? ir_calloc(selected, 1) : NULL;
	int status = -1;
	if (selected && (!keys || !used)) goto done;
	for (size_t i = 0; i < selected; ++i) keys[i].binder = split->scope.parameters[i].binder;
	if (ir_free_closure(1, &split->pattern, selected, keys, used) != 1) goto done;
	for (size_t i = 0; i < selected; ++i) if (used[i]) {
		if (!ir_reserve((void **)&split->indices, &split->capacity, split->index_count + 1, sizeof(*split->indices))) goto done;
		split->indices[split->index_count++] = i;
		if (i < split->prefix) split->prefix = i;
	}
	status = 1;
done:
	free(keys); free(used); return status;
}

static int split_bindings(struct ir_elaboration_graph *owner, const struct graph_split *split,
	const struct ir_term *indices, struct ir_binding *bindings)
{
	const struct ir_object **holes = split->index_count ? ir_malloc(split->index_count * sizeof(*holes)) : NULL;
	if (split->index_count && !holes) return -1;
	for (size_t i = 0; i < split->index_count; ++i) {
		holes[i] = split->scope.parameters[split->indices[i]].binder;
		bindings[i] = (struct ir_binding){holes[i], NULL};
	}
	int status = ir_pattern_match(owner->datatype->pi->pi->language->graph,
		split->pattern, indices, split->index_count, holes, bindings);
	for (size_t i = 0; status == 1 && i < split->index_count; ++i) if (!bindings[i].value) status = 0;
	free(holes); return status;
}

static int split_disjoint(struct ir_datatypes *data, const struct ir_term *left, const struct ir_term *right)
{
	while (left != data->indices_empty && right != data->indices_empty) {
		const struct ir_term *l, *r;
		if (!ir_datatype_arguments_view(data, left, &l, &left) || !ir_datatype_arguments_view(data, right, &r, &right)) return -1;
		int disjoint = ir_datatype_constructor_disjoint(data, l, r);
		if (disjoint) return disjoint;
	}
	return 0;
}

static const struct ir_term *split_motive(struct ir_elaboration_graph *owner, const struct ir_term *const *a)
{
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	struct ir_graph *graph = pi->language->graph;
	struct graph_split split = {0};
	struct graph_scope hypotheses = {0};
	struct ir_binding *bindings = NULL;
	struct ir_pi_parameter *parameters = NULL;
	const struct ir_term **formals = NULL;
	const struct ir_term *result = NULL;
	if (split_view(owner, a[0], a[5], a[4], &split) != 1 ||
		!ir_elaboration_graph_hypotheses(owner, a[11], &hypotheses)) goto done;
	struct graph_scope *scope = &split.scope;
	bindings = ir_malloc((split.index_count + 1) * sizeof(*bindings));
	formals = ir_malloc((split.actual_count + 1) * sizeof(*formals));
	if (hypotheses.count > SIZE_MAX - scope->count || scope->count + hypotheses.count > SIZE_MAX / sizeof(*parameters)) goto done;
	parameters = ir_malloc((scope->count + hypotheses.count) * sizeof(*parameters));
	if (!bindings || !parameters || !formals) goto done;
	for (size_t i = 0; i <= split.index_count; ++i) {
		size_t position = i < split.index_count ? split.indices[i] : split.selected;
		const struct ir_term *value = ir_reference(graph, scope->parameters[position].binder);
		if (!value) goto done;
		bindings[i] = (struct ir_binding){scope->parameters[position].binder, value};
	}
	const struct ir_term *indices = split.pattern;
	for (size_t i = 0; i <= split.actual_count; ++i) {
		const struct ir_term *actual = NULL;
		if (i < split.actual_count && !ir_datatype_arguments_view(owner->datatype->rules->data, indices, &actual, &indices)) goto done;
		formals[i] = key(graph);
		if (!formals[i]) goto done;
		if (i == split.actual_count) bindings[split.index_count].value = formals[i];
		else for (size_t j = 0; j < split.index_count; ++j)
			if (ir_reference_is(actual, bindings[j].binder)) bindings[j].value = formals[i];
	}
	size_t count = 0;
	for (size_t i = split.prefix; i < scope->count; ++i) if (!split_target(&split, i)) {
		const struct ir_term *domain = ir_substitute(graph, scope->parameters[i].domain, split.index_count + 1, bindings);
		if (!domain) goto done;
		parameters[count++] = (struct ir_pi_parameter){domain, scope->parameters[i].binder};
	}
	for (size_t i = 0; i < hypotheses.count; ++i) {
		const struct ir_term *domain = ir_substitute(graph, hypotheses.parameters[i].domain, split.index_count + 1, bindings);
		if (!domain) goto done;
		parameters[count++] = (struct ir_pi_parameter){domain, hypotheses.parameters[i].binder};
	}
	const struct ir_term *type = fiber(owner, a[2], a[3], a[1], a[12]);
	type = type ? ir_substitute(graph, type, split.index_count + 1, bindings) : NULL;
	type = type ? ir_cbpv_apply(cbpv, IR_CBPV_F, 3, (const struct ir_term *[]){cbpv->total, cbpv->empty_effects, type}) : NULL;
	type = type ? ir_pi_parameters(pi, 0, count, parameters, type) : NULL;
	for (size_t i = split.actual_count + 1; type && i; --i) type = ir_lambda(graph, formals[i - 1]->as.reference, type);
	result = type;
done:
	free(bindings); free(formals); free(parameters); free(hypotheses.parameters); split_destroy(&split); return result;
}

/* Constructor fields replace the index/discriminant group. Every remaining
 * dependent domain and original argument uses the same native Core mapping. */
static const struct ir_term *child(struct ir_elaboration_graph *owner, const struct ir_term *const *a, int *skip)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_graph *graph = pi->language->graph;
	struct ir_datatype_compute *compute = owner->datatype->induction->rules->compute;
	struct graph_split split = {0};
	struct graph_scope hypotheses = {0};
	struct ir_datatype_branch_description description = {0};
	const struct ir_term *result = NULL, *head, *entry[2], *row[2];
	struct ir_pi_parameter *parameters = NULL, *remaining = NULL;
	struct ir_binding *bindings = NULL, *recursive_bindings = NULL;
	unsigned char *used_ih = NULL;
	*skip = 0;
	if (!ir_elaboration_graph_hypotheses(owner, a[11], &hypotheses) ||
		split_view(owner, a[0], a[5], a[4], &split) != 1 ||
		!ir_spine(a[6], 2, &head, entry) || head != data->branches_push ||
		!ir_datatype_branch_view(data, entry[0], &row[0], &row[1]) ||
		ir_datatype_describe_branch(compute, a[4], row[0], a[15], 0, &description) != 1) goto done;
	struct graph_scope *scope = &split.scope;
	bindings = ir_malloc((split.index_count + 1) * sizeof(*bindings));
	if (!bindings) goto done;
	int matched = split_bindings(owner, &split, description.result_indices, bindings);
	if (matched != 1) {
		if (!matched && split_disjoint(data, split.pattern, description.result_indices) == 1) *skip = 1;
		goto done;
	}
	used_ih = description.count ? ir_calloc(description.count, 1) : NULL;
	if (description.count && !used_ih) goto done;
	const struct ir_term *source_body = ir_elaboration_graph_branch_code(owner, &description, row[1], used_ih);
	if (!source_body) goto done;
	if (description.count > SIZE_MAX - scope->count) goto done;
	size_t amount = scope->count - split.index_count - 1 + description.count;
	if (amount > SIZE_MAX / sizeof(*parameters)) goto done;
	parameters = amount ? ir_malloc(amount * sizeof(*parameters)) : NULL;
	if (amount && !parameters) goto done;
	remaining = scope->count ? ir_malloc(scope->count * sizeof(*remaining)) : NULL;
	recursive_bindings = ir_malloc((split.index_count + 1) * sizeof(*recursive_bindings));
	if ((scope->count && !remaining) || !recursive_bindings) goto done;
	size_t remaining_count = 0;
	for (size_t i = split.prefix; i < scope->count; ++i) if (!split_target(&split, i)) remaining[remaining_count++] = scope->parameters[i];
	const struct ir_term *fields = data->arguments_empty;
	for (size_t i = description.count; fields && i; --i) fields = ir_datatype_arguments_push(data, description.fields[i - 1].value, fields);
	const struct ir_term *constructor = fields ? ir_datatype_value(data, a[4], row[0], fields) : NULL;
	if (!constructor) goto done;
	bindings[split.index_count] = (struct ir_binding){scope->parameters[split.selected].binder, constructor};
	size_t count = 0;
	for (size_t i = 0; i < split.prefix; ++i) parameters[count++] = scope->parameters[i];
	for (size_t i = 0; i < description.count; ++i)
		parameters[count++] = (struct ir_pi_parameter){description.fields[i].domain, description.fields[i].binder};
	for (size_t i = split.prefix; i < scope->count; ++i) if (!split_target(&split, i)) {
		const struct ir_term *domain = ir_substitute(graph, scope->parameters[i].domain, split.index_count + 1, bindings);
		if (!domain) goto done;
		parameters[count++] = (struct ir_pi_parameter){domain, scope->parameters[i].binder};
	}
	const struct ir_term *type = ir_substitute(graph, scope->result, split.index_count + 1, bindings);
	type = type ? ir_pi_parameters(pi, 0, count, parameters, type) : NULL;
	const struct ir_term *arguments = ir_substitute(graph, a[1], split.index_count + 1, bindings);
	const struct ir_term *body = ir_substitute(graph, source_body, split.index_count + 1, bindings);
	if (a[13] != data->arguments_empty) {
		const struct ir_term *context = ir_substitute(graph, a[13], split.index_count + 1, bindings);
		body = body && context ? apply(owner, owner->resume_context, 2, (const struct ir_term *[]){context, body}) : NULL;
	}
	const struct ir_term *runtime = ir_substitute(graph, a[12], split.index_count + 1, bindings);
	const struct ir_term *pending = ir_substitute(graph, a[7], split.index_count + 1, bindings);
	const struct ir_term *source_motive = ir_substitute(graph, a[14], split.index_count + 1, bindings);
	const struct ir_term *registry = ir_elaboration_graph_refine_hypotheses(owner, a[11], split.index_count + 1, bindings);
	if (!registry) goto done;
	for (size_t i = description.count; i; --i) if (description.fields[i - 1].ih_domain) {
		const struct ir_datatype_branch_field *field = &description.fields[i - 1];
		const struct ir_term *value = ir_reference(graph, field->ih_binder);
		const struct ir_term *record = value ? apply(owner, owner->hypothesis, 2,
			(const struct ir_term *[]){value, field->ih_domain}) : NULL;
		registry = record ? ir_datatype_arguments_push(data, record, registry) : NULL;
		if (!registry) goto done;
	}
	int recursive = 0;
	for (size_t i = description.count; pending && i; --i) {
		const struct ir_datatype_branch_field *field = &description.fields[i - 1];
		if (field->ih_domain) recursive = 1;
		if (field->ih_domain && used_ih[i - 1]) {
			if (split_bindings(owner, &split, field->position.indices, recursive_bindings) != 1) goto done;
			recursive_bindings[split.index_count] = (struct ir_binding){scope->parameters[split.selected].binder, field->position.value};
			const struct ir_term *value = source_motive ? ir_elaboration_graph_recursive_value(owner,
				&(struct ir_graph_recursive_input){.field = field, .motive = source_motive, .arguments = a[1],
					.pending = a[7], .registry = a[11], .bindings = recursive_bindings, .binding_count = split.index_count + 1,
					.remaining = remaining, .remaining_count = remaining_count,
					.witnesses = hypotheses.parameters, .witness_count = hypotheses.count}) : NULL;
			pending = value ? ir_datatype_arguments_push(data, value, pending) : NULL;
		}
		pending = pending ? ir_datatype_arguments_push(data, field->value, pending) : NULL;
	}
	if ((recursive || hypotheses.count) && a[13] == data->arguments_empty) {
		const struct ir_term *identity = key(graph);
		identity = identity ? ir_lambda(graph, identity->as.reference, identity) : NULL;
		body = body && identity ? apply(owner, owner->resume_context, 2, (const struct ir_term *[]){identity, body}) : NULL;
	}
	result = type && arguments && body && pending && runtime ? apply(owner, owner->scan, 9,
		(const struct ir_term *[]){type, arguments, a[2], a[3], body, pending, a[8], registry, runtime}) : NULL;
	if (result && (recursive || hypotheses.count)) {
		const struct ir_term *template = description.result;
		for (size_t i = description.count; template && i; --i) {
			const struct ir_datatype_branch_field *field = &description.fields[i - 1];
			if (field->ih_domain) template = ir_pi_type(pi, field->ih_domain, field->ih_binder, template);
			template = template ? ir_pi_type(pi, field->domain, field->binder, template) : NULL;
		}
		template = template ? ir_pi_parameters(pi, 0, split.prefix, parameters, template) : NULL;
		const struct ir_term *values = data->arguments_empty;
		for (size_t i = count; values && i; --i) {
			const struct ir_term *value = ir_reference(graph, parameters[i - 1].binder);
			values = value ? ir_datatype_arguments_push(data, value, values) : NULL;
		}
		result = template && values ? apply(owner, owner->recursive_bind, 3,
			(const struct ir_term *[]){template, values, result}) : NULL;
	}

done:
	free(parameters); free(bindings); free(recursive_bindings); free(remaining); free(used_ih); free(hypotheses.parameters);
	split_destroy(&split); ir_datatype_branch_description_destroy(&description); return result;
}

static const struct ir_term *split_witness(struct ir_elaboration_graph *owner, const struct ir_term *const *a)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_graph *graph = pi->language->graph;
	struct graph_split split = {0};
	struct graph_scope hypotheses = {0};
	const struct ir_term *result = NULL;
	if (split_view(owner, a[0], a[5], a[4], &split) != 1 ||
		!ir_elaboration_graph_hypotheses(owner, a[11], &hypotheses)) goto done;
	struct graph_scope *scope = &split.scope;
	const struct ir_term *branches = ir_datatype_branches_reverse(data, a[10]);
	const struct ir_term *value = ir_reference(graph, scope->parameters[split.selected].binder);
	const struct ir_term *body = branches && value ? ir_datatype_match(data, value, a[15], branches) : NULL;
	for (size_t i = split.prefix; body && i < scope->count; ++i) if (!split_target(&split, i)) {
		value = ir_reference(graph, scope->parameters[i].binder);
		body = value ? ir_application(graph, body, value) : NULL;
	}
	body = body ? ir_elaboration_graph_apply_parameters(graph, body, hypotheses.count, hypotheses.parameters) : NULL;
	body = body ? ir_pi_parameters(pi, 1, scope->count, scope->parameters, body) : NULL;
	result = body ? apply(owner, owner->node, 3, (const struct ir_term *[]){a[9], body, a[8]}) : NULL;
done:
	free(hypotheses.parameters); split_destroy(&split); return result;
}

/* The shared match pipeline accepts paired source field/IH binders. Apply a
 * typed branch through its existing telescope, then quote those pairs. Core
 * computation, rather than a host beta interpreter, exposes the branch body. */
static const struct ir_term *source_branch(struct ir_elaboration_graph *owner,
	const struct ir_term *family, const struct ir_term *label, const struct ir_term *motive,
	const struct ir_term *callee)
{
	struct ir_datatype_branch_description description = {0};
	struct ir_datatype_compute *compute = owner->datatype->induction->rules->compute;
	struct ir_graph *graph = owner->datatype->pi->pi->language->graph;
	const struct ir_term *body = NULL;
	if (ir_datatype_describe_branch(compute, family, label, motive, 0, &description) != 1) goto done;
	body = callee;
	for (size_t i = 0; body && i < description.count; ++i) {
		struct ir_datatype_branch_field *field = &description.fields[i];
		body = ir_application(graph, body, field->value);
		if (!field->ih_binder) field->ih_binder = ir_object_create(graph, IR_BINDER, NULL, NULL);
		if (!field->ih_binder) { body = NULL; break; }
		if (body && field->ih_domain) {
			const struct ir_term *ih = ir_reference(graph, field->ih_binder);
			body = ih ? ir_application(graph, body, ih) : NULL;
		}
	}
	for (size_t i = description.count; body && i; --i) {
		body = ir_lambda(graph, description.fields[i - 1].ih_binder, body);
		body = body ? ir_lambda(graph, description.fields[i - 1].binder, body) : NULL;
	}
done:
	ir_datatype_branch_description_destroy(&description); return body;
}

int ir_elaboration_graph_plan_reduce(struct ir_elaboration_graph *owner, struct ir_graph *graph,
	const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_pi *pi = owner->datatype->pi->pi;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	const struct ir_term *head, *a[16], *parts[3];
	int recursion = ir_elaboration_graph_recursion_reduce(owner, graph, term, out);
	if (recursion) return recursion;
	if (ir_spine(term, 2, &head, a) && (head == owner->case_context || head == owner->resume_context)) {
		const struct ir_term *body;
		if ((ir_spine(a[1], 1, &head, &body) && head == owner->code) ||
			ir_conversion_normal(owner->datatype->source->conversion, a[1], &body)) return 0;
		out->argument = 1; return 2;
	}
	if (ir_spine(term, 8, &head, a) && head == owner->prepare) {
		if (a[5] == data->arguments_empty) {
			const struct ir_term *code;
			if (!ir_conversion_normal(owner->datatype->source->conversion, a[4], &code)) {
				if (ir_spine(a[4], 1, &head, NULL) && head == owner->datatype->source->conversion->normalize) {
					out->argument = 4; return 2;
				}
				a[4] = ir_conversion_request(owner->datatype->source->conversion, a[4]);
				out->term = a[4] ? apply(owner, owner->prepare, 8, a) : NULL;
				return out->term ? 1 : -2;
			}
			const struct ir_term *probe = ir_elaboration_graph_probe_resolve(owner, a[7], a[6]);
			out->term = probe ? begin(owner, a[2], a[3], code, a[6], probe) : NULL;
			return out->term ? 1 : -1;
		}
		const struct ir_term *record, *remaining, *fields[2], *origin;
		if (!ir_datatype_arguments_view(data, a[5], &record, &remaining) ||
			!ir_spine(record, 2, &head, fields) || head != owner->callee ||
			!ir_inferred_binding_view(owner->datatype->source->inferred, fields[1], &origin, NULL)) return -1;
		const struct ir_term *callable = apply(owner, owner->datatype->source->as_value, 1, &fields[1]);
		const struct ir_term *request = callable ? apply(owner, owner->ready, 4,
			(const struct ir_term *[]){a[0], a[1], origin, callable}) : NULL;
		out->term = request ? apply(owner, owner->helper, 2, (const struct ir_term *[]){term, request}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, a) && head == owner->helper) {
		const struct ir_term *function, *schema, *witness;
		if (!ir_elaboration_graph_view(owner, a[1], &function, &schema, &witness)) { out->argument = 1; return 2; }
		const struct ir_term *state[8], *record, *fields[2];
		if (!ir_spine(a[0], 8, &head, state) || head != owner->prepare ||
			!ir_datatype_arguments_view(data, state[5], &record, &state[5]) ||
			!ir_spine(record, 2, &head, fields) || head != owner->callee) return -1;
		record = apply(owner, owner->callee, 5, (const struct ir_term *[]){fields[0], function, schema, witness, ir_elaboration_graph_registry(owner, a[1])});
		state[6] = record ? ir_datatype_arguments_push(data, record, state[6]) : NULL;
		out->term = state[6] ? apply(owner, owner->prepare, 8, state) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 4, &head, a) && head == owner->built) {
		if (!node_view(owner, a[2], parts)) { out->argument = 2; return 2; }
		const struct ir_term *witness = a[1]->kind == IR_REFERENCE && a[1]->as.reference->kind == IR_BINDER ?
			ir_lambda(graph, a[1]->as.reference, parts[1]) : NULL;
		out->term = witness ? apply(owner, owner->plan, 4, (const struct ir_term *[]){a[0], parts[0], witness, a[3]}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, a) && head == owner->trace_join) {
		if (!node_view(owner, a[1], parts)) { out->argument = 1; return 2; }
		/* Only witness code is substituted; scope/registry metadata stays
		 * outside beta. This fills the actual prefix observations. */
		const struct ir_term *witness = a[0]->kind == IR_LAMBDA ?
			ir_substitute(graph, a[0]->as.lambda.body, 1, &(struct ir_binding){a[0]->as.lambda.binder, parts[1]}) : NULL;
		out->term = witness ? apply(owner, owner->node, 3,
			(const struct ir_term *[]){parts[0], witness, parts[2]}) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 9, &head, a) && head == owner->applied) {
		const struct ir_term *body = a[4], *context = NULL, *context_op = NULL, *saved[2];
		if (ir_spine(body, 2, &head, saved) && (head == owner->case_context || head == owner->resume_context)) {
			context_op = head; context = saved[0]; body = saved[1];
		}
		const struct ir_term *normalized;
		if ((!ir_spine(body, 1, &head, &normalized) || head != owner->code) &&
			!ir_conversion_normal(owner->datatype->source->conversion, body, &normalized)) { out->argument = 4; return 2; }
		/* Keep completed normalization distinct from code exposed by beta.
		 * Computed cases can then request common normalization exactly once. */
		a[4] = ir_conversion_normal(owner->datatype->source->conversion, body, NULL) ?
			body : apply(owner, owner->code, 1, &normalized);
		if (context) a[4] = a[4] ? apply(owner, context_op, 2, (const struct ir_term *[]){context, a[4]}) : NULL;
		out->term = a[4] ? apply(owner, owner->scan, 9, a) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 9, &head, a) && head == owner->scan) {
		const struct ir_term *body = a[4], *pending = a[5], *domain, *tail;
		const struct ir_term *context = NULL, *context_op = NULL, *saved[2];
		if (ir_spine(body, 2, &head, saved) && (head == owner->case_context || head == owner->resume_context)) {
			context_op = head; context = saved[0]; body = saved[1];
		}
		const struct ir_term *normalized, *record, *registry = a[7];
		int normalized_body = ir_conversion_normal(owner->datatype->source->conversion, body, NULL);
		int named_registry = 0;
		while (registry != data->arguments_empty) {
			if (!ir_datatype_arguments_view(data, registry, &record, &registry)) return -1;
			const struct ir_term *callee[5];
			if (ir_elaboration_graph_callee_view(owner, record, callee)) { named_registry = 1; break; }
		}
		if ((ir_spine(body, 1, &head, &normalized) && head == owner->code) ||
			ir_conversion_normal(owner->datatype->source->conversion, body, &normalized)) body = normalized;
		else if (named_registry) {
			const struct ir_term *normal = ir_conversion_request(owner->datatype->source->conversion, body);
			if (context) normal = normal ? apply(owner, context_op, 2, (const struct ir_term *[]){context, normal}) : NULL;
			a[4] = normal;
			out->term = normal ? apply(owner, owner->applied, 9, a) : NULL;
			return out->term ? 1 : -2;
		}
		a[4] = body;
		const struct ir_object *binder;
		if (pending != data->arguments_empty && (ir_typed_lambda_view(pi, body, &domain, &binder, &tail) ||
			(body->kind == IR_LAMBDA && (binder = body->as.lambda.binder, tail = body->as.lambda.body, 1)))) {
			const struct ir_term *argument;
			if (!ir_datatype_arguments_view(data, pending, &argument, &pending)) return -1;
			/* Beta only the executable code. Substituting an entire metadata
			 * tuple would independently freshen binders in its telescope and
			 * sever its descriptive links to the argument references. */
			const struct ir_term *next = apply(owner, owner->code, 1, &tail);
			next = next ? ir_lambda(graph, binder, next) : NULL;
			next = next ? ir_application(graph, next, argument) : NULL;
			if (context) next = next ? apply(owner, context_op, 2, (const struct ir_term *[]){context, next}) : NULL;
			out->term = next ? apply(owner, owner->applied, 9,
				(const struct ir_term *[]){a[0], a[1], a[2], a[3], next, pending, a[6], a[7], a[8]}) : NULL;
			return out->term ? 1 : -2;
		}
		if (pending == data->arguments_empty && context_op == owner->resume_context) {
			/* Branch fields are now consumed. Resume executable code only;
			 * its surrounding native witness motive still observes the full
			 * residual function, including the pending evaluation context. */
			const struct ir_term *resumed = ir_application(graph, context, body);
			a[4] = resumed ? ir_conversion_request(owner->datatype->source->conversion, resumed) : NULL;
			out->term = a[4] ? apply(owner, owner->applied, 9, a) : NULL;
			return out->term ? 1 : -2;
		}
		const struct ir_term *value = NULL, *family, *label;
		if (pending == data->arguments_empty) {
			if (!ir_cbpv_view(cbpv, IR_CBPV_RETURN, body, &value)) {
				value = ir_datatype_constructor_view(data, body, &family, &label) ?
					ir_datatype_value(data, family, label, data->arguments_empty) : NULL;
			}
			if (value) {
				out->term = call_leaf(owner, a);
				return out->term ? 1 : -1;
			}
		}
		const struct ir_term *call = body, *arguments[4], *extra = data->arguments_empty;
		const struct ir_term *operation = body;
		while (operation->kind == IR_APPLICATION) operation = operation->as.application.function;
		if (pending == data->arguments_empty && (operation == owner->named_call || operation == owner->recursive_call || operation == data->constructor || operation == cbpv->forms[IR_CBPV_BIND])) {
			out->term = call_leaf(owner, a);
			return out->term ? 1 : -1;
		}
		if (pending == data->arguments_empty && operation == cbpv->forms[IR_CBPV_FORCE]) {
			out->term = call_leaf(owner, a);
			return out->term ? 1 : -1;
		}
		while (!ir_spine(call, 4, &head, arguments)) {
			if (call->kind != IR_APPLICATION) return -1;
			extra = ir_datatype_arguments_push(data, call->as.application.argument, extra);
			if (!extra) return -2;
			call = call->as.application.function;
		}
		if (head != data->induction) return -1;
		if (arguments[3]->kind != IR_REFERENCE || arguments[3]->as.reference->kind != IR_BINDER) {
			/* Lift only executable code. Completed observations become ordinary
			 * scoped result/premise fields before the shared case split. */
			if (!normalized_body) {
				const struct ir_term *normal = ir_conversion_request(owner->datatype->source->conversion, body);
				if (context) normal = normal ? apply(owner, context_op, 2, (const struct ir_term *[]){context, normal}) : NULL;
				a[4] = normal;
				out->term = normal ? apply(owner, owner->applied, 9, a) : NULL;
				return out->term ? 1 : -2;
			}
			a[4] = ir_datatype_apply_arguments(data, body, pending);
			a[5] = data->arguments_empty;
			if (context) {
				const struct ir_term *resumed = a[4] ? ir_application(graph, context, a[4]) : NULL;
				a[4] = resumed ? ir_conversion_request(owner->datatype->source->conversion, resumed) : NULL;
				out->term = a[4] ? apply(owner, owner->applied, 9, a) : NULL;
			} else out->term = a[4] ? call_leaf(owner, a) : NULL;
			return out->term ? 1 : -1;
		}
		struct graph_scope scope = {0};
		if (ir_elaboration_graph_scope_view(owner, a[0], &scope) != 1) { free(scope.parameters); return -1; }
		size_t selected = 0;
		while (selected < scope.count && scope.parameters[selected].binder != arguments[3]->as.reference) ++selected;
		free(scope.parameters);
		if (selected == scope.count) return -1;
		extra = arguments_concat(data, extra, pending);
		const struct ir_term *index = number(owner, selected);
		const struct ir_term *state[16] = {a[0], a[1], a[2], a[3], arguments[0], index, arguments[2], extra,
			a[6], data->schemas_empty, data->branches_empty, a[7], a[8], context ? context : data->arguments_empty, arguments[1], NULL};
		state[15] = extra && index ? split_motive(owner, state) : NULL;
		out->term = state[15] ? apply(owner, owner->split, 16, state) : NULL;
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 16, &head, a) && head == owner->split) {
		if (a[6] != data->branches_empty) {
			int skip = 0;
			const struct ir_term *request = child(owner, a, &skip);
			if (skip) {
				const struct ir_term *entry[2];
				if (!ir_spine(a[6], 2, &head, entry) || head != data->branches_push) return -1;
				a[6] = entry[1]; out->term = apply(owner, owner->split, 16, a);
				return out->term ? 1 : -2;
			}
			out->term = request ? apply(owner, owner->join, 2, (const struct ir_term *[]){term, request}) : NULL;
			return out->term ? 1 : -1;
		}
		out->term = split_witness(owner, a);
		return out->term ? 1 : -2;
	}
	if (ir_spine(term, 2, &head, a) && head == owner->join) {
		if (!node_view(owner, a[1], parts)) { out->argument = 1; return 2; }
		const struct ir_term *state[16], *entry[2], *label, *body;
		if (!ir_spine(a[0], 16, &head, state) || head != owner->split ||
			!ir_spine(state[6], 2, &head, entry) || head != data->branches_push ||
			!ir_datatype_branch_view(data, entry[0], &label, &body)) return -1;
		struct graph_split split = {0};
		if (split_view(owner, state[0], state[5], state[4], &split) != 1) {
			split_destroy(&split); return -1;
		}
		body = ir_elaboration_graph_apply_parameters(graph, parts[1], split.prefix, split.scope.parameters);
		split_destroy(&split);
		body = body ? source_branch(owner, state[4], label, state[15], body) : NULL;
		const struct ir_term *branch = body ? ir_datatype_branch(data, label, body) : NULL;
		const struct ir_term *branches = branch ? ir_datatype_branches_push(data, branch, state[10]) : NULL;
		const struct ir_term *rope = apply(owner, owner->rows, 2, (const struct ir_term *[]){state[9], parts[0]});
		state[6] = entry[1]; state[8] = parts[2]; state[9] = rope; state[10] = branches;
		out->term = rope && branches ? apply(owner, owner->split, 16, state) : NULL;
		return out->term ? 1 : -2;
	}
	return 0;
}
