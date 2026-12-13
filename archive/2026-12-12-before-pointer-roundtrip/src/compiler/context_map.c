#include "context_map.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

static const char data_owner, proof_owner;
struct context_entry { const struct ir_object *binder; const struct ir_term *type; };

/* Temporary newest-first view; contexts and maps have one authoritative IR. */
static int entries(struct ir_verifier *verifier, const struct ir_term *context, struct context_entry **output, size_t *length)
{
	struct context_entry *items = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table seen = {0}; int result = 0;
	while (context != verifier->empty_context) {
		const struct ir_term *parent, *type; const struct ir_object *binder;
		struct ir_entry *prior = ir_table_find(&seen, context, NULL, 0);
		if ((prior && prior->first) || !ir_context_view(verifier, context, &parent, &type, &binder)) goto done;
		if (!ir_table_put(&seen, context, NULL, 0, context) ||
			!ir_reserve((void **)&items, &capacity, count + 1, sizeof(*items))) { result = -1; goto done; }
		items[count++] = (struct context_entry){binder, type}; context = parent;
	}
	*output = items; *length = count; items = NULL; result = 1;
done:
	free(items); free(seen.entries); return result;
}

const struct ir_term *ir_context_abstract(struct ir_verifier *verifier, const struct ir_term *context)
{
	return ir_context_abstract_term(verifier, context, context);
}

const struct ir_term *ir_context_abstract_term(struct ir_verifier *verifier, const struct ir_term *context, const struct ir_term *body)
{
	struct context_entry *items = NULL; size_t count = 0;
	if (entries(verifier, context, &items, &count) != 1) return NULL;
	const struct ir_term *term = body;
	for (size_t i = 0; term && i < count; ++i) term = ir_lambda(verifier->language->graph, items[i].binder, term);
	free(items); return term;
}

int ir_context_map_view(const struct ir_context_maps *maps, const struct ir_sequent *sequent, const struct ir_term **telescope)
{
	const struct ir_term *head, *arguments[1];
	if (sequent->kind != IR_LOCAL || !ir_spine(sequent->classifier, 1, &head, arguments) || head != maps->classifier) return 0;
	const struct ir_term *body = arguments[0]; size_t arity = 0;
	while (body->kind == IR_LAMBDA) { ++arity; body = body->as.lambda.body; }
	struct context_entry *items = NULL; size_t count = 0;
	if (entries(maps->verifier, body, &items, &count) != 1) return 0;
	int valid = arity == count;
	const struct ir_term *prefix = arguments[0];
	for (size_t i = count; valid && i; --i) {
		if (prefix->as.lambda.binder != items[i - 1].binder) valid = 0;
		else prefix = prefix->as.lambda.body;
	}
	free(items);
	if (valid && telescope) *telescope = arguments[0];
	return valid;
}

const struct ir_term *ir_context_map_substitute(struct ir_context_maps *maps, const struct ir_sequent *map,
	const struct ir_term *source_context, const struct ir_term *term)
{
	const struct ir_term *domain;
	if (!ir_context_map_view(maps, map, &domain)) return NULL;
	const struct ir_term *source = ir_context_abstract(maps->verifier, source_context);
	if (!source || ir_alpha_equal(source, domain) != 1) return NULL;
	struct context_entry *items = NULL; size_t count = 0;
	if (entries(maps->verifier, source_context, &items, &count) != 1) return NULL;
	struct ir_binding *bindings = count ? ir_malloc(count*sizeof(*bindings)) : NULL;
	const struct ir_term *values = map->subject, *result = NULL;
	if (count && !bindings) goto done;
	for (size_t i = 0; i < count; ++i) {
		const struct ir_term *head, *arguments[2];
		if (!ir_spine(values, 2, &head, arguments) || head != maps->push) goto done;
		bindings[i] = (struct ir_binding){items[i].binder, arguments[1]}; values = arguments[0];
	}
	if (values != maps->empty) goto done;
	result = ir_substitute(maps->verifier->language->graph, term, count, bindings);
done:
	free(items); free(bindings); return result;
}

static const struct ir_term *classifier(struct ir_context_maps *maps, const struct ir_term *source)
{
	const struct ir_term *domain = ir_context_abstract(maps->verifier, source);
	return domain ? ir_application(maps->verifier->language->graph, maps->classifier, domain) : NULL;
}

static const struct ir_term *push(struct ir_context_maps *maps, const struct ir_term *previous, const struct ir_term *value)
{
	struct ir_graph *graph = maps->verifier->language->graph;
	return ir_application(graph, ir_application(graph, maps->push, previous), value);
}

static int empty(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_context_maps *maps = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	const struct ir_term *type = classifier(maps, verifier->empty_context);
	if (!type) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].subject, maps->empty, type}; return 1;
}

static int identity(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_context_maps *maps = state;
	if (premises[0].kind != IR_CONTEXT) return 0;
	struct context_entry *items = NULL; size_t count = 0;
	int status = entries(verifier, premises[0].subject, &items, &count);
	if (status != 1) return status;
	const struct ir_term *values = maps->empty;
	for (size_t i = count; values && i; --i) values = push(maps, values, ir_reference(verifier->language->graph, items[i - 1].binder));
	const struct ir_term *type = classifier(maps, premises[0].subject); free(items);
	if (!values || !type) return -1;
	conclusion->sequent = (struct ir_sequent){IR_LOCAL, premises[0].subject, values, type}; return 1;
}

static int extend(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)arguments;
	struct ir_context_maps *maps = state;
	const struct ir_term *parent, *type;
	if (premises[1].kind != IR_CONTEXT || !ir_value_judgement(&premises[2]) || !ir_same_context(&premises[0], &premises[2]) ||
		!ir_context_view(verifier, premises[1].subject, &parent, &type, NULL)) return 0;
	const struct ir_term *expected = ir_context_map_substitute(maps, &premises[0], parent, type);
	if (!expected) return 0;
	const struct ir_term *values = push(maps, premises[0].subject, premises[2].subject);
	const struct ir_term *description = classifier(maps, premises[1].subject);
	if (!values || !description) return -1;
	const struct ir_sequent result = {IR_LOCAL, premises[0].context, values, description};
	conclusion->computation = ir_conversion_equal(maps->conversion, &result, expected, premises[2].classifier);
	return conclusion->computation ? 2 : -1;
}

static int substitute(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)verifier; (void)arguments;
	struct ir_context_maps *maps = state;
	if (premises[0].kind == IR_CONTEXT || premises[0].kind == IR_DATA) return 0;
	const struct ir_term *subject = ir_context_map_substitute(maps, &premises[1], premises[0].context, premises[0].subject);
	const struct ir_term *type = ir_context_map_substitute(maps, &premises[1], premises[0].context, premises[0].classifier);
	if (!subject || !type) return 0;
	conclusion->sequent = (struct ir_sequent){premises[0].kind, premises[1].context, subject, type}; return 1;
}

static const struct ir_term *intrinsic(struct ir_language *language, const char *name)
{
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &data_owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_context_maps_init(struct ir_context_maps *maps, struct ir_verifier *verifier, struct ir_conversion *conversion)
{
	if (verifier->active || conversion->verifier != verifier) return 0;
	*maps = (struct ir_context_maps){.verifier = verifier, .conversion = conversion};
	maps->classifier = intrinsic(verifier->language, "context_map_v1");
	maps->empty = intrinsic(verifier->language, "map_empty_v1");
	maps->push = intrinsic(verifier->language, "map_value_v1");
	maps->proof_empty = ir_verifier_register(verifier, "proof_map_empty_v1", &proof_owner, 1, 1, maps, empty);
	maps->proof_identity = ir_verifier_register(verifier, "proof_map_identity_v1", &proof_owner, 1, 1, maps, identity);
	maps->proof_extend = ir_verifier_register(verifier, "proof_map_extend_v1", &proof_owner, 3, 3, maps, extend);
	maps->proof_substitute = ir_verifier_register(verifier, "proof_substitute_v1", &proof_owner, 2, 2, maps, substitute);
	return maps->classifier && maps->empty && maps->push && maps->proof_empty && maps->proof_identity && maps->proof_extend && maps->proof_substitute;
}
