#ifndef A_PROGRAM_IR_REWRITE_LANGUAGE_H
#define A_PROGRAM_IR_REWRITE_LANGUAGE_H

#include "core.h"

struct ir_named_term {
	const char *name;
	size_t length;
	const struct ir_term *term;
	size_t hash, next;
};
struct ir_namespace {
	struct ir_named_term *items;
	size_t count, capacity;
	size_t *buckets, bucket_capacity;
};
struct ir_resolver {
	void *owner;
	const struct ir_term *(*resolve)(void *, const char *, size_t);
};
struct ir_codec {
	const char *name;
	const void *owner;
	enum ir_object_kind kind;
	void *state;
	/* Encode an inert canonical identifier into malloc-owned text. The caller
	 * frees it even on failure. Decode allocates inert scalar metadata only,
	 * with graph lifetime; it cannot select a reference identity. No term graph,
	 * checking, I/O, reduction or registry mutation belongs in these callbacks. */
	int (*encode)(void *, const struct ir_object *, char **);
	int (*decode)(void *, struct ir_graph *, const char *, size_t, const void **);
};
struct ir_language {
	struct ir_graph *graph;
	struct ir_namespace intrinsics;
	struct ir_resolver *resolvers;
	size_t resolver_count, resolver_capacity;
	struct ir_codec *codecs;
	size_t codec_count, codec_capacity;
};

/* Names are copied into graph storage; the namespace owns its index arrays.
 * Lookup selects the most recent lexical definition. This grants no typing. */
int ir_namespace_add(struct ir_namespace *, struct ir_graph *,
	const char *name, size_t length, const struct ir_term *term);
const struct ir_term *ir_namespace_find(const struct ir_namespace *, const char *, size_t);
/* Borrow the selected lexical entry; invalidated by namespace growth. */
const struct ir_named_term *ir_namespace_lookup(const struct ir_namespace *, const char *, size_t);
void ir_namespace_destroy(struct ir_namespace *);
void ir_language_init(struct ir_language *, struct ir_graph *);
void ir_language_destroy(struct ir_language *);
/* Intrinsics cannot be rebound to another identity. Resolvers are inert owner
 * decoders, not computation/checking callbacks; their owners outlive language. */
int ir_language_register(struct ir_language *, const char *, const struct ir_term *);
/* Canonical owned operation/data atom; an existing different owner rejects. */
const struct ir_term *ir_language_intrinsic(struct ir_language *, const char *, const void *owner);
int ir_language_resolver(struct ir_language *, struct ir_resolver);
const struct ir_term *ir_language_resolve(struct ir_language *, const char *, size_t);
const char *ir_language_name(const struct ir_language *, const struct ir_object *);
/* ASCII identifiers are also the canonical scalar-literal envelope. */
int ir_identifier(const char *, size_t);
/* Codec names are copied; state/owner and callbacks are borrowed. Register
 * once per owner/name. Object decoding always allocates a fresh identity. */
int ir_language_codec(struct ir_language *, struct ir_codec);
const struct ir_codec *ir_language_codec_for(const struct ir_language *, const struct ir_object *);
const struct ir_object *ir_language_object(struct ir_language *, const char *codec, size_t,
	const char *literal, size_t);

#endif
