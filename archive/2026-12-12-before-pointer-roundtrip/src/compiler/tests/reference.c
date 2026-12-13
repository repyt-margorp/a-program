#include "declaration.h"
#include "module.h"
#include "store.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static const char primitive_owner, binder_owner, bad_owner;

static int encode_binder(void *state, const struct ir_object *object, char **literal)
{
	(void)state;
	if (!object->payload || *(const unsigned *)object->payload != 7) return 0;
	*literal = malloc(3);
	if (!*literal) return 0;
	memcpy(*literal, "p7", 3);
	return 1;
}

static int decode_binder(void *state, struct ir_graph *graph, const char *literal,
	size_t length, const void **payload)
{
	(void)state;
	if (length != 2 || memcmp(literal, "p7", 2)) return 0;
	unsigned *value = ir_graph_allocate(graph, sizeof(*value));
	if (!value) return 0;
	*value = 7; *payload = value;
	return 1;
}

static int encode_bad(void *state, const struct ir_object *object, char **literal)
{
	(void)state; (void)object;
	*literal = malloc(4);
	if (!*literal) return 0;
	memcpy(*literal, "v1;", 4);
	return 1;
}

static void init_language(struct ir_language *language, struct ir_graph *graph, struct ir_pi *pi)
{
	ir_language_init(language, graph);
	assert(ir_pi_init(pi, language) && ir_declarations_init(language));
	assert(ir_language_codec(language, (struct ir_codec){
		"owned_binder_v1", &binder_owner, IR_BINDER, NULL, encode_binder, decode_binder}));
	const char *names[] = {"member", "zero", "one"};
	for (size_t i = 0; i < 3; ++i) {
		const struct ir_object *object = ir_object_create(graph, IR_SEMANTIC, &primitive_owner, NULL);
		assert(ir_language_register(language, names[i], ir_reference(graph, object)));
	}
}

static void root(struct ir_module *module, const char *name, const struct ir_term *term)
{
	assert(term && ir_reserve((void **)&module->statements, &module->capacity,
		module->count + 1, sizeof(*module->statements)));
	module->statements[module->count++] = (struct ir_statement){IR_DEFINITION, name, term, NULL};
}

static const struct ir_term *pair(struct ir_graph *graph, const struct ir_term *a,
	const struct ir_term *b)
{
	const struct ir_object *c = ir_object_create(graph, IR_BINDER, NULL, NULL);
	return ir_lambda(graph, c, ir_application(graph, ir_application(graph, ir_reference(graph, c), a), b));
}

static const struct ir_term *member(struct ir_language *language, const struct ir_term *family,
	const char *field)
{
	const struct ir_term *operation = ir_language_resolve(language, "member", 6);
	return ir_application(language->graph, ir_application(language->graph, operation, family),
		ir_language_resolve(language, field, strlen(field)));
}

static const struct ir_term *get(const struct ir_module *module, const char *name)
{
	return ir_module_export(module, name, strlen(name));
}

static char *write_module(const struct ir_module *module)
{
	FILE *file = tmpfile();
	struct ir_diagnostic diagnostic;
	assert(file && ir_module_write(file, module, &diagnostic));
	long length = ftell(file);
	assert(length >= 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)length + 1);
	assert(text && fread(text, 1, (size_t)length, file) == (size_t)length);
	text[length] = 0;
	assert(!fclose(file));
	return text;
}

static void check_loaded(struct ir_module *module)
{
	const struct ir_term *t1 = get(module, "T1"), *t2 = get(module, "T2");
	assert(ir_declaration_view(t1) && ir_declaration_view(t2) && t1 != t2);
	assert(t1->as.reference->owner == t2->as.reference->owner);
	assert(t1->as.reference->payload == t2->as.reference->payload);
	assert(get(module, "alias") == t1 && ir_alpha_equal(t1, t2) == 0);
	assert(get(module, "a")->as.application.function->as.application.argument == t1);
	assert(get(module, "b")->as.application.function->as.application.argument == t2);
	assert(ir_alpha_equal(get(module, "a"), get(module, "b")) == 0);
	assert(ir_alpha_equal(get(module, "by_name"), get(module, "swapped")) == 0);
	const struct ir_term *capture = get(module, "capture");
	assert(capture->kind == IR_LAMBDA && capture->as.lambda.body->kind == IR_REFERENCE);
	assert(capture->as.lambda.binder != capture->as.lambda.body->as.reference);
	assert(capture->as.lambda.binder->owner == &binder_owner);
	assert(capture->as.lambda.body->as.reference->owner == &binder_owner);
	assert(*(const unsigned *)capture->as.lambda.binder->payload == 7);
	assert(*(const unsigned *)capture->as.lambda.body->as.reference->payload == 7);
}

int main(void)
{
	struct ir_graph *graph = ir_graph_create();
	assert(graph);
	struct ir_language language;
	struct ir_pi pi;
	init_language(&language, graph, &pi);
	assert(!ir_declarations_init(&language));
	assert(!ir_language_codec(&language, (struct ir_codec){
		"different_name", &binder_owner, IR_BINDER, NULL, encode_binder, decode_binder}));
	assert(!ir_language_codec(&language, (struct ir_codec){
		"owned_binder_v1", &bad_owner, IR_BINDER, NULL, encode_binder, decode_binder}));
	assert(!ir_language_codec(&language, (struct ir_codec){
		"bad/name", &bad_owner, IR_BINDER, NULL, encode_binder, decode_binder}));
	struct ir_module module, loaded, twice, consumer;
	ir_module_init(&module, &pi); ir_module_init(&loaded, &pi);
	ir_module_init(&twice, &pi); ir_module_init(&consumer, &pi);
	const struct ir_term *t1 = ir_declaration(&language), *t2 = ir_declaration(&language);
	root(&module, "T1", t1); root(&module, "T2", t2); root(&module, "alias", t1);
	const struct ir_term *a = member(&language, t1, "one"), *b = member(&language, t2, "one");
	const struct ir_term *a0 = member(&language, t1, "zero"), *b0 = member(&language, t2, "zero");
	root(&module, "a", a); root(&module, "b", b);
	root(&module, "by_name", pair(graph, pair(graph, a, b), pair(graph, a0, b0)));
	root(&module, "swapped", pair(graph, pair(graph, a, b0), pair(graph, a0, b)));
	const struct ir_object *x = ir_language_object(&language, "owned_binder_v1", 15, "p7", 2);
	const struct ir_object *y = ir_object_create(graph, IR_BINDER, NULL, NULL);
	assert(x);
	const struct ir_term *capture = ir_substitute(graph, ir_lambda(graph, x, ir_reference(graph, y)),
		1, &(struct ir_binding){y, ir_reference(graph, x)});
	root(&module, "capture", capture);
	check_loaded(&module);
	size_t before = ir_graph_term_count(graph);
	char *text = write_module(&module);
	assert(ir_graph_term_count(graph) == before);
	assert(strstr(text, "#declaration_v1 v1;") && strstr(text, "#owned_binder_v1 p7;"));
	struct ir_diagnostic diagnostic;
	assert(ir_module_read(&loaded, text, strlen(text), 0, NULL, &diagnostic));
	check_loaded(&loaded);
	assert(get(&loaded, "T1") != t1 && get(&loaded, "T2") != t2);
	char *resaved = write_module(&loaded);
	assert(!strcmp(text, resaved)); free(resaved);
	assert(ir_module_read(&twice, text, strlen(text), 0, NULL, &diagnostic));
	assert(get(&loaded, "T1") != get(&twice, "T1"));
	const struct ir_module *imports[] = {&loaded, &twice};
	const char *source = "#import T1; main := T1;";
	assert(!ir_module_read(&consumer, source, strlen(source), 2, imports, &diagnostic));
	assert(strstr(diagnostic.message, "ambiguous"));
	imports[1] = &loaded;
	assert(ir_module_read(&consumer, source, strlen(source), 2, imports, &diagnostic));
	assert(get(&consumer, "main") == get(&loaded, "T1"));

	const struct ir_term *prior = get(&loaded, "T1");
	const char *invalid[] = {
		"#artifact v1; #object x #missing_v1 v1;",
		"#artifact v1; #object x #declaration_v1 v2;",
		"#artifact v1; #object x #declaration_v1 v1; #object x #declaration_v1 v1;",
		"#artifact v1; #binder x; #object x #declaration_v1 v1;",
		"#artifact v1; #object x #declaration_v1 v1; x := @;",
		"#artifact v1; #object x #declaration_v1 v1; #root x @;",
		"#artifact v1; x := @; #object x #declaration_v1 v1;",
		"#artifact v1; #object x #declaration_v1 v1; f := \\x => x;",
		"#object x #declaration_v1 v1;"
	};
	for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
		assert(!ir_module_read(&loaded, invalid[i], strlen(invalid[i]), 0, NULL, &diagnostic));
		assert(diagnostic.message && get(&loaded, "T1") == prior);
	}
	assert(ir_language_codec(&language, (struct ir_codec){
		"bad_v1", &bad_owner, IR_SEMANTIC, NULL, encode_bad, decode_binder}));
	module.statements[0].term = ir_reference(graph, ir_object_create(graph, IR_SEMANTIC, &bad_owner, NULL));
	FILE *file = tmpfile();
	assert(file && !ir_module_write(file, &module, &diagnostic) && diagnostic.message);
	assert(ftell(file) == 0 && !fclose(file));

	ir_module_destroy(&module); ir_module_destroy(&loaded);
	ir_module_destroy(&twice); ir_module_destroy(&consumer);
	ir_language_destroy(&language); ir_graph_destroy(graph);
	graph = ir_graph_create(); assert(graph); init_language(&language, graph, &pi);
	ir_module_init(&loaded, &pi);
	assert(ir_module_read(&loaded, text, strlen(text), 0, NULL, &diagnostic));
	check_loaded(&loaded);
	resaved = write_module(&loaded); assert(!strcmp(text, resaved));
	free(text); free(resaved);
	ir_module_destroy(&loaded); ir_language_destroy(&language); ir_graph_destroy(graph);
	puts("reference: distinct declarations/maps, shared aliases, versioned codecs, owned capture and fresh-graph transport passed");
	return 0;
}
