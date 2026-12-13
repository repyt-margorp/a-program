#include "source_view.h"
#include "module.h"
#include "module_graph.h"
#include "declaration.h"
#include "datatype.h"
#include "cbpv.h"
#include "hott.h"
#include "stage_symbols.h"
#include "memory.h"
#include "scalar.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct fixture {
	struct ir_graph *graph;
	struct ir_language language;
	struct ir_pi pi;
	struct ir_datatypes data;
	struct ir_cbpv cbpv;
	struct ir_hott hott;
	struct ir_scalars scalars;
	struct ir_module modules[3];
	struct ir_root_scope roots;
};

static int roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct fixture *f = state;
	for (size_t i = 0; i < f->language.intrinsics.count; ++i)
		if (!visit(work, f->language.intrinsics.items[i].term)) return 0;
	for (size_t i = 0; i < 3; ++i)
		if (!ir_module_visit_roots(&f->modules[i], visit, work)) return 0;
	return 1;
}

static void init(struct fixture *f)
{
	*f = (struct fixture){.graph = ir_graph_create()}; assert(f->graph);
	ir_language_init(&f->language, f->graph);
	assert(ir_scalars_init(&f->scalars, &f->language) && ir_declarations_init(&f->language) && ir_datatypes_init(&f->data, &f->language) &&
		ir_stage_symbols_init(&f->language) && ir_pi_init(&f->pi, &f->language) &&
		ir_cbpv_init(&f->cbpv, &f->language) && ir_hott_init(&f->hott, &f->language));
	for (size_t i = 0; i < 3; ++i) ir_module_init(&f->modules[i], &f->pi);
	assert(ir_graph_roots_begin(f->graph, &f->roots, f, roots));
}

static void destroy(struct fixture *f)
{
	ir_graph_roots_end(&f->roots);
	for (size_t i = 0; i < 3; ++i) ir_module_destroy(&f->modules[i]);
	ir_hott_destroy(&f->hott); ir_language_destroy(&f->language); ir_graph_destroy(f->graph);
}

static void read_source(struct ir_module *module, const char *text,
	size_t count, const struct ir_module *const *imports)
{
	struct ir_diagnostic d;
	if (!ir_module_read(module, text, strlen(text), count, imports, &d)) {
		fprintf(stderr, "%zu:%zu: %s\n", d.line, d.column, d.message); abort();
	}
	assert(ir_source_view_valid(&module->source));
	assert(ir_module_source_check(module, &d));
}

static char *write_source(const struct ir_source_view *source)
{
	struct ir_diagnostic d; FILE *file = tmpfile(); assert(file);
	assert(ir_source_view_write(file, source, &d));
	long length = ftell(file); assert(length >= 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)length + 1); assert(text);
	assert(fread(text, 1, (size_t)length, file) == (size_t)length && !fclose(file));
	text[length] = 0;
	assert(!strstr(text, "#binder") && !strstr(text, "#object") && !strstr(text, "#artifact") && !strstr(text, ":::"));
	return text;
}

static const char nominal_source[] =
	"T1 := @{zero:*;one:*;}; T2 := @{zero:*;one:*;}; alias := T1; "
	"a := T1.one; b := T2.one; a :: T1; b :: T2;";

static void graph_image(const struct ir_module *module)
{
	struct ir_diagnostic d = {0};
	struct ir_module_graph image = {.scratch = ir_graph_create(), .diagnostic = &d, .include_source = 1};
	assert(image.scratch && ir_module_graph_collect(&image, module) && ir_module_graph_prepare(&image, module->pi->language));
	assert(image.module_count == module->dependency_count + 1);
	for (size_t i = 0; i < image.module_count; ++i) {
		const struct ir_module *m = image.module_records[i]->module;
		assert(ir_module_graph_module_id(&image, m) == i);
		for (size_t j = 0; j < m->dependency_count; ++j)
			assert(ir_module_graph_module_id(&image, m->dependencies[j]) < i);
		for (size_t j = 0; j < m->source.count; ++j)
			if (m->source.tokens[j].resolved) assert(ir_module_graph_term_id(&image, m->source.tokens[j].resolved) != SIZE_MAX);
		for (size_t j = 0; j < m->source.count; ++j)
			if (m->source.tokens[j].origin) assert(ir_module_graph_term_id(&image, m->source.tokens[j].origin) != SIZE_MAX);
	}
	for (size_t i = 0; i < image.count; ++i) {
		const struct ir_term *term = image.nodes[i]->term;
		assert(ir_module_graph_term_id(&image, term) == i);
		if (term->kind == IR_LAMBDA) {
			assert(ir_module_graph_binder_id(&image, term->as.lambda.binder) != SIZE_MAX);
			assert(ir_module_graph_term_id(&image, term->as.lambda.body) < i);
		} else if (term->kind == IR_APPLICATION) {
			assert(ir_module_graph_term_id(&image, term->as.application.function) < i);
			assert(ir_module_graph_term_id(&image, term->as.application.argument) < i);
		}
	}
	assert(ir_module_graph_term_id(&image, NULL) == SIZE_MAX);
	ir_module_graph_destroy(&image);
}

static void nominal_cycles(void)
{
	char *text = NULL;
	for (size_t cycle = 0; cycle < 4; ++cycle) {
		struct fixture f; init(&f);
		struct ir_module *m = &f.modules[0];
		read_source(m, text ? text : nominal_source, 0, NULL);
		const struct ir_term *t1 = ir_module_export(m, "T1", 2), *t2 = ir_module_export(m, "T2", 2);
		assert(t1 && t2 && t1 != t2 && ir_alpha_equal(t1, t2) == 0);
		assert(ir_module_export(m, "alias", 5) == t1 && m->count == 7 && m->source.item_count == 7);
		assert(m->statements[5].term == ir_module_export(m, "a", 1) && m->statements[5].type == t1);
		assert(m->statements[6].term == ir_module_export(m, "b", 1) && m->statements[6].type == t2);
		const struct ir_term *seals[2] = {0}; size_t count = 0;
		for (size_t i = 0; i < m->source.count; ++i)
			if (m->source.tokens[i].role == IR_SOURCE_NOMINAL) {
				assert(count < 2 && ir_declaration_view(m->source.tokens[i].resolved));
				seals[count++] = m->source.tokens[i].resolved;
			}
		assert(count == 2 && seals[0] != seals[1]);
		graph_image(m);
		char *next = write_source(&m->source);
		if (text) assert(!strcmp(text, next));
		free(text); text = next;
		destroy(&f);
	}
	free(text);
}

static void construction_origins(void)
{
	struct fixture f; init(&f);
	struct ir_module *m = &f.modules[0];
	read_source(m, "f:=\\A:@=>A;alias:=f;other:=\\A:@=>A;G:=@f;", 0, NULL);
	const struct ir_term *first = m->source.tokens[m->source.items[0].name].origin;
	assert(first && first == m->source.tokens[m->source.items[1].name].origin);
	assert(first != m->source.tokens[m->source.items[2].name].origin);
	size_t lambdas[2], count = 0;
	for (size_t i = 0; i < m->source.count; ++i)
		if (m->source.tokens[i].kind == '\\') { assert(count < 2); lambdas[count++] = i; }
	assert(count == 2);
	struct ir_source_token *second = &m->source.tokens[lambdas[1]];
	const struct ir_term *saved = second->origin;
	second->origin = first;
	struct ir_diagnostic d;
	assert(ir_source_view_valid(&m->source) && !ir_module_source_check(m, &d));
	second->origin = saved;
	struct ir_source_token *alias = &m->source.tokens[m->source.items[1].name];
	alias->origin = saved;
	assert(ir_source_view_valid(&m->source) && !ir_module_source_check(m, &d));
	alias->origin = first;
	assert(ir_module_source_check(m, &d)); graph_image(m);
	destroy(&f);
}

static void scopes_and_imports(void)
{
	struct fixture f; init(&f);
	struct ir_module *provider = &f.modules[0], *consumer = &f.modules[1], *again = &f.modules[2];
	read_source(provider, "id := \\A:@ => \\x:A => x;", 0, NULL);
	const struct ir_module *imports[] = {provider};
	read_source(consumer, "#import id; a:=id; b:=id; f:=\\A:@ => \\A:A => A; f::(A:@)->A->A;", 1, imports);
	assert(consumer->count == 4 && consumer->source.item_count == 5);
	assert(consumer->source.items[0].kind == IR_SOURCE_IMPORT);
	assert(ir_module_export(consumer, "a", 1) == ir_module_export(provider, "id", 2));
	assert(ir_module_export(consumer, "a", 1) == ir_module_export(consumer, "b", 1));
	const struct ir_source_item *item = &consumer->source.items[3];
	size_t binders[2], count = 0, references = 0;
	for (size_t i = item->first; i < item->first + item->count; ++i) {
		const struct ir_source_token *token = &consumer->source.tokens[i];
		if (token->kind != IR_SOURCE_IDENT || strcmp(token->text, "A")) continue;
		if (token->role == IR_SOURCE_BINDER) { assert(count < 2); binders[count++] = i; }
		if (token->role == IR_SOURCE_REFERENCE) {
			assert(token->binding == binders[references++]);
		}
	}
	assert(count == 2 && references == 2);
	char *text = write_source(&consumer->source);
	read_source(again, text, 1, imports); free(text);
	assert(ir_alpha_equal(ir_module_export(consumer, "f", 1), ir_module_export(again, "f", 1)) == 1);
	assert(ir_module_export(again, "a", 1) == ir_module_export(provider, "id", 2));
	graph_image(consumer);
	/* Presentation is a GC owner even when executable roots are unavailable. */
	ir_namespace_destroy(&consumer->names); consumer->count = 0;
	graph_image(consumer);
	assert(ir_graph_collect(f.graph, 0, NULL));
	for (size_t i = 0; i < consumer->source.count; ++i)
		if (consumer->source.tokens[i].resolved) assert(ir_graph_owns(f.graph, consumer->source.tokens[i].resolved));
	text = write_source(&consumer->source); free(text);
	destroy(&f);
}

static size_t allocation_fault(size_t after)
{
	struct fixture f; init(&f);
	struct ir_module *m = &f.modules[0];
	read_source(m, "sentinel := @;", 0, NULL);
	const struct ir_term *sentinel = ir_module_export(m, "sentinel", 8);
	char *prior = write_source(&m->source);
	struct ir_diagnostic d; struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_module_read(m, nominal_source, strlen(nominal_source), 0, NULL, &d);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result && !failed);
	else {
		assert(!result && failed && d.message && ir_module_export(m, "sentinel", 8) == sentinel);
		char *preserved = write_source(&m->source); assert(!strcmp(prior, preserved)); free(preserved);
		read_source(m, nominal_source, 0, NULL);
	}
	free(prior); destroy(&f); return memory.attempts;
}

static size_t validation_fault(size_t after)
{
	struct fixture f; init(&f);
	struct ir_module *m = &f.modules[0]; read_source(m, nominal_source, 0, NULL);
	struct ir_source_token *tokens = m->source.tokens;
	const struct ir_term *original = ir_module_export(m, "T1", 2);
	struct ir_diagnostic d; struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_module_source_check(m, &d), failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result && !failed);
	else {
		assert(!result && failed && d.message && m->source.tokens == tokens && ir_module_export(m, "T1", 2) == original);
		assert(ir_module_source_check(m, &d));
	}
	destroy(&f); return memory.attempts;
}

static void retained_graph_corruption(void)
{
	struct fixture f; init(&f);
	struct ir_module *m = &f.modules[0]; read_source(m, nominal_source, 0, NULL);
	struct ir_diagnostic d;
	size_t last = m->source.count - 1;
	struct ir_source_token old = m->source.tokens[last];
	m->source.tokens[last].kind = ')'; m->source.tokens[last].text = ")";
	assert(ir_source_view_valid(&m->source) && ir_module_source_matches(m));
	assert(!ir_module_source_check(m, &d)); m->source.tokens[last] = old;
	size_t seals[2], count = 0, label = SIZE_MAX;
	for (size_t i = 0; i < m->source.count; ++i) {
		if (m->source.tokens[i].role == IR_SOURCE_NOMINAL) { assert(count < 2); seals[count++] = i; }
		if (m->source.tokens[i].role == IR_SOURCE_LABEL) label = i;
	}
	assert(count == 2 && label != SIZE_MAX);
	old = m->source.tokens[seals[1]];
	m->source.tokens[seals[1]].resolved = m->source.tokens[seals[0]].resolved;
	assert(ir_source_view_valid(&m->source) && !ir_module_source_check(m, &d));
	m->source.tokens[seals[1]] = old;
	old = m->source.tokens[label];
	m->source.tokens[label].text = "different"; m->source.tokens[label].length = 9;
	assert(ir_source_view_valid(&m->source) && !ir_module_source_check(m, &d));
	m->source.tokens[label] = old; assert(ir_module_source_check(m, &d));
	read_source(m, "f:=\\A:@=>\\A:A=>A;", 0, NULL);
	size_t outer = SIZE_MAX, use = SIZE_MAX;
	for (size_t i = 0; i < m->source.count; ++i) {
		if (m->source.tokens[i].role == IR_SOURCE_BINDER && !strcmp(m->source.tokens[i].text, "A") && outer == SIZE_MAX) outer = i;
		if (m->source.tokens[i].role == IR_SOURCE_REFERENCE) use = i;
	}
	assert(outer != SIZE_MAX && use != SIZE_MAX && m->source.tokens[use].binding != outer);
	old = m->source.tokens[use];
	m->source.tokens[use].binding = outer; m->source.tokens[use].resolved = m->source.tokens[outer].resolved;
	assert(ir_source_view_valid(&m->source) && !ir_module_source_check(m, &d));
	m->source.tokens[use] = old; assert(ir_module_source_check(m, &d));
	destroy(&f);
}

static void malformed(void)
{
	struct fixture f; init(&f);
	struct ir_module *m = &f.modules[0]; read_source(m, nominal_source, 0, NULL);
	const char *bad[] = {"x := @; /*", "x := @; $", "x := missing;", "x := @; x ::: #U1;"};
	for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
		struct ir_diagnostic d;
		assert(!ir_module_read(m, bad[i], strlen(bad[i]), 0, NULL, &d));
		assert(m->source.item_count == 7 && ir_source_view_valid(&m->source));
	}
	size_t old = m->source.items[0].count; m->source.items[0].count = SIZE_MAX;
	FILE *file = tmpfile(); struct ir_diagnostic d; assert(file);
	assert(!ir_source_view_write(file, &m->source, &d) && ftell(file) == 0);
	m->source.items[0].count = old;
	size_t ref = SIZE_MAX;
	for (size_t i = 0; i < m->source.count; ++i)
		if (m->source.tokens[i].role == IR_SOURCE_REFERENCE) { ref = i; break; }
	assert(ref != SIZE_MAX); old = m->source.tokens[ref].binding;
	m->source.tokens[ref].binding = m->source.count;
	assert(!ir_source_view_write(file, &m->source, &d) && ftell(file) == 0);
	m->source.tokens[ref].binding = old;
	assert(!fclose(file));
	read_source(m, "", 0, NULL); char *text = write_source(&m->source); assert(!*text); free(text);
	const char native[] = "#artifact v1; #root a #U0;";
	assert(ir_module_read(m, native, strlen(native), 0, NULL, &d) && !m->source.present);
	file = tmpfile(); assert(file && !ir_source_view_write(file, &m->source, &d) && !fclose(file));
	destroy(&f);
}

static void original_programs(const char *directory)
{
	struct fixture f; init(&f);
	const char *names[] = {"acc_quicksort.p", "quicksort_proof_common.p", "quicksort_sorted_result.p"};
	size_t tokens = 0;
	for (size_t i = 0; i < 3; ++i) {
		char path[4096]; int length = snprintf(path, sizeof(path), "%s/%s", directory, names[i]);
		assert(length > 0 && (size_t)length < sizeof(path));
		const struct ir_module *imports[] = {&f.modules[0], &f.modules[1]}; struct ir_diagnostic d;
		assert(ir_module_load(&f.modules[i], path, i, imports, &d));
		char *first = write_source(&f.modules[i].source); tokens += f.modules[i].source.count;
		for (size_t cycle = 0; cycle < 3; ++cycle) {
			read_source(&f.modules[i], first, i, imports);
			char *next = write_source(&f.modules[i].source); assert(!strcmp(first, next)); free(next);
		}
		free(first);
	}
	assert(tokens > 5000); destroy(&f);
}

int main(int argc, char **argv)
{
	construction_origins();
	assert(argc == 2);
	nominal_cycles(); scopes_and_imports(); malformed(); retained_graph_corruption(); original_programs(argv[1]);
	size_t faults = allocation_fault(SIZE_MAX);
	for (size_t i = 0; i < faults; ++i) allocation_fault(i);
	size_t validation_faults = validation_fault(SIZE_MAX);
	for (size_t i = 0; i < validation_faults; ++i) validation_fault(i);
	printf("source-view: nominal/alias/scope recovery, shared-parser raw-graph validation, rejected grammar/label/seal/scope corruption, original Acc/QuickSort/Sorted syntax cycles, GC and %zu parse/%zu validation allocation-fault retries passed\n", faults, validation_faults);
	return 0;
}
