#include "source_result.h"
#include "memory.h"
#include "store.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct change { const struct ir_term *after; const struct change *next; };
struct projection {
	struct ir_rewriter *rewriter;
	struct ir_graph *scratch;
	struct ir_table changes, confirmations;
};

static int named_failure(const struct ir_module *module, struct ir_diagnostic *diagnostic,
	const char *prefix, const char *name)
{
	if (!name) name = "<expectation>";
	size_t first = strlen(prefix), second = strlen(name);
	char *message = second <= SIZE_MAX - first - 1
		? ir_graph_allocate(module->pi->language->graph, first + second + 1) : NULL;
	if (!message) diagnostic->message = "source projection diagnostic allocation failure";
	else {
		memcpy(message, prefix, first); memcpy(message + first, name, second + 1);
		diagnostic->message = message;
	}
	return 0;
}

static const struct ir_term *typed_key(struct ir_inferred *inferred, const struct ir_term *term)
{
	struct ir_sequent sequent;
	return ir_inferred_view(inferred, term, NULL, &sequent) ? ir_sequent_term(inferred->verifier, &sequent) : NULL;
}

static int collect(struct projection *projection, const struct ir_module *module)
{
	struct ir_rewriter *rewriter = projection->rewriter;
	for (size_t i = 0; i < module->count; ++i) {
		const struct ir_statement *statement = &module->statements[i];
		struct ir_sequent record;
		const struct ir_term *before, *after, *confirmation;
		if (statement->kind != IR_REQUIRED ||
			!ir_inferred_view(rewriter->inferred, statement->term, NULL, &record) ||
			!ir_rewrite_view(rewriter, &record, &before, &after, &confirmation)) continue;
		const char *name;
		if (!ir_rewrite_selectors(rewriter, &record, &name, NULL)) return 0;
		const struct ir_term *selector = ir_label(rewriter->scalars, IR_LABEL_REWRITE, name, strlen(name));
		before = typed_key(rewriter->inferred, before); after = typed_key(rewriter->inferred, after);
		confirmation = typed_key(rewriter->inferred, confirmation);
		if (!selector || !before || !after || !confirmation) return 0;
		struct ir_entry *entry = ir_table_find(&projection->changes, before, selector, 0);
		struct change *change = ir_graph_allocate(projection->scratch, sizeof(*change));
		if (!change) return 0;
		*change = (struct change){after, entry && entry->first ? entry->value : NULL};
		if (!ir_table_put(&projection->changes, before, selector, 0, change) ||
			!ir_table_put(&projection->confirmations, confirmation, NULL, 0, confirmation)) return 0;
	}
	return 1;
}

static int connected(struct projection *projection, const char *name,
	const struct ir_term *original, const struct ir_term *current)
{
	struct ir_rewriter *rewriter = projection->rewriter;
	original = typed_key(rewriter->inferred, original); current = typed_key(rewriter->inferred, current);
	if (!original || !current) return 0;
	if (original == current) return 1;
	const struct ir_term *selector = ir_label(rewriter->scalars, IR_LABEL_REWRITE, name, strlen(name));
	const struct ir_term **stack = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table seen = {0}; int result = 0;
	if (!selector || !ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = original;
	while (count) {
		const struct ir_term *key = stack[--count];
		if (key == current) { result = 1; break; }
		struct ir_entry *old = ir_table_find(&seen, key, NULL, 0);
		if (old && old->first) continue;
		if (!ir_table_put(&seen, key, NULL, 0, key)) goto done;
		struct ir_entry *entry = ir_table_find(&projection->changes, key, selector, 0);
		const struct change *change = entry && entry->first ? entry->value : NULL;
		for (; change; change = change->next) {
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = change->after;
		}
	}
done:
	free(stack); free(seen.entries); return result;
}

static int generated(struct projection *projection, const struct ir_statement *statement)
{
	if (statement->kind != IR_DEFINITION) return 0;
	const struct ir_term *key = typed_key(projection->rewriter->inferred, statement->term);
	struct ir_entry *entry = key ? ir_table_find(&projection->confirmations, key, NULL, 0) : NULL;
	return entry && entry->first;
}

static int project(struct projection *projection, const struct ir_module *module, struct ir_module *source,
	struct ir_diagnostic *diagnostic)
{
	/* Dependency facts precede the module's authored rows. Match from the
	 * local end so identical imported/authored assertions keep their scopes. */
	size_t cursor = module->count;
	for (size_t i = module->source.item_count; i; --i) {
		const struct ir_source_item *item = &module->source.items[i - 1];
		if (item->kind == IR_SOURCE_IMPORT) continue;
		int definition = item->kind == IR_SOURCE_DEFINITION;
		const char *name = definition ? module->source.tokens[item->name].text : NULL;
		const struct ir_statement *statement = NULL;
		while (cursor) {
			statement = &module->statements[--cursor];
			if (statement->kind == IR_ASSURANCE || statement->kind == IR_REQUIRED) continue;
			if (definition && statement->kind == IR_DEFINITION && !strcmp(name, statement->name)) break;
			if (!definition && statement->kind == IR_EXPECTATION) break;
			if (!generated(projection, statement)) return named_failure(module, diagnostic,
				"source/result correspondence is unproven for root: ", statement->name ? statement->name : name);
			statement = NULL;
		}
		if (!statement || !item->result || statement->kind != (definition ? IR_DEFINITION : IR_EXPECTATION))
			return named_failure(module, diagnostic, "source/result correspondence is unproven for root: ", name);
		if (definition ? !connected(projection, name, item->result, statement->term) : item->result != statement->term)
			return named_failure(module, diagnostic, "source/result correspondence is unproven for root: ", name);
		struct ir_sequent original;
		if (!ir_inferred_view(projection->rewriter->inferred, item->result, NULL, &original) ||
			!ir_module_emit(source, NULL, definition ? IR_DEFINITION : IR_EXPECTATION,
				name, item->result, definition ? NULL : original.classifier)) return 0;
	}
	while (cursor) {
		const struct ir_statement *statement = &module->statements[--cursor];
		if (statement->kind != IR_ASSURANCE && statement->kind != IR_REQUIRED &&
			statement->kind != IR_EXPECTATION && !generated(projection, statement))
			return named_failure(module, diagnostic, "source/result correspondence is unproven for root: ", statement->name);
	}
	for (size_t i = 0; i < source->count / 2; ++i) {
		struct ir_statement row = source->statements[i];
		source->statements[i] = source->statements[source->count - i - 1];
		source->statements[source->count - i - 1] = row;
	}
	return 1;
}

int ir_source_result_save(struct ir_rewriter *rewriter, const struct ir_module *module,
	const char *path, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (module && module->pi && module->artifact && !module->source.present) {
		for (size_t i = 0; i < module->count; ++i)
			if (module->statements[i].kind == IR_DEFINITION)
				return named_failure(module, diagnostic, "source presentation is unavailable for root: ", module->statements[i].name);
	}
	if (!module || !module->source.present || !module->artifact)
		return ir_module_source_save(path, module, diagnostic);
	if (!rewriter || !module->pi || module->pi->language != rewriter->inferred->verifier->language ||
		!ir_source_view_valid(&module->source)) { diagnostic->message = "invalid native source projection"; return 0; }
	struct projection projection = {.rewriter = rewriter, .scratch = ir_graph_create()};
	struct ir_module source; ir_module_init(&source, module->pi); source.artifact = 1;
	struct ir_module_statement *statements = NULL; size_t count = 0;
	struct ir_verification *verification = NULL; int result = 0;
	if (!projection.scratch || !collect(&projection, module) || !project(&projection, module, &source, diagnostic)) goto done;
	struct ir_inferred *inferred = rewriter->inferred;
	struct ir_verifier *verifier = inferred->verifier;
	const struct ir_term *guard = verifier->proof_empty_context;
	if (!ir_module_statements(module, &count, &statements, diagnostic)) goto done;
	for (size_t i = 0; guard && i < count; ++i) {
		const struct ir_statement *statement = statements[i].statement;
		guard = ir_inferred_require(inferred, statement, guard);
	}
	for (size_t i = 0; guard && i < module->source.item_count; ++i) {
		const struct ir_statement anchor = {.kind = IR_REQUIRED, .term = module->source.items[i].result};
		guard = ir_inferred_require(inferred, &anchor, guard);
	}
	verification = guard ? ir_verification_start(verifier, guard) : NULL;
	if (!verification) goto done;
	enum ir_compute_status status = ir_verification_advance(verification, UINT64_MAX);
	if (status != IR_COMPUTE_DONE) {
		diagnostic->message = status == IR_COMPUTE_FAULT ? "source result checking operational failure" :
			status == IR_COMPUTE_BLOCKED ? "source result checking blocked" : "source result evidence rejected";
		goto done;
	}
	/* The temporary module is only a projection for printing. Its source view
	 * is borrowed; no reconstructed native module is published or trusted. */
	source.source = module->source;
	result = ir_module_source_save(path, &source, diagnostic);
	source.source = (struct ir_source_view){0};
done:
	ir_verification_destroy(verification); free(statements); ir_module_destroy(&source);
	free(projection.changes.entries); free(projection.confirmations.entries); ir_graph_destroy(projection.scratch);
	if (!result && !diagnostic->message) diagnostic->message = "source/result association lacks checked reduction evidence or allocation failed";
	return result;
}
