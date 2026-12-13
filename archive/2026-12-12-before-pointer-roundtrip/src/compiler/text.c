#include "module.h"
#include "module_graph.h"
#include "file.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int ir_module_write(FILE *file, const struct ir_module *module, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0};
	if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!file || !module || !module->pi) return 0;
	struct ir_module_graph out = {.scratch = ir_graph_create(), .diagnostic = diagnostic};
	int result = 0;
	if (!out.scratch || !ir_module_graph_collect(&out, module)) goto done;
	const struct ir_language *language = module->pi->language;
	if (!ir_module_graph_prepare(&out, language)) goto done;
	char prefix[48];
	for (size_t nonce = 0;; ++nonce) {
		int length = snprintf(prefix, sizeof(prefix), "_ir%zu_", nonce);
		if (length < 0 || (size_t)length >= sizeof(prefix)) goto done;
		int collision = 0;
		for (size_t i = 0; i < out.statement_count; ++i) {
			const char *name = out.statements[i].statement->name;
			if (name && !strncmp(name, prefix, (size_t)length)) collision = 1;
		}
		if (!collision) break;
		if (nonce == SIZE_MAX) goto done;
	}
	if (fprintf(file, "#artifact v1;\n") < 0) goto done;
	for (size_t i = 0; i < out.variable_count; ++i) {
		struct ir_entry *entry = ir_table_find(&out.objects, out.variables[i]->object, NULL, 0);
		if (entry && entry->first) {
			const struct ir_graph_object *record = entry->value;
			if (fprintf(file, "#object %sb%zu #%s %s;\n", prefix, i, record->codec->name, record->literal) < 0) goto done;
		} else if (fprintf(file, "#binder %sb%zu;\n", prefix, i) < 0) goto done;
	}
	for (size_t i = 0; i < out.record_count; ++i) {
		const struct ir_graph_object *record = out.records[i];
		if (record->object->kind == IR_SEMANTIC &&
			fprintf(file, "#object %so%zu #%s %s;\n", prefix, i, record->codec->name, record->literal) < 0) goto done;
	}
	for (size_t i = 0; i < out.count; ++i) {
		const struct ir_term *term = out.nodes[i]->term;
		if (fprintf(file, "%st%zu := ", prefix, i) < 0) goto done;
		if (term->kind == IR_REFERENCE) {
			const struct ir_object *object = term->as.reference;
			if (object->kind == IR_BINDER) fprintf(file, "%sb%zu", prefix, ir_module_graph_binder_id(&out, object));
			else {
				const char *name = ir_language_name(language, object);
				if (name) fprintf(file, "#%s", name);
				else {
					const struct ir_graph_object *record = ir_table_find(&out.objects, object, NULL, 0)->value;
					fprintf(file, "%so%zu", prefix, record->id);
				}
			}
		} else if (term->kind == IR_LAMBDA) {
			fprintf(file, "\\%sb%zu => %st%zu", prefix, ir_module_graph_binder_id(&out, term->as.lambda.binder),
				prefix, ir_module_graph_term_id(&out, term->as.lambda.body));
		} else {
			fprintf(file, "%st%zu %st%zu", prefix, ir_module_graph_term_id(&out, term->as.application.function),
				prefix, ir_module_graph_term_id(&out, term->as.application.argument));
		}
		if (fprintf(file, ";\n") < 0) goto done;
	}
	for (size_t i = 0; i < out.statement_count; ++i) {
		const struct ir_statement *statement = out.statements[i].statement;
		if (statement->kind == IR_EXPECTATION || statement->kind == IR_ASSURANCE)
			fprintf(file, "%st%zu %s %st%zu;\n", prefix, ir_module_graph_term_id(&out, statement->term),
				statement->kind == IR_EXPECTATION ? "::" : ":::", prefix, ir_module_graph_term_id(&out, statement->type));
		else if (out.statements[i].required || statement->kind == IR_REQUIRED)
			fprintf(file, "#require %st%zu;\n", prefix, ir_module_graph_term_id(&out, statement->term));
		else fprintf(file, "#root %s %st%zu;\n", statement->name, prefix, ir_module_graph_term_id(&out, statement->term));
	}
	result = !ferror(file);
done:
	if (!result && !diagnostic->message) diagnostic->message = "allocation or output failure";
	ir_module_graph_destroy(&out);
	return result;
}

static int write_text(FILE *file, const void *state, struct ir_diagnostic *diagnostic)
{
	return ir_module_write(file, state, diagnostic);
}

static int write_source(FILE *file, const void *state, struct ir_diagnostic *diagnostic)
{
	const struct ir_module *module = state;
	if (module && module->source.present && !ir_module_source_matches(module)) {
		diagnostic->message = "source/result association does not match module roots"; return 0;
	}
	if (module && module->source.present && !ir_module_source_check(module, diagnostic)) return 0;
	return ir_source_view_write(file, module ? &module->source : NULL, diagnostic);
}

int ir_module_save(const char *path, const struct ir_module *module, struct ir_diagnostic *diagnostic)
{
	return ir_file_save(path, module, write_text, diagnostic);
}

int ir_module_source_save(const char *path, const struct ir_module *module, struct ir_diagnostic *diagnostic)
{
	return ir_file_save(path, module, write_source, diagnostic);
}

int ir_module_load(struct ir_module *module, const char *path, size_t import_count,
	const struct ir_module *const *imports, struct ir_diagnostic *diagnostic)
{
	unsigned char *bytes = NULL; size_t size = 0;
	if (!ir_file_read(path, &bytes, &size, diagnostic)) return 0;
	int result = ir_module_read(module, (const char *)bytes, size, import_count, imports, diagnostic);
	free(bytes); return result;
}
