#include "hott.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

static const char action_owner, boundary_owner, equality_owner;

static const struct ir_term *intrinsic(struct ir_language *language, const char *name, const void *owner)
{
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_hott_init(struct ir_hott *hott, struct ir_language *language)
{
	*hott = (struct ir_hott){.language = language};
	hott->act = intrinsic(language, "Act", &action_owner);
	hott->scope = intrinsic(language, "act_scope", &action_owner);
	hott->empty = intrinsic(language, "boundary_empty", &boundary_owner);
	hott->boundary = intrinsic(language, "boundary", &boundary_owner);
	hott->equal = intrinsic(language, "equal_v1", &equality_owner);
	const char *names[] = {"trr", "trl", "liftr", "liftl"};
	for (size_t i = 0; i < IR_HOTT_FIELD_COUNT; ++i) {
		hott->fields[i] = intrinsic(language, names[i], &action_owner);
		if (!hott->fields[i]) return 0;
	}
	return hott->act && hott->scope && hott->empty && hott->boundary && hott->equal;
}

void ir_hott_destroy(struct ir_hott *hott)
{
	free(hott->owners); *hott = (struct ir_hott){0};
}

int ir_hott_owner(struct ir_hott *hott, struct ir_action_owner owner)
{
	if (hott->sealed || !owner.owner || !owner.act) return 0;
	for (size_t i = 0; i < hott->owner_count; ++i)
		if (hott->owners[i].owner == owner.owner) return 0;
	if (!ir_reserve((void **)&hott->owners, &hott->owner_capacity,
		hott->owner_count + 1, sizeof(*hott->owners))) return 0;
	hott->owners[hott->owner_count++] = owner;
	return 1;
}

const struct ir_term *ir_hott_act(struct ir_hott *hott, const struct ir_term *source)
{
	return ir_application(hott->language->graph, hott->act, source);
}

const struct ir_term *ir_hott_instance(struct ir_hott *hott, const struct ir_term *family,
	const struct ir_term *left, const struct ir_term *right)
{
	return ir_application(hott->language->graph, ir_application(hott->language->graph, family, left), right);
}

const struct ir_term *ir_hott_boundary(struct ir_hott *hott, const struct ir_term *environment,
	const struct ir_term *left, const struct ir_term *right, const struct ir_term *witness)
{
	return ir_application(hott->language->graph,
		ir_hott_instance(hott, ir_application(hott->language->graph, hott->boundary, environment), left, right), witness);
}

const struct ir_term *ir_hott_scoped(struct ir_hott *hott, const struct ir_term *environment,
	const struct ir_term *abstraction)
{
	return ir_hott_instance(hott, hott->scope, environment, abstraction);
}

int ir_hott_canonical(const struct ir_hott *hott, const struct ir_term *left,
	const struct ir_term *right, const struct ir_term *witness)
{
	const struct ir_term *head, *value;
	if (!ir_spine(witness, 1, &head, &value) || head != hott->act) return 0;
	int same = ir_alpha_equal(left, right);
	return same == 1 ? ir_alpha_equal(left, value) : same;
}

const struct ir_term *ir_hott_field(struct ir_hott *hott, enum ir_hott_field field,
	const struct ir_term *family, const struct ir_term *value)
{
	return (unsigned)field < IR_HOTT_FIELD_COUNT ? ir_hott_instance(hott, hott->fields[field], family, value) : NULL;
}

static const struct ir_term *abstract(const struct ir_action_scope *scope, const struct ir_term *body)
{
	for (size_t i = scope->count; body && i; --i)
		body = ir_lambda(scope->hott->language->graph, scope->boundaries[i - 1].binder, body);
	return body;
}

const struct ir_term *ir_hott_child(const struct ir_action_scope *scope, const struct ir_term *body)
{
	return scope->count ? ir_hott_scoped(scope->hott, scope->environment, abstract(scope, body)) : ir_hott_act(scope->hott, body);
}

const struct ir_term *ir_hott_endpoint(const struct ir_action_scope *scope, const struct ir_term *body, unsigned side)
{
	if (side > 1 || scope->count > (size_t)-1/sizeof(struct ir_binding)) return NULL;
	struct ir_binding *bindings = scope->count ? ir_malloc(scope->count*sizeof(*bindings)) : NULL;
	if (scope->count && !bindings) return NULL;
	for (size_t i = 0; i < scope->count; ++i) {
		const struct ir_boundary *boundary = &scope->boundaries[i];
		bindings[i] = (struct ir_binding){boundary->binder, side ? boundary->right : boundary->left};
	}
	const struct ir_term *result = ir_substitute(scope->hott->language->graph, body, scope->count, bindings);
	free(bindings);
	return result;
}

const struct ir_term *ir_hott_extend(const struct ir_action_scope *scope, const struct ir_object *binder,
	const struct ir_term *body, const struct ir_term *left, const struct ir_term *right,
	const struct ir_term *witness)
{
	const struct ir_term *environment = ir_hott_boundary(scope->hott, scope->environment, left, right, witness);
	const struct ir_term *source = abstract(scope, ir_lambda(scope->hott->language->graph, binder, body));
	return environment && source ? ir_hott_scoped(scope->hott, environment, source) : NULL;
}

int ir_hott_pair(const struct ir_action_scope *scope, const struct ir_term *domain, struct ir_action_pair *pair)
{
	*pair = (struct ir_action_pair){0};
	struct ir_graph *graph = scope->hott->language->graph;
	for (size_t i = 0; i < 3; ++i) {
		pair->binders[i] = ir_object_create(graph, IR_BINDER, NULL, NULL);
		pair->values[i] = pair->binders[i] ? ir_reference(graph, pair->binders[i]) : NULL;
		if (!pair->values[i]) return 0;
	}
	pair->domains[0] = ir_hott_endpoint(scope, domain, 0);
	pair->domains[1] = ir_hott_endpoint(scope, domain, 1);
	pair->domains[2] = ir_hott_instance(scope->hott, ir_hott_child(scope, domain), pair->values[0], pair->values[1]);
	return pair->domains[0] && pair->domains[1] && pair->domains[2];
}

static int decode_scope(struct ir_action_scope *scope, struct ir_boundary **storage)
{
	struct ir_boundary *boundaries = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table visited = {0};
	int result = -1;
	const struct ir_term *environment = scope->environment, *head, *arguments[4];
	while (environment != scope->hott->empty) {
		if (!ir_spine(environment, 4, &head, arguments) || head != scope->hott->boundary) { result = 2; goto done; }
		struct ir_entry *old = ir_table_find(&visited, environment, NULL, 0);
		if (old && old->first) { result = -2; goto done; }
		if (!ir_table_put(&visited, environment, NULL, 0, environment) ||
			!ir_reserve((void **)&boundaries, &capacity, count + 1, sizeof(*boundaries))) goto done;
		boundaries[count++] = (struct ir_boundary){NULL, arguments[1], arguments[2], arguments[3]};
		environment = arguments[0];
	}
	const struct ir_term *body = scope->abstraction;
	for (size_t i = 0; i < count/2; ++i) {
		struct ir_boundary temporary = boundaries[i];
		boundaries[i] = boundaries[count - i - 1];
		boundaries[count - i - 1] = temporary;
	}
	for (size_t i = 0; i < count; ++i) {
		if (body->kind != IR_LAMBDA) { result = -2; goto done; }
		boundaries[i].binder = body->as.lambda.binder;
		body = body->as.lambda.body;
	}
	scope->boundaries = boundaries; scope->count = count; scope->body = body;
	*storage = boundaries; boundaries = NULL; result = 0;
done:
	free(boundaries); free(visited.entries);
	return result;
}

static const struct ir_action_owner *find_owner(struct ir_hott *hott, const struct ir_term *head)
{
	for (size_t i = 0; i < hott->owner_count; ++i)
		if (hott->owners[i].owner == head->as.reference->owner) return &hott->owners[i];
	return NULL;
}

static int owner_action(const struct ir_action_scope *scope, const struct ir_term *head, const struct ir_term **answer)
{
	const struct ir_action_owner *owner = find_owner(scope->hott, head);
	if (owner) return owner->act(owner->state, scope, answer);
	return 0;
}

static int action(const struct ir_action_scope *scope, const struct ir_term **answer)
{
	struct ir_hott *hott = scope->hott;
	struct ir_graph *graph = hott->language->graph;
	const struct ir_term *body = scope->body;
	int used = 0;
	for (size_t i = 0; !used && i < scope->count; ++i) {
		used = ir_free_occurs(body, scope->boundaries[i].binder);
		if (used < 0) return -1;
	}
	if (scope->count && !used) {
		*answer = ir_hott_act(hott, body);
		if (scope->left) *answer = ir_hott_instance(hott, *answer, scope->left, scope->right);
		return *answer ? 1 : -1;
	}
	if (body->kind == IR_REFERENCE && body->as.reference->kind == IR_BINDER) {
		for (size_t i = scope->count; i; --i) {
			if (scope->boundaries[i - 1].binder != body->as.reference) continue;
			*answer = scope->boundaries[i - 1].witness;
			if (scope->left) *answer = ir_hott_instance(hott, *answer, scope->left, scope->right);
			return *answer ? 1 : -1;
		}
		return 0;
	}
	if (body->kind == IR_LAMBDA) {
		if (scope->left) return 0;
		const struct ir_object *variables[3];
		const struct ir_term *values[3];
		for (size_t i = 0; i < 3; ++i) {
			variables[i] = ir_object_create(graph, IR_BINDER, NULL, NULL);
			values[i] = variables[i] ? ir_reference(graph, variables[i]) : NULL;
			if (!values[i]) return -1;
		}
		*answer = ir_hott_extend(scope, body->as.lambda.binder, body->as.lambda.body, values[0], values[1], values[2]);
		for (size_t i = 3; *answer && i; --i) *answer = ir_lambda(graph, variables[i - 1], *answer);
		return *answer ? 1 : -1;
	}
	const struct ir_term *head = body;
	while (head->kind == IR_APPLICATION) head = head->as.application.function;
	if (head->kind == IR_REFERENCE && head->as.reference->kind == IR_SEMANTIC) {
		int result = owner_action(scope, head, answer);
		if (result != 2) return result;
	}
	if (body->kind != IR_APPLICATION) return 0;
	/* Unary canonical action first exposes an ordinary application. General
	 * congruence belongs to an explicit boundary with selected witnesses. */
	if (!scope->count) return 5;
	const struct ir_term *argument = body->as.application.argument;
	*answer = ir_hott_instance(hott, ir_hott_child(scope, body->as.application.function),
		ir_hott_endpoint(scope, argument, 0), ir_hott_endpoint(scope, argument, 1));
	*answer = ir_application(graph, *answer, ir_hott_child(scope, argument));
	if (scope->left) *answer = ir_hott_instance(hott, *answer, scope->left, scope->right);
	return *answer ? 1 : -1;
}

static int qualified(const struct ir_action_scope *scope, int scoped)
{
	int selected = 0, used = 0, last_used = 0;
	for (size_t i = 0; i < scope->count; ++i) {
		int occurs = ir_free_occurs(scope->body, scope->boundaries[i].binder);
		if (occurs < 0) return -1;
		used |= occurs;
		last_used = occurs;
		if (scope->body->kind == IR_REFERENCE && scope->body->as.reference == scope->boundaries[i].binder) selected = 1;
	}
	if (scoped && (!scope->count || !used || selected || !last_used)) return 1;
	const struct ir_term *head = scope->body;
	while (head->kind == IR_APPLICATION) head = head->as.application.function;
	if (head->kind != IR_REFERENCE || head->as.reference->kind != IR_SEMANTIC) return 0;
	const struct ir_action_owner *owner = find_owner(scope->hott, head);
	return owner && owner->pure ? owner->pure(owner->state, scope) : 0;
}

int ir_hott_field_view(const struct ir_hott *hott, const struct ir_term *term, enum ir_hott_field *field,
	const struct ir_term **family, const struct ir_term **value)
{
	const struct ir_term *head, *arguments[2];
	if (!ir_spine(term, 2, &head, arguments)) return 0;
	for (size_t i = 0; i < IR_HOTT_FIELD_COUNT; ++i) {
		if (head != hott->fields[i]) continue;
		if (field) *field = (enum ir_hott_field)i;
		if (family) *family = arguments[0];
		if (value) *value = arguments[1];
		return 1;
	}
	return 0;
}

static int action_view(struct ir_hott *hott, const struct ir_term *term, struct ir_action_scope *scope,
	const struct ir_term **head, size_t *endpoint_argument)
{
	const struct ir_term *arguments[4];
	*scope = (struct ir_action_scope){.hott = hott, .environment = hott->empty};
	*endpoint_argument = 0;
	if (ir_spine(term, 1, head, arguments) && *head == hott->act) scope->abstraction = arguments[0];
	else if (ir_spine(term, 3, head, arguments) && *head == hott->act) {
		scope->abstraction = arguments[0]; scope->left = arguments[1]; scope->right = arguments[2]; *endpoint_argument = 1;
	} else if (ir_spine(term, 2, head, arguments) && *head == hott->scope) {
		scope->environment = arguments[0]; scope->abstraction = arguments[1];
	} else if (ir_spine(term, 4, head, arguments) && *head == hott->scope) {
		scope->environment = arguments[0]; scope->abstraction = arguments[1];
		scope->left = arguments[2]; scope->right = arguments[3]; *endpoint_argument = 2;
	} else return 0;
	return 1;
}

int ir_hott_action_scope(struct ir_hott *hott, const struct ir_term *term,
	struct ir_action_scope *scope, struct ir_boundary **storage)
{
	const struct ir_term *head; size_t endpoint;
	*storage = NULL;
	if (!action_view(hott, term, scope, &head, &endpoint)) return 0;
	int status = decode_scope(scope, storage);
	return status == 0 ? 1 : status == -1 ? -1 : 0;
}

int ir_hott_observe(struct ir_hott *hott, const struct ir_term *operation, const struct ir_term *term, const struct ir_term **result)
{
	struct ir_action_scope scope; const struct ir_term *head; size_t endpoint;
	if (!action_view(hott, term, &scope, &head, &endpoint) || scope.left) return 0;
	struct ir_boundary *storage = NULL;
	int status = decode_scope(&scope, &storage);
	if (status) return status == -2 ? -1 : status < 0 ? status : 0;
	head = scope.body;
	while (head->kind == IR_APPLICATION) head = head->as.application.function;
	const struct ir_action_owner *owner = head->kind == IR_REFERENCE && head->as.reference->kind == IR_SEMANTIC ? find_owner(hott, head) : NULL;
	status = owner && owner->observe ? owner->observe(owner->state, &scope, operation, result) : 0;
	free(storage); return status;
}

static int reduce_mode(void *owner, const struct ir_term *term, struct ir_reduction *out, int pure)
{
	struct ir_hott *hott = owner;
	const struct ir_term *head, *family, *value, *reflexive, *type;
	const struct ir_term *applied[4];
	if (ir_spine(term, 4, &head, applied) && head == hott->act) {
		int canonical = ir_hott_canonical(hott, applied[1], applied[2], applied[3]);
		if (canonical < 0) return -1;
		if (canonical) {
			const struct ir_term *body = ir_application(hott->language->graph, applied[0], applied[1]);
			out->term = body ? ir_hott_act(hott, body) : NULL;
			return out->term ? 1 : -1;
		}
	}
	enum ir_hott_field field;
	if (ir_hott_field_view(hott, term, &field, &family, &value)) {
		if (ir_spine(family, 1, &reflexive, &type) && reflexive == hott->act) {
			out->term = field < IR_LIFTR ? value : ir_hott_act(hott, value);
			return out->term ? 1 : -1;
		}
		if (pure) return 0;
		out->argument = 0; return 2;
	}
	struct ir_action_scope scope; size_t endpoint_argument;
	if (!action_view(hott, term, &scope, &head, &endpoint_argument)) return 0;
	struct ir_boundary *storage = NULL;
	int result = decode_scope(&scope, &storage);
	if (result == 2) { out->argument = 0; return pure ? 0 : 2; }
	if (result < 0) return -1;
	size_t unit = scope.count;
	for (size_t i = 0; i < scope.count; ++i) {
		int occurs = ir_free_occurs(scope.body, scope.boundaries[i].binder);
		if (occurs < 0) { free(storage); return -1; }
		int canonical = ir_hott_canonical(hott, scope.boundaries[i].left,
			scope.boundaries[i].right, scope.boundaries[i].witness);
		if (canonical < 0) { free(storage); return -1; }
		/* An absent source operand contributes no chosen witness. The same
		 * administrative beta contraction handles weakening and canonical units. */
		/* Atomic variable/constant action already ignores unused entries. */
		if ((!occurs && scope.body->kind != IR_REFERENCE) || canonical) { unit = i; break; }
	}
	if (pure) {
		result = unit < scope.count ? 1 : qualified(&scope, head == hott->scope);
		if (result <= 0) { free(storage); return result; }
	}
	int trailing = head == hott->scope && scope.count ? ir_free_occurs(scope.body, scope.boundaries[scope.count - 1].binder) : 1;
	if (trailing < 0) { free(storage); return -1; }
	if (head == hott->scope && scope.count && !trailing) {
		struct ir_action_scope prefix = scope;
		while (prefix.count) {
			int used = ir_free_occurs(prefix.body, prefix.boundaries[prefix.count - 1].binder);
			if (used < 0) { free(storage); return -1; }
			if (used) break;
			const struct ir_term *entry[4], *operation;
			if (!ir_spine(prefix.environment, 4, &operation, entry) || operation != hott->boundary) { free(storage); return -1; }
			prefix.environment = entry[0]; --prefix.count;
		}
		out->term = ir_hott_child(&prefix, prefix.body);
		if (out->term && scope.left) out->term = ir_hott_instance(hott, out->term, scope.left, scope.right);
		result = out->term ? 1 : -1;
	} else if (unit < scope.count) {
		/* Permute administrative Core binders only. Beta then freshens any
		 * remaining source key mentioned freely by the destination endpoint. */
		const struct ir_term *abstract = scope.body;
		for (size_t i = scope.count; abstract && i; --i) if (i - 1 != unit)
			abstract = ir_lambda(hott->language->graph, scope.boundaries[i - 1].binder, abstract);
		abstract = abstract ? ir_lambda(hott->language->graph, scope.boundaries[unit].binder, abstract) : NULL;
		const struct ir_term *application = abstract ? ir_application(hott->language->graph, abstract, scope.boundaries[unit].left) : NULL;
		const struct ir_term *body = NULL, *environment = hott->empty;
		int beta = application ? ir_beta(hott->language->graph, application, &body) : -1;
		for (size_t i = 0; environment && i < scope.count; ++i) if (i != unit)
			environment = ir_hott_boundary(hott, environment, scope.boundaries[i].left,
				scope.boundaries[i].right, scope.boundaries[i].witness);
		out->term = beta == 1 && environment ? ir_hott_scoped(hott, environment, body) : NULL;
		if (out->term && scope.left) out->term = ir_hott_instance(hott, out->term, scope.left, scope.right);
		result = out->term ? 1 : -1;
	} else if (head == hott->scope && !scope.count) {
		out->term = ir_hott_act(hott, scope.body);
		if (scope.left) out->term = ir_hott_instance(hott, out->term, scope.left, scope.right);
		result = out->term ? 1 : -1;
	} else if (!scope.count && scope.body->kind == IR_APPLICATION &&
		scope.body->as.application.function == hott->act) {
		/* A nested action is observed by the same driver. Neutral higher
		 * families retain their structure instead of gaining a guessed rule. */
		out->argument = 0; result = 2;
	} else result = action(&scope, &out->term);
	if (result == 3 || result == 4) {
		if (!scope.left) result = -1;
		else { out->argument = endpoint_argument + (size_t)(result - 3); result = 2; }
	}
	if (result == 5) { out->argument = head == hott->scope ? 1 : 0; result = 2; }
	free(storage);
	return result;
}

static int reduce(void *owner, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; return reduce_mode(owner, term, out, 0);
}

struct ir_rule ir_hott_rule(struct ir_hott *hott)
{
	return (struct ir_rule){&action_owner, hott, reduce};
}

static int conversion_reduce(void *owner, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph; return reduce_mode(owner, term, out, 1);
}

struct ir_rule ir_hott_conversion_rule(struct ir_hott *hott)
{
	hott->sealed = 1;
	return (struct ir_rule){&action_owner, hott, conversion_reduce};
}
