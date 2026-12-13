#include "language.h"
#include "store.h"
#include "memory.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static size_t name_hash(const char *name, size_t length)
{
	size_t value = 5381;
	for (size_t i = 0; i < length; ++i) value = value * 33 + (unsigned char)name[i];
	return value;
}

static int namespace_prepare(struct ir_namespace *space)
{
	if (space->count < space->bucket_capacity / 2) return 1;
	size_t capacity = space->bucket_capacity ? space->bucket_capacity * 2 : 64;
	if (capacity < space->bucket_capacity || capacity > SIZE_MAX / sizeof(size_t)) {
		ir_memory_fail(); return 0;
	}
	size_t *buckets = ir_calloc(capacity, sizeof(*buckets));
	if (!buckets) return 0;
	for (size_t i = 0; i < space->count; ++i) {
		size_t bucket = space->items[i].hash & (capacity - 1);
		space->items[i].next = buckets[bucket]; buckets[bucket] = i + 1;
	}
	free(space->buckets); space->buckets = buckets; space->bucket_capacity = capacity;
	return 1;
}

int ir_namespace_add(struct ir_namespace *space, struct ir_graph *graph,
	const char *name, size_t length, const struct ir_term *term)
{
	if (!space || !graph || !name || !length || length == SIZE_MAX || !term || space->count == SIZE_MAX ||
		!namespace_prepare(space) ||
		!ir_reserve((void **)&space->items, &space->capacity, space->count + 1, sizeof(*space->items))) return 0;
	char *copy = ir_graph_allocate(graph, length + 1);
	if (!copy) return 0;
	memcpy(copy, name, length); copy[length] = 0;
	size_t hash = name_hash(name, length), bucket = hash & (space->bucket_capacity - 1);
	space->items[space->count] = (struct ir_named_term){copy, length, term, hash, space->buckets[bucket]};
	space->buckets[bucket] = ++space->count;
	return 1;
}

const struct ir_named_term *ir_namespace_lookup(const struct ir_namespace *space, const char *name, size_t length)
{
	if (!space || !name || !space->bucket_capacity) return NULL;
	size_t hash = name_hash(name, length);
	for (size_t i = space->buckets[hash & (space->bucket_capacity - 1)]; i;) {
		const struct ir_named_term *item = &space->items[i - 1];
		if (item->hash == hash && item->length == length && !memcmp(item->name, name, length)) return item;
		i = item->next;
	}
	return NULL;
}

const struct ir_term *ir_namespace_find(const struct ir_namespace *space, const char *name, size_t length)
{
	const struct ir_named_term *entry = ir_namespace_lookup(space, name, length);
	return entry ? entry->term : NULL;
}

void ir_namespace_destroy(struct ir_namespace *space)
{
	free(space->items);
	free(space->buckets);
	*space = (struct ir_namespace){0};
}

void ir_language_init(struct ir_language *language, struct ir_graph *graph)
{
	*language = (struct ir_language){.graph = graph};
}

void ir_language_destroy(struct ir_language *language)
{
	ir_namespace_destroy(&language->intrinsics);
	free(language->resolvers);
	free(language->codecs);
	*language = (struct ir_language){0};
}

int ir_identifier(const char *name, size_t length)
{
	if (!name || !length) return 0;
	for (size_t i = 0; i < length; ++i) {
		int c = (unsigned char)name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
			(i && c >= '0' && c <= '9'))) return 0;
	}
	return 1;
}

int ir_language_register(struct ir_language *language, const char *name, const struct ir_term *term)
{
	if (!name || !term || term->kind != IR_REFERENCE || term->as.reference->kind != IR_SEMANTIC) return 0;
	size_t length = strlen(name);
	if (!ir_identifier(name, length)) return 0;
	const struct ir_term *old = ir_namespace_find(&language->intrinsics, name, length);
	return old ? old == term : ir_namespace_add(&language->intrinsics, language->graph, name, length, term);
}

const struct ir_term *ir_language_intrinsic(struct ir_language *language, const char *name, const void *owner)
{
	if (!owner || !name || !ir_identifier(name, strlen(name))) return NULL;
	const struct ir_term *old = ir_namespace_find(&language->intrinsics, name, strlen(name));
	if (old) return old->kind == IR_REFERENCE && old->as.reference->kind == IR_SEMANTIC &&
		old->as.reference->owner == owner && !old->as.reference->payload ? old : NULL;
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

int ir_language_resolver(struct ir_language *language, struct ir_resolver resolver)
{
	if (!resolver.resolve || !ir_reserve((void **)&language->resolvers, &language->resolver_capacity,
		language->resolver_count + 1, sizeof(*language->resolvers))) return 0;
	language->resolvers[language->resolver_count++] = resolver;
	return 1;
}

const struct ir_term *ir_language_resolve(struct ir_language *language, const char *name, size_t length)
{
	const struct ir_term *term = ir_namespace_find(&language->intrinsics, name, length);
	for (size_t i = 0; !term && i < language->resolver_count; ++i)
		term = language->resolvers[i].resolve(language->resolvers[i].owner, name, length);
	return term;
}

const char *ir_language_name(const struct ir_language *language, const struct ir_object *object)
{
	for (size_t i = 0; i < language->intrinsics.count; ++i) {
		const struct ir_named_term *item = &language->intrinsics.items[i];
		if (item->term->kind == IR_REFERENCE && item->term->as.reference == object) return item->name;
	}
	return NULL;
}

int ir_language_codec(struct ir_language *language, struct ir_codec codec)
{
	if (!codec.name || !codec.owner || !codec.encode || !codec.decode ||
		(codec.kind != IR_BINDER && codec.kind != IR_SEMANTIC)) return 0;
	size_t length = strlen(codec.name);
	if (!ir_identifier(codec.name, length) || length == SIZE_MAX) return 0;
	for (size_t i = 0; i < language->codec_count; ++i)
		if (language->codecs[i].owner == codec.owner || !strcmp(language->codecs[i].name, codec.name)) return 0;
	if (!ir_reserve((void **)&language->codecs, &language->codec_capacity,
		language->codec_count + 1, sizeof(*language->codecs))) return 0;
	char *name = ir_graph_allocate(language->graph, length + 1);
	if (!name) return 0;
	memcpy(name, codec.name, length + 1); codec.name = name;
	language->codecs[language->codec_count++] = codec;
	return 1;
}

const struct ir_codec *ir_language_codec_for(const struct ir_language *language,
	const struct ir_object *object)
{
	for (size_t i = 0; i < language->codec_count; ++i)
		if (language->codecs[i].owner == object->owner && language->codecs[i].kind == object->kind)
			return &language->codecs[i];
	return NULL;
}

const struct ir_object *ir_language_object(struct ir_language *language,
	const char *name, size_t length, const char *literal, size_t literal_length)
{
	if (!ir_identifier(name, length) || !ir_identifier(literal, literal_length)) return NULL;
	for (size_t i = 0; i < language->codec_count; ++i) {
		const struct ir_codec *codec = &language->codecs[i];
		if (strlen(codec->name) != length || memcmp(codec->name, name, length)) continue;
		const void *payload = NULL;
		return codec->decode(codec->state, language->graph, literal, literal_length, &payload)
			? ir_object_create(language->graph, codec->kind, codec->owner, payload) : NULL;
	}
	return NULL;
}
