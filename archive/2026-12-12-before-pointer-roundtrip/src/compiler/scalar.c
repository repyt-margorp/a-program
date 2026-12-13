#include "scalar.h"
#include "natural.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const char scalar_owner;
static const char label_owners[IR_LABEL_COUNT];
static const char *const label_prefixes[IR_LABEL_COUNT] = {"compile_label_v1_", "rewrite_label_v1_", "constructor_label_v1_"};

int ir_u64_parse(const char *text, size_t length, uint64_t *result)
{
	struct ir_natural natural;
	return ir_natural_read(text, length, &natural) && ir_natural_to_u64(&natural, result);
}

int ir_u64_view(const struct ir_term *term, uint64_t *result)
{
	if (!term || term->kind != IR_REFERENCE || term->as.reference->owner != &scalar_owner || !term->as.reference->payload) return 0;
	return ir_natural_to_u64(term->as.reference->payload, result);
}

const struct ir_term *ir_u64(struct ir_scalars *scalars, uint64_t value)
{
	char name[32]; int length = snprintf(name, sizeof(name), "u64_%" PRIu64, value);
	if (length < 0 || (size_t)length >= sizeof(name)) return NULL;
	struct ir_language *language = scalars->language;
	const struct ir_term *term = ir_namespace_find(&language->intrinsics, name, (size_t)length);
	if (term) {
		uint64_t actual;
		return ir_u64_view(term, &actual) && actual == value ? term : NULL;
	}
	struct ir_natural natural;
	if (!ir_natural_read(name + 4, (size_t)length - 4, &natural)) return NULL;
	const struct ir_natural *stored = ir_natural_copy(language->graph, &natural);
	if (!stored) return NULL;
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &scalar_owner, stored);
	term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

const char *ir_label_view(const struct ir_term *term, enum ir_label_kind kind)
{
	if ((unsigned)kind >= IR_LABEL_COUNT || !term || term->kind != IR_REFERENCE || term->as.reference->owner != &label_owners[kind]) return NULL;
	return term->as.reference->payload;
}

const struct ir_term *ir_label(struct ir_scalars *scalars, enum ir_label_kind kind, const char *name, size_t length)
{
	if ((unsigned)kind >= IR_LABEL_COUNT || !ir_identifier(name, length)) return NULL;
	struct ir_language *language = scalars->language;
	size_t prefix = strlen(label_prefixes[kind]);
	if (length > SIZE_MAX - prefix - 1) return NULL;
	char *full = ir_graph_allocate(language->graph, prefix + length + 1);
	if (!full) return NULL;
	memcpy(full, label_prefixes[kind], prefix); memcpy(full + prefix, name, length); full[prefix + length] = 0;
	const struct ir_term *old = ir_namespace_find(&language->intrinsics, full, prefix + length);
	if (old) return ir_label_view(old, kind) ? old : NULL;
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &label_owners[kind], full + prefix);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, full, term) ? term : NULL;
}

static const struct ir_term *resolve(void *state, const char *name, size_t length)
{
	uint64_t value;
	if (length > 4 && !memcmp(name, "u64_", 4) && ir_u64_parse(name + 4, length - 4, &value)) return ir_u64(state, value);
	for (size_t i = 0; i < IR_LABEL_COUNT; ++i) {
		size_t prefix = strlen(label_prefixes[i]);
		if (length > prefix && !memcmp(name, label_prefixes[i], prefix)) return ir_label(state, (enum ir_label_kind)i, name + prefix, length - prefix);
	}
	return NULL;
}

int ir_scalars_init(struct ir_scalars *scalars, struct ir_language *language)
{
	*scalars = (struct ir_scalars){language};
	return ir_language_resolver(language, (struct ir_resolver){scalars, resolve});
}
