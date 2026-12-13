#include "elaboration_datatype.h"
#include "pattern.h"
#include "memory.h"
#include "store.h"

#include <stdlib.h>

static int present(struct ir_verifier *verifier, const struct ir_term *context,
	const struct ir_object *key)
{
	while (context != verifier->empty_context) {
		const struct ir_object *binder;
		if (!ir_context_view(verifier, context, &context, NULL, &binder)) return 0;
		if (binder == key) return 1;
	}
	return 0;
}

// Structural matching proposes a substitution. Ordinary native map rules
// check every dependent argument and the exact substituted schema judgement.
int ir_elaboration_datatype_specialize_reduce(struct ir_elaboration_datatype *adapter,
	struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	const struct ir_term *head, *a[5];
	if (!ir_spine(term, 5, &head, a) || head != adapter->specialize) return 0;
	if (!adapter->maps) return -1;
	struct ir_elaboration *source = adapter->source;
	struct ir_verifier *verifier = source->inferred->verifier;
	struct ir_sequent gamma, rows;
	if (!ir_inferred_view(source->inferred, a[0], NULL, &gamma)) { out->argument = 0; return 2; }
	if (!ir_inferred_view(source->inferred, a[4], NULL, &rows)) { out->argument = 4; return 2; }
	const struct ir_term *bound, *signature, *schemas;
	if (gamma.kind != IR_CONTEXT || rows.kind != IR_LOCAL ||
		!ir_datatype_schemas_type_view(adapter->rules, &rows, NULL) ||
		!ir_datatype_family_view(adapter->rules->data, a[2], NULL, &bound, &signature, &schemas)) return -1;
	const struct ir_object **keys = NULL, **holes = NULL;
	struct ir_binding *bindings = NULL;
	const struct ir_term **contexts = NULL;
	size_t count = 0, capacity = 0, hole_count = 0;
	int result = -2;
	const struct ir_term *cursor = rows.context;
	while (cursor != verifier->empty_context) {
		const struct ir_object *key;
		if (!ir_context_view(verifier, cursor, &cursor, NULL, &key)) { result = -1; goto done; }
		if (!ir_reserve((void **)&keys, &capacity, count + 1, sizeof(*keys))) goto done;
		keys[count++] = key;
	}
	if (!count) { result = -1; goto done; }
	if (count > SIZE_MAX / sizeof(*bindings) || count == SIZE_MAX / sizeof(*contexts)) goto done;
	holes = ir_malloc(count * sizeof(*holes));
	bindings = ir_calloc(count, sizeof(*bindings));
	contexts = ir_calloc(count + 1, sizeof(*contexts));
	if (!holes || !bindings || !contexts) goto done;
	for (size_t i = 0; i < count; ++i) if (!present(verifier, gamma.subject, keys[i])) {
		holes[hole_count] = keys[i];
		bindings[hole_count++] = (struct ir_binding){keys[i], NULL};
	}
	if (!hole_count) { result = -1; goto done; }
	const struct ir_term *class = ir_elaboration_apply(source, adapter->rules->schemas_class, 2,
		(const struct ir_term *[]){bound, signature});
	if (!class) goto done;
	int matched = ir_pattern_match(graph, rows.subject, schemas, hole_count, holes, bindings);
	if (matched == 1) matched = ir_pattern_match(graph, rows.classifier, class, hole_count, holes, bindings);
	if (matched != 1) { result = matched < 0 ? -2 : -1; goto done; }
	for (size_t i = 0; i < hole_count; ++i) if (!bindings[i].value) { result = -1; goto done; }
	contexts[count] = ir_elaboration_native(source, verifier->proof_context_of, 1, &a[4]);
	for (size_t i = count; contexts[i] && i; --i)
		contexts[i - 1] = ir_elaboration_native(source, verifier->proof_context_parent, 1, &contexts[i]);
	if (!contexts[0]) goto done;
	const struct ir_term *map = ir_elaboration_native(source, adapter->maps->proof_empty, 1, &a[0]);
	for (size_t i = 0; map && i < count; ++i) {
		const struct ir_object *key = keys[count - i - 1];
		const struct ir_term *value = NULL;
		for (size_t j = 0; j < hole_count; ++j) if (holes[j] == key) value = bindings[j].value;
		if (!value) value = ir_reference(graph, key);
		const struct ir_term *argument = value ? ir_elaboration_context(source, a[0], a[1], value) : NULL;
		argument = argument ? ir_elaboration_apply(source, source->as_value, 1, &argument) : NULL;
		map = argument ? ir_elaboration_native(source, adapter->maps->proof_extend, 3,
			(const struct ir_term *[]){map, contexts[i + 1], argument}) : NULL;
	}
	const struct ir_term *substituted = map ? ir_elaboration_native(source, adapter->maps->proof_substitute, 2,
		(const struct ir_term *[]){a[4], map}) : NULL;
	substituted = substituted ? ir_elaboration_native(source, verifier->proof_claim, 5,
		(const struct ir_term *[]){substituted, verifier->sorts[IR_LOCAL], gamma.subject, schemas, class}) : NULL;
	/* The conditional adapter retains the complete producer claim. Planning
	 * need not recheck it; fresh native admission still checks that dependency. */
	out->term = substituted ? ir_elaboration_native(source, verifier->proof_require, 2,
		(const struct ir_term *[]){a[3], substituted}) : NULL;
	result = out->term ? 1 : -2;
done:
	free(keys); free(holes); free(bindings); free(contexts);
	return result;
}
