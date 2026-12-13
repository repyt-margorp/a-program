#include "pi.h"
#include "hott.h"
#include "memory.h"

#include <stdlib.h>
#include <string.h>

static const char pi_owner, lambda_owner, universe_owner;

static const struct ir_term *universe(struct ir_pi *pi, const struct ir_natural *level, int owned)
{
	if (level->length > SIZE_MAX - 2) { ir_memory_fail(); return NULL; }
	size_t length = level->length + 1;
	char local[32], *name = length < sizeof(local) ? local : ir_malloc(length + 1);
	if (!name) return NULL;
	name[0] = 'U'; memcpy(name + 1, level->digits, level->length); name[length] = 0;
	struct ir_language *language = pi->language;
	const struct ir_term *term = ir_namespace_find(&language->intrinsics, name, length);
	if (term) {
		const struct ir_natural *actual;
		if (!ir_universe_level(term, &actual) || ir_natural_compare(actual, level)) term = NULL;
	} else {
		/* Owned successor bytes already have this graph's lifetime. Borrowed
		 * parser views must be copied before becoming an owner payload. */
		const struct ir_natural *stored = owned ? level : ir_natural_copy(language->graph, level);
		const struct ir_object *object = stored ? ir_object_create(language->graph, IR_SEMANTIC, &universe_owner, stored) : NULL;
		term = object ? ir_reference(language->graph, object) : NULL;
		if (term && !ir_language_register(language, name, term)) term = NULL;
	}
	if (name != local) free(name);
	return term;
}

const struct ir_term *ir_universe(struct ir_pi *pi, const char *digits)
{
	struct ir_natural level;
	return ir_natural_read(digits, digits ? strlen(digits) : 0, &level) ? universe(pi, &level, 0) : NULL;
}

const struct ir_term *ir_universe_successor(struct ir_pi *pi, const struct ir_term *input)
{
	const struct ir_natural *level;
	if (!ir_universe_level(input, &level)) return NULL;
	const struct ir_natural *next = ir_natural_successor(pi->language->graph, level);
	return next ? universe(pi, next, 1) : NULL;
}

const struct ir_term *ir_universe_max(struct ir_pi *pi, const struct ir_term *left, const struct ir_term *right)
{
	const struct ir_natural *a, *b;
	if (!ir_universe_level(left, &a) || !ir_universe_level(right, &b)) return NULL;
	return universe(pi, ir_natural_max(a, b), 0);
}

static const struct ir_term *resolve(void *owner, const char *name, size_t length)
{
	struct ir_natural level;
	return length > 1 && name[0] == 'U' && ir_natural_read(name + 1, length - 1, &level) ? universe(owner, &level, 0) : NULL;
}

int ir_pi_init(struct ir_pi *pi, struct ir_language *language)
{
	*pi = (struct ir_pi){.language = language};
	const struct ir_object *p = ir_object_create(language->graph, IR_SEMANTIC, &pi_owner, NULL);
	const struct ir_object *l = ir_object_create(language->graph, IR_SEMANTIC, &lambda_owner, NULL);
	pi->pi = p ? ir_reference(language->graph, p) : NULL;
	pi->lambda = l ? ir_reference(language->graph, l) : NULL;
	return pi->pi && pi->lambda && ir_language_register(language, "pi", pi->pi) &&
		ir_language_register(language, "lambda", pi->lambda) && ir_universe(pi, "0") &&
		ir_language_resolver(language, (struct ir_resolver){pi, resolve});
}

int ir_universe_level(const struct ir_term *term, const struct ir_natural **level)
{
	if (!term || term->kind != IR_REFERENCE || term->as.reference->kind != IR_SEMANTIC ||
		term->as.reference->owner != &universe_owner || !term->as.reference->payload) return 0;
	if (level) *level = term->as.reference->payload;
	return 1;
}

static const struct ir_term *construct(struct ir_pi *pi, const struct ir_term *operator,
	const struct ir_term *domain, const struct ir_object *binder, const struct ir_term *body)
{
	struct ir_graph *graph = pi->language->graph;
	const struct ir_term *abstract = ir_lambda(graph, binder, body);
	const struct ir_term *prefix = ir_application(graph, operator, domain);
	return abstract && prefix ? ir_application(graph, prefix, abstract) : NULL;
}

const struct ir_term *ir_pi_type(struct ir_pi *pi, const struct ir_term *domain,
	const struct ir_object *binder, const struct ir_term *codomain)
{
	return construct(pi, pi->pi, domain, binder, codomain);
}

const struct ir_term *ir_typed_lambda(struct ir_pi *pi, const struct ir_term *domain,
	const struct ir_object *binder, const struct ir_term *body)
{
	return construct(pi, pi->lambda, domain, binder, body);
}

const struct ir_term *ir_pi_telescope(struct ir_pi *pi, int introduction, size_t count,
	const struct ir_term *const *domains, const struct ir_object *const *binders, const struct ir_term *body)
{
	if (count && (!domains || !binders)) return NULL;
	for (size_t i = count; body && i; --i)
		body = construct(pi, introduction ? pi->lambda : pi->pi, domains[i - 1], binders[i - 1], body);
	return body;
}

const struct ir_term *ir_pi_parameters(struct ir_pi *pi, int introduction, size_t count,
	const struct ir_pi_parameter *parameters, const struct ir_term *body)
{
	if (count && !parameters) return NULL;
	for (size_t i = count; body && i; --i)
		body = construct(pi, introduction ? pi->lambda : pi->pi,
			parameters[i - 1].domain, parameters[i - 1].binder, body);
	return body;
}

static int view(const struct ir_term *operator, const struct ir_term *term,
	const struct ir_term **domain, const struct ir_object **binder, const struct ir_term **body)
{
	if (!term || term->kind != IR_APPLICATION || term->as.application.function->kind != IR_APPLICATION ||
		term->as.application.function->as.application.function != operator ||
		term->as.application.argument->kind != IR_LAMBDA) return 0;
	const struct ir_term *abstract = term->as.application.argument;
	if (domain) *domain = term->as.application.function->as.application.argument;
	if (binder) *binder = abstract->as.lambda.binder;
	if (body) *body = abstract->as.lambda.body;
	return 1;
}

int ir_pi_view(const struct ir_pi *pi, const struct ir_term *term,
	const struct ir_term **domain, const struct ir_object **binder, const struct ir_term **codomain)
{
	return view(pi->pi, term, domain, binder, codomain);
}

int ir_typed_lambda_view(const struct ir_pi *pi, const struct ir_term *term,
	const struct ir_term **domain, const struct ir_object **binder, const struct ir_term **body)
{
	return view(pi->lambda, term, domain, binder, body);
}

static int reduce(void *owner, struct ir_graph *graph, const struct ir_term *term,
	struct ir_reduction *out)
{
	struct ir_pi *pi = owner;
	const struct ir_term *head, *arguments[3];
	if (!ir_spine(term, 3, &head, arguments) || head != pi->lambda) return 0;
	if (arguments[1]->kind != IR_LAMBDA) { out->argument = 1; return 2; }
	out->term = ir_application(graph, arguments[1], arguments[2]);
	return out->term ? 1 : -1;
}

struct ir_rule ir_pi_rule(struct ir_pi *pi)
{
	return (struct ir_rule){&lambda_owner, pi, reduce};
}

static int formed_application(struct ir_pi *pi, const struct ir_term *term)
{
	while (term->kind == IR_APPLICATION) {
		term = term->as.application.function;
		if (ir_typed_lambda_view(pi, term, NULL, NULL, NULL)) return 1;
	}
	return 0;
}

static int action(void *owner, const struct ir_action_scope *scope, const struct ir_term **result)
{
	struct ir_pi *pi = owner;
	struct ir_hott *hott = scope->hott;
	struct ir_graph *graph = hott->language->graph;
	const struct ir_term *domain, *body;
	const struct ir_object *source;
	int is_pi = ir_pi_view(pi, scope->body, &domain, &source, &body);
	int is_lambda = !is_pi && ir_typed_lambda_view(pi, scope->body, &domain, &source, &body);
	if (!is_pi && !is_lambda) return formed_application(pi, scope->body) ? 2 : 0;
	if ((is_pi && !scope->left) || (is_lambda && scope->left)) return 0;
	struct ir_action_pair pair;
	if (!ir_hott_pair(scope, domain, &pair)) return -1;
	*result = ir_hott_extend(scope, source, body, pair.values[0], pair.values[1], pair.values[2]);
	if (is_pi) *result = ir_hott_instance(hott, *result,
		ir_application(graph, scope->left, pair.values[0]), ir_application(graph, scope->right, pair.values[1]));
	*result = ir_pi_telescope(pi, !is_pi, 3, pair.domains, pair.binders, *result);
	return *result ? 1 : -1;
}

static int pure_action(void *owner, const struct ir_action_scope *scope)
{
	struct ir_pi *pi = owner;
	if (scope->left) return ir_pi_view(pi, scope->body, NULL, NULL, NULL);
	return ir_typed_lambda_view(pi, scope->body, NULL, NULL, NULL) || formed_application(pi, scope->body);
}

int ir_pi_actions(struct ir_pi *pi, struct ir_hott *hott)
{
	return ir_hott_owner(hott, (struct ir_action_owner){.owner = &pi_owner, .state = pi, .act = action, .pure = pure_action}) &&
		ir_hott_owner(hott, (struct ir_action_owner){.owner = &lambda_owner, .state = pi, .act = action, .pure = pure_action});
}
