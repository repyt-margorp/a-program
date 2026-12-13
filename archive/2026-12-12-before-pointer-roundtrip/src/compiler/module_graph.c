#include "module_graph.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int error(struct ir_module_graph *out, const char *message)
{
	out->diagnostic->message = message;
	return 0;
}

static int variable(struct ir_module_graph *out, const struct ir_object *object)
{
	struct ir_entry *old = ir_table_find(&out->binders, object, NULL, 0);
	if (old && old->first) return 1;
	struct ir_graph_binder *binder = ir_graph_allocate(out->scratch, sizeof(*binder));
	if (!binder || !ir_reserve((void **)&out->variables, &out->variable_capacity,
		out->variable_count + 1, sizeof(*out->variables))) return 0;
	*binder = (struct ir_graph_binder){object, out->variable_count};
	out->variables[out->variable_count++] = binder;
	return ir_table_put(&out->binders, object, NULL, 0, binder);
}

static int prepare_object(struct ir_module_graph *out, const struct ir_language *language,
	const struct ir_object *object)
{
	struct ir_entry *old = ir_table_find(&out->objects, object, NULL, 0);
	if (old && old->first) return 1;
	const struct ir_codec *codec = ir_language_codec_for(language, object);
	if (!codec) return error(out, "unregistered object codec");
	char *literal = NULL;
	int encoded = codec->encode(codec->state, object, &literal);
	if (!encoded || !literal || !ir_identifier(literal, strlen(literal))) {
		free(literal); return error(out, "invalid object payload encoding");
	}
	struct ir_graph_object *record = ir_graph_allocate(out->scratch, sizeof(*record));
	if (!record || !ir_reserve((void **)&out->records, &out->record_capacity,
		out->record_count + 1, sizeof(*out->records)) ||
		!ir_table_put(&out->objects, object, NULL, 0, record)) { free(literal); return 0; }
	*record = (struct ir_graph_object){object, codec, literal, out->record_count};
	out->records[out->record_count++] = record;
	return 1;
}

struct term_frame { const struct ir_term *term; unsigned next; };

static int collect_term(struct ir_module_graph *out, const struct ir_term *term)
{
	if (!term) return 1;
	struct ir_entry *prior = ir_table_find(&out->terms, term, NULL, 0);
	if (prior && prior->first) {
		const struct ir_graph_node *node = prior->value;
		return node->state == 2 ? 1 : error(out, "cyclic Core graph");
	}
	struct term_frame *stack = NULL;
	size_t count = 0, capacity = 0;
	int result = 0;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct term_frame){term, 0};
	while (count) {
		struct term_frame *frame = &stack[count - 1];
		term = frame->term;
		struct ir_entry *entry = ir_table_find(&out->terms, term, NULL, 0);
		struct ir_graph_node *node = entry && entry->first ? (struct ir_graph_node *)entry->value : NULL;
		if (!frame->next) {
			if (node) {
				if (node->state == 1) { error(out, "cyclic Core graph"); goto done; }
				--count; continue;
			}
			node = ir_graph_allocate(out->scratch, sizeof(*node));
			if (!node) goto done;
			*node = (struct ir_graph_node){.term = term, .state = 1};
			if (!ir_table_put(&out->terms, term, NULL, 0, node)) goto done;
			if (term->kind == IR_LAMBDA && !variable(out, term->as.lambda.binder)) goto done;
			if (term->kind == IR_REFERENCE && term->as.reference->kind == IR_BINDER && !variable(out, term->as.reference)) goto done;
		}
		const struct ir_term *child = NULL;
		if (term->kind == IR_LAMBDA && !frame->next) child = term->as.lambda.body;
		if (term->kind == IR_APPLICATION && frame->next < 2)
			child = frame->next ? term->as.application.argument : term->as.application.function;
		++frame->next;
		if (child) {
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct term_frame){child, 0};
			continue;
		}
		if (!ir_reserve((void **)&out->nodes, &out->capacity, out->count + 1, sizeof(*out->nodes))) goto done;
		node->id = out->count; node->state = 2;
		out->nodes[out->count++] = node;
		--count;
	}
	result = 1;
done:
	free(stack);
	return result;
}

struct module_frame { const struct ir_module *module; size_t next; int entered; };

static int collect_source_term(void *state, const struct ir_term *term)
{
	return collect_term(state, term);
}

int ir_module_graph_collect(struct ir_module_graph *out, const struct ir_module *root)
{
	struct module_frame *stack = NULL;
	size_t count = 0, capacity = 0;
	int result = 0;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct module_frame){.module = root};
	while (count) {
		struct module_frame *frame = &stack[count - 1];
		const struct ir_module *module = frame->module;
		if (!module->pi || module->pi->language != root->pi->language) { error(out, "incompatible module reference namespace"); goto done; }
		struct ir_entry *entry = ir_table_find(&out->modules, module, NULL, 0);
		struct ir_graph_module *record = entry && entry->first ? (struct ir_graph_module *)entry->value : NULL;
		if (!frame->entered) {
			if (record) {
				if (record->state == 1) { error(out, "cyclic module dependencies"); goto done; }
				--count; continue;
			}
			record = ir_graph_allocate(out->scratch, sizeof(*record));
			if (!record || !ir_table_put(&out->modules, module, NULL, 0, record)) goto done;
			*record = (struct ir_graph_module){.module = module, .state = 1}; frame->entered = 1;
		}
		if (frame->next < module->dependency_count) {
			const struct ir_module *dependency = module->dependencies[frame->next++];
			if (!dependency || !ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct module_frame){.module = dependency};
			continue;
		}
		if (out->visit || out->include_source) {
			int (*visit)(void *, const struct ir_term *) = out->visit ? out->visit : collect_source_term;
			void *work = out->visit ? out->visit_state : out;
			if (out->include_source && module->source.present && !ir_source_view_valid(&module->source)) {
				error(out, "invalid source presentation"); goto done;
			}
			if (!ir_source_view_roots(&module->source, visit, work)) goto done;
			if (out->visit || !module->artifact) {
				const struct ir_namespace *spaces[] = {&module->names, &module->identities};
				for (size_t i = 0; i < 2; ++i)
					for (size_t j = 0; j < spaces[i]->count; ++j)
						if (!visit(work, spaces[i]->items[j].term)) goto done;
			}
		}
		size_t source_index = 0;
		int source_linked = !out->visit && module->source.present && ir_module_source_matches(module);
		for (size_t i = 0; i < module->count; ++i) {
			const struct ir_statement *statement = &module->statements[i];
			if (out->visit) {
				if (!out->visit(out->visit_state, statement->term) || !out->visit(out->visit_state, statement->type)) goto done;
				continue;
			}
			if ((statement->kind == IR_EXPECTATION || statement->kind == IR_ASSURANCE) && !statement->type) {
				error(out, "statement classifier is missing"); goto done;
			}
			if (!collect_term(out, statement->term) || !collect_term(out, statement->type) ||
				!ir_reserve((void **)&out->statements, &out->statement_capacity,
				out->statement_count + 1, sizeof(*out->statements))) goto done;
			const struct ir_term *origin = NULL;
			if (source_linked && (statement->kind == IR_DEFINITION || statement->kind == IR_EXPECTATION)) {
				while (source_index < module->source.item_count && module->source.items[source_index].kind == IR_SOURCE_IMPORT) ++source_index;
				const struct ir_source_item *item = &module->source.items[source_index++];
				if (statement->kind == IR_DEFINITION) origin = module->source.tokens[item->name].origin;
			}
			out->statements[out->statement_count++] = (struct ir_module_statement){statement, module != root, module->artifact, origin};
		}
		if (!ir_reserve((void **)&out->module_records, &out->module_capacity,
			out->module_count + 1, sizeof(*out->module_records))) goto done;
		record->id = out->module_count; record->state = 2;
		out->module_records[out->module_count++] = record;
		--count;
	}
	result = 1;
done:
	free(stack);
	return result;
}

void ir_module_graph_destroy(struct ir_module_graph *out)
{
	free(out->nodes); free(out->variables); free(out->statements);
	for (size_t i = 0; i < out->record_count; ++i) free(out->records[i]->literal);
	free(out->records);
	free(out->module_records);
	free(out->terms.entries); free(out->binders.entries); free(out->objects.entries); free(out->modules.entries);
	ir_graph_destroy(out->scratch);
	*out = (struct ir_module_graph){0};
}

int ir_module_visit_roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	const struct ir_module *module = state;
	if (!module || !module->pi || !visit) return 0;
	struct ir_diagnostic diagnostic = {0};
	struct ir_module_graph out = {.scratch = ir_graph_create(), .diagnostic = &diagnostic, .visit = visit, .visit_state = work};
	int result = out.scratch && ir_module_graph_collect(&out, module);
	ir_module_graph_destroy(&out); return result;
}

int ir_module_statements(const struct ir_module *module, size_t *count,
	struct ir_module_statement **statements, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0};
	if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!module || !module->pi || !count || !statements) return 0;
	struct ir_module_graph out = {.scratch = ir_graph_create(), .diagnostic = diagnostic};
	int result = out.scratch && ir_module_graph_collect(&out, module);
	if (result) {
		*count = out.statement_count; *statements = out.statements; out.statements = NULL;
	} else if (!diagnostic->message) diagnostic->message = "module traversal failure";
	ir_module_graph_destroy(&out); return result;
}

size_t ir_module_graph_term_id(const struct ir_module_graph *out, const struct ir_term *term)
{
	const struct ir_entry *entry = term ? ir_table_find(&out->terms, term, NULL, 0) : NULL;
	return entry && entry->first ? ((const struct ir_graph_node *)entry->value)->id : SIZE_MAX;
}

size_t ir_module_graph_binder_id(const struct ir_module_graph *out, const struct ir_object *binder)
{
	const struct ir_entry *entry = binder ? ir_table_find(&out->binders, binder, NULL, 0) : NULL;
	return entry && entry->first ? ((const struct ir_graph_binder *)entry->value)->id : SIZE_MAX;
}

size_t ir_module_graph_module_id(const struct ir_module_graph *out, const struct ir_module *module)
{
	const struct ir_entry *entry = module ? ir_table_find(&out->modules, module, NULL, 0) : NULL;
	return entry && entry->first ? ((const struct ir_graph_module *)entry->value)->id : SIZE_MAX;
}

int ir_module_graph_prepare(struct ir_module_graph *out, const struct ir_language *language)
{
	for (size_t i = 0; i < out->variable_count; ++i) {
		const struct ir_object *object = out->variables[i]->object;
		if ((object->owner || object->payload) && !prepare_object(out, language, object)) return 0;
	}
	for (size_t i = 0; i < out->count; ++i) {
		const struct ir_term *term = out->nodes[i]->term;
		if (term->kind == IR_REFERENCE && term->as.reference->kind == IR_SEMANTIC && !ir_language_name(language, term->as.reference)) {
			if (!prepare_object(out, language, term->as.reference)) return 0;
		}
	}
	return 1;
}
