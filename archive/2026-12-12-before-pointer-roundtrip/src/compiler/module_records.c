#include "module.h"
#include "store.h"

#include <stdlib.h>
#include <string.h>

void ir_module_init(struct ir_module *module, struct ir_pi *pi) { *module = (struct ir_module){.pi = pi}; }
void ir_module_destroy(struct ir_module *module)
{
	ir_namespace_destroy(&module->names); ir_namespace_destroy(&module->identities);
	free(module->statements); free(module->dependencies);
	ir_source_view_destroy(&module->source);
	*module = (struct ir_module){0};
}

const struct ir_term *ir_module_export(const struct ir_module *module, const char *name, size_t length)
{
	for (size_t i = module->count; i; --i) {
		const struct ir_statement *statement = &module->statements[i - 1];
		if (statement->kind == IR_DEFINITION && strlen(statement->name) == length && !memcmp(statement->name, name, length))
			return statement->term;
	}
	return NULL;
}

int ir_module_emit(struct ir_module *module, struct ir_table *assurances, enum ir_statement_kind kind,
	const char *name, const struct ir_term *term, const struct ir_term *type)
{
	if (kind == IR_ASSURANCE && assurances) {
		struct ir_entry *prior = ir_table_find(assurances, term, type, 0);
		if (prior && prior->first) return 1;
		if (!ir_table_put(assurances, term, type, 0, term)) return 0;
	}
	if (!ir_reserve((void **)&module->statements, &module->capacity, module->count + 1, sizeof(*module->statements))) return 0;
	module->statements[module->count++] = (struct ir_statement){kind, name, term, type};
	return 1;
}

int ir_module_source_matches(const struct ir_module *module)
{
	if (!module || !ir_source_view_valid(&module->source)) return 0;
	size_t cursor = 0;
	for (size_t i = 0; i < module->source.item_count; ++i) {
		const struct ir_source_item *item = &module->source.items[i];
		if (item->kind == IR_SOURCE_IMPORT) continue;
		while (cursor < module->count && (module->statements[cursor].kind == IR_REQUIRED ||
			module->statements[cursor].kind == IR_ASSURANCE)) ++cursor;
		if (cursor == module->count) return 0;
		const struct ir_statement *statement = &module->statements[cursor++];
		int definition = item->kind == IR_SOURCE_DEFINITION;
		if (statement->kind != (definition ? IR_DEFINITION : IR_EXPECTATION)) return 0;
		if (definition && strcmp(statement->name, module->source.tokens[item->name].text)) return 0;
		if (module->artifact && !item->result) return 0;
		if (statement->term != (item->result ? item->result : item->term)) return 0;
		if (!item->result && !definition && statement->type != item->type) return 0;
	}
	for (; cursor < module->count; ++cursor)
		if (module->statements[cursor].kind == IR_DEFINITION || module->statements[cursor].kind == IR_EXPECTATION) return 0;
	return 1;
}
