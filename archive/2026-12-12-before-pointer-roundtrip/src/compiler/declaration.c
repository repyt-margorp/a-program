#include "declaration.h"
#include "memory.h"

#include <stdlib.h>
#include <string.h>

static const char declaration_owner;

static int encode(void *state, const struct ir_object *object, char **literal)
{
	(void)state;
	if (object->owner != &declaration_owner || object->kind != IR_SEMANTIC || object->payload) return 0;
	*literal = ir_malloc(3);
	if (!*literal) return 0;
	memcpy(*literal, "v1", 3);
	return 1;
}

static int decode(void *state, struct ir_graph *graph, const char *literal,
	size_t length, const void **payload)
{
	(void)state; (void)graph;
	if (length != 2 || memcmp(literal, "v1", 2)) return 0;
	*payload = NULL;
	return 1;
}

int ir_declarations_init(struct ir_language *language)
{
	return ir_language_codec(language, (struct ir_codec){
		"declaration_v1", &declaration_owner, IR_SEMANTIC, NULL, encode, decode});
}

const struct ir_term *ir_declaration(struct ir_language *language)
{
	const struct ir_object *object = ir_object_generate(language->graph, IR_SEMANTIC, &declaration_owner, NULL);
	return object ? ir_reference(language->graph, object) : NULL;
}

int ir_declaration_view(const struct ir_term *term)
{
	return term && term->kind == IR_REFERENCE && term->as.reference->kind == IR_SEMANTIC &&
		term->as.reference->owner == &declaration_owner && !term->as.reference->payload;
}
