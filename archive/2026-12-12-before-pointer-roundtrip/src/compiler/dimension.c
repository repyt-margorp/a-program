#include "dimension.h"
#include "memory.h"
#include "store.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char map_owner, operation_owner;

const struct ir_dimension *ir_dimension_view(const struct ir_term *term)
{
	return term && term->kind == IR_REFERENCE && term->as.reference->kind == IR_SEMANTIC &&
		term->as.reference->owner == &map_owner ? term->as.reference->payload : NULL;
}

const struct ir_term *ir_dimension_map(struct ir_dimensions *dimensions, size_t source,
	size_t target, const size_t *coordinates)
{
	if (source > SIZE_MAX - 2 || target > (SIZE_MAX - sizeof(struct ir_dimension))/sizeof(size_t) ||
		(target && !coordinates) || target > (SIZE_MAX - 64)/24) return NULL;
	struct ir_table axes = {0};
	int valid = 1;
	for (size_t i = 0; i < target; ++i) {
		size_t coordinate = coordinates[i];
		if (coordinate < 2) continue;
		struct ir_entry *old = ir_table_find(&axes, &map_owner, NULL, coordinate);
		if (coordinate - 2 >= source || (old && old->first) ||
			!ir_table_put(&axes, &map_owner, NULL, coordinate, &map_owner)) { valid = 0; break; }
	}
	free(axes.entries);
	if (!valid) return NULL;
	size_t capacity = 64 + 24*target;
	char *name = ir_malloc(capacity);
	if (!name) return NULL;
	int prefix = snprintf(name, capacity, "D_%zu_%zu", source, target);
	if (prefix < 0 || (size_t)prefix >= capacity) { free(name); return NULL; }
	size_t length = (size_t)prefix;
	for (size_t i = 0; i < target; ++i) {
		int written = snprintf(name + length, capacity - length, "_%zu", coordinates[i]);
		if (written < 0 || (size_t)written >= capacity - length) { free(name); return NULL; }
		length += (size_t)written;
	}
	struct ir_language *language = dimensions->language;
	const struct ir_term *term = ir_namespace_find(&language->intrinsics, name, length);
	if (!term) {
		struct ir_dimension *map = ir_graph_allocate(language->graph, sizeof(*map) + target*sizeof(size_t));
		if (map) {
			map->source = source; map->target = target;
			if (target) memcpy(map->coordinates, coordinates, target*sizeof(size_t));
			const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, &map_owner, map);
			term = object ? ir_reference(language->graph, object) : NULL;
			if (term && !ir_language_register(language, name, term)) term = NULL;
		}
	} else if (!ir_dimension_view(term)) term = NULL;
	free(name);
	return term;
}

static int number(const char **cursor, const char *end, size_t *value)
{
	const char *p = *cursor;
	if (p == end || *p < '0' || *p > '9' || (*p == '0' && p + 1 != end && p[1] >= '0' && p[1] <= '9')) return 0;
	size_t result = 0;
	while (p != end && *p >= '0' && *p <= '9') {
		if (result > (SIZE_MAX - (unsigned)(*p - '0'))/10) return 0;
		result = result*10 + (unsigned)(*p++ - '0');
	}
	*cursor = p; *value = result;
	return 1;
}

static const struct ir_term *resolve(void *owner, const char *name, size_t length)
{
	if (length < 5 || memcmp(name, "D_", 2)) return NULL;
	const char *cursor = name + 2, *end = name + length;
	size_t source, target;
	if (!number(&cursor, end, &source) || cursor == end || *cursor++ != '_' ||
		!number(&cursor, end, &target) || target > (size_t)(end - cursor)/2 ||
		target > SIZE_MAX/sizeof(size_t)) return NULL;
	size_t *coordinates = target ? ir_malloc(target*sizeof(size_t)) : NULL;
	if (target && !coordinates) return NULL;
	int valid = 1;
	for (size_t i = 0; i < target; ++i)
		if (cursor == end || *cursor++ != '_' || !number(&cursor, end, &coordinates[i])) { valid = 0; break; }
	const struct ir_term *result = valid && cursor == end ? ir_dimension_map(owner, source, target, coordinates) : NULL;
	free(coordinates);
	return result;
}

int ir_dimensions_init(struct ir_dimensions *dimensions, struct ir_language *language)
{
	*dimensions = (struct ir_dimensions){.language = language};
	const struct ir_object *compose = ir_object_create(language->graph, IR_SEMANTIC, &operation_owner, NULL);
	const struct ir_object *inverse = ir_object_create(language->graph, IR_SEMANTIC, &operation_owner, NULL);
	dimensions->compose = compose ? ir_reference(language->graph, compose) : NULL;
	dimensions->inverse = inverse ? ir_reference(language->graph, inverse) : NULL;
	return dimensions->compose && dimensions->inverse &&
		ir_language_register(language, "dimension_compose", dimensions->compose) &&
		ir_language_register(language, "dimension_inverse", dimensions->inverse) &&
		ir_language_resolver(language, (struct ir_resolver){dimensions, resolve});
}

const struct ir_term *ir_dimension_identity(struct ir_dimensions *dimensions, size_t count)
{
	if (count > SIZE_MAX/sizeof(size_t) || count > SIZE_MAX - 2) return NULL;
	size_t *coordinates = count ? ir_malloc(count*sizeof(size_t)) : NULL;
	if (count && !coordinates) return NULL;
	for (size_t i = 0; i < count; ++i) coordinates[i] = i + 2;
	const struct ir_term *result = ir_dimension_map(dimensions, count, count, coordinates);
	free(coordinates);
	return result;
}

const struct ir_term *ir_dimension_compose(struct ir_dimensions *dimensions,
	const struct ir_term *outer, const struct ir_term *inner)
{
	const struct ir_dimension *a = ir_dimension_view(outer), *b = ir_dimension_view(inner);
	if (!a || !b || a->source != b->target) return NULL;
	size_t *coordinates = a->target ? ir_malloc(a->target*sizeof(size_t)) : NULL;
	if (a->target && !coordinates) return NULL;
	for (size_t i = 0; i < a->target; ++i)
		coordinates[i] = a->coordinates[i] < 2 ? a->coordinates[i] : b->coordinates[a->coordinates[i] - 2];
	const struct ir_term *result = ir_dimension_map(dimensions, b->source, a->target, coordinates);
	free(coordinates);
	return result;
}

const struct ir_term *ir_dimension_inverse(struct ir_dimensions *dimensions, const struct ir_term *term)
{
	const struct ir_dimension *map = ir_dimension_view(term);
	if (!map || map->source != map->target) return NULL;
	size_t *coordinates = map->target ? ir_malloc(map->target*sizeof(size_t)) : NULL;
	if (map->target && !coordinates) return NULL;
	for (size_t i = 0; i < map->target; ++i) {
		if (map->coordinates[i] < 2) { free(coordinates); return NULL; }
		coordinates[map->coordinates[i] - 2] = i + 2;
	}
	const struct ir_term *result = ir_dimension_map(dimensions, map->target, map->source, coordinates);
	free(coordinates);
	return result;
}

static int reduce(void *owner, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	(void)graph;
	struct ir_dimensions *dimensions = owner;
	const struct ir_term *head, *arguments[2];
	if (ir_spine(term, 2, &head, arguments) && head == dimensions->compose) {
		for (size_t i = 0; i < 2; ++i)
			if (!ir_dimension_view(arguments[i])) { out->argument = i; return 2; }
		out->term = ir_dimension_compose(dimensions, arguments[0], arguments[1]);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 1, &head, arguments) && head == dimensions->inverse) {
		if (!ir_dimension_view(arguments[0])) { out->argument = 0; return 2; }
		out->term = ir_dimension_inverse(dimensions, arguments[0]);
		return out->term ? 1 : -1;
	}
	return 0;
}

struct ir_rule ir_dimension_rule(struct ir_dimensions *dimensions)
{
	return (struct ir_rule){&operation_owner, dimensions, reduce};
}
