#include "freshness.h"
#include "compute.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>
#include <string.h>

static const char metadata_owner;
struct ir_fresh_run {
	struct ir_freshness *profile;
	struct ir_identity_source source;
	const struct ir_object **events;
	size_t count, capacity, cursor, input_count, depth;
	int replaying, invalid;
};

static const struct ir_term *intrinsic(struct ir_freshness *profile, const char *name)
{
	struct ir_language *language = profile->language;
	return ir_language_intrinsic(language, name, &metadata_owner);
}

int ir_freshness_init(struct ir_freshness *profile, struct ir_language *language)
{
	*profile = (struct ir_freshness){.language = language};
	profile->strategy = intrinsic(profile, "verification_fresh_v2");
	profile->entry = intrinsic(profile, "fresh_object_v1");
	profile->empty = intrinsic(profile, "fresh_objects_empty_v1");
	return profile->strategy && profile->entry && profile->empty;
}

const struct ir_term *ir_fresh_strategy(struct ir_freshness *profile)
{
	return ir_application(profile->language->graph, profile->strategy, profile->empty);
}

static int same_payload(struct ir_fresh_run *run, const struct ir_object *object,
	enum ir_object_kind kind, const void *owner, const void *payload)
{
	if (object->kind != kind || object->owner != owner) return 0;
	if (object->payload == payload) return 1;
	struct ir_object expected = {kind, owner, payload};
	const struct ir_codec *codec = ir_language_codec_for(run->profile->language, &expected);
	if (!codec) return 0;
	struct ir_memory_scope memory; ir_memory_begin(&memory, SIZE_MAX);
	char *left = NULL, *right = NULL;
	int result = codec->encode(codec->state, object, &left) && codec->encode(codec->state, &expected, &right) && left && right && !strcmp(left, right);
	free(left); free(right); return ir_memory_end(&memory) ? -1 : result;
}

static const struct ir_object *create(void *state, struct ir_graph *graph,
	enum ir_object_kind kind, const void *owner, const void *payload)
{
	struct ir_fresh_run *run = state;
	if (run->cursor < run->input_count) {
		const struct ir_object *object = run->events[run->cursor];
		int same = same_payload(run, object, kind, owner, payload);
		if (same != 1) { if (!same) run->invalid = 1; return NULL; }
		++run->cursor; return object;
	}
	if (!ir_reserve((void **)&run->events, &run->capacity, run->cursor + 1, sizeof(*run->events))) return NULL;
	const struct ir_identity_source *old = ir_graph_identity_source(graph, NULL);
	const struct ir_object *object = ir_object_create(graph, kind, owner, payload);
	ir_graph_identity_source(graph, old);
	if (!object) return NULL;
	run->events[run->cursor++] = object; run->count = run->cursor; return object;
}

static size_t mark(void *state)
{
	struct ir_fresh_run *run = state; ++run->depth; return run->cursor;
}

static int finish(void *state, size_t position, int commit)
{
	struct ir_fresh_run *run = state; --run->depth;
	if (!commit) {
		run->cursor = position;
		if (run->count > run->input_count && run->count > position)
			run->count = position > run->input_count ? position : run->input_count;
	}
	if (!run->depth && commit && run->replaying && run->cursor > run->input_count) run->invalid = 1;
	return !run->invalid;
}

static int input_objects(const struct ir_term *certificate, struct ir_table *seen)
{
	const struct ir_term **stack = NULL; size_t count = 0, capacity = 0; int result = 0;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = certificate;
	while (count) {
		const struct ir_term *term = stack[--count];
		struct ir_entry *old = ir_table_find(seen, term, NULL, 0);
		if (old && old->first) continue;
		if (!ir_table_put(seen, term, NULL, 0, term)) goto done;
		if (term->kind == IR_REFERENCE) {
			if (!ir_table_put(seen, term->as.reference, NULL, 1, term)) goto done;
		} else {
			if (!ir_reserve((void **)&stack, &capacity, count + 2, sizeof(*stack))) goto done;
			if (term->kind == IR_LAMBDA) {
				if (!ir_table_put(seen, term->as.lambda.binder, NULL, 1, term)) goto done;
				stack[count++] = term->as.lambda.body;
			} else { stack[count++] = term->as.application.function; stack[count++] = term->as.application.argument; }
		}
	}
	result = 1;
done:
	free(stack); return result;
}

struct ir_fresh_run *ir_fresh_start(struct ir_freshness *profile, const struct ir_term *certificate, const struct ir_term *strategy)
{
	const struct ir_term *head, *log, *fields[2];
	if (!ir_spine(strategy, 1, &head, &log) || head != profile->strategy) return NULL;
	struct ir_fresh_run *run = ir_calloc(1, sizeof(*run));
	if (!run) return NULL;
	*run = (struct ir_fresh_run){.profile = profile, .replaying = 1};
	run->source = (struct ir_identity_source){run, create, mark, finish};
	struct ir_table seen = {0}; int valid = 0;
	if (!input_objects(certificate, &seen)) goto done;
	while (log != profile->empty) {
		struct ir_entry *prior = ir_table_find(&seen, log, NULL, 3);
		if ((prior && prior->first) || !ir_spine(log, 2, &head, fields) || head != profile->entry ||
			fields[0]->kind != IR_REFERENCE) goto done;
		const struct ir_object *object = fields[0]->as.reference;
		prior = ir_table_find(&seen, object, NULL, 1);
		if (prior && prior->first) goto done;
		prior = ir_table_find(&seen, object, NULL, 2);
		if ((prior && prior->first) || !ir_table_put(&seen, object, NULL, 2, log) || !ir_table_put(&seen, log, NULL, 3, log) ||
			!ir_reserve((void **)&run->events, &run->capacity, run->count + 1, sizeof(*run->events))) goto done;
		run->events[run->count++] = object; log = fields[1];
	}
	run->input_count = run->count; valid = 1;
done:
	free(seen.entries);
	if (!valid) { ir_fresh_destroy(run); return NULL; }
	return run;
}

void ir_fresh_destroy(struct ir_fresh_run *run) { if (run) { free(run->events); free(run); } }
const struct ir_identity_source *ir_fresh_source(struct ir_fresh_run *run) { return run ? &run->source : NULL; }
int ir_fresh_invalid(const struct ir_fresh_run *run) { return run && run->invalid; }
int ir_fresh_ready(struct ir_fresh_run *run)
{
	if (!run || run->invalid || run->cursor != run->input_count) return 0;
	run->replaying = 0; return 1;
}

const struct ir_term *ir_fresh_snapshot(struct ir_fresh_run *run)
{
	if (run->invalid || run->depth) return NULL;
	struct ir_graph *graph = run->profile->language->graph;
	const struct ir_term *log = run->profile->empty;
	for (size_t i = run->cursor; log && i; --i) {
		const struct ir_term *reference = ir_reference(graph, run->events[i - 1]);
		const struct ir_term *entry = reference ? ir_application(graph, run->profile->entry, reference) : NULL;
		log = entry ? ir_application(graph, entry, log) : NULL;
	}
	return log ? ir_application(graph, run->profile->strategy, log) : NULL;
}
