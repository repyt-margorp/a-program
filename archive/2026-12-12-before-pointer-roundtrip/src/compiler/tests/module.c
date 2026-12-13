#define _POSIX_C_SOURCE 200809L
#include "module.h"
#include "memory.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void read_source(struct ir_module *module, const char *source)
{
	struct ir_diagnostic diagnostic;
	if (!ir_module_read(module, source, strlen(source), 0, NULL, &diagnostic)) {
		fprintf(stderr, "%zu:%zu: %s\n", diagnostic.line, diagnostic.column, diagnostic.message);
		abort();
	}
}

static char *write_module(const struct ir_module *module)
{
	FILE *file = tmpfile();
	struct ir_diagnostic diagnostic;
	assert(file && ir_module_write(file, module, &diagnostic));
	long length = ftell(file);
	assert(length >= 0 && fseek(file, 0, SEEK_SET) == 0);
	char *text = malloc((size_t)length + 1);
	assert(text && fread(text, 1, (size_t)length, file) == (size_t)length);
	text[length] = 0;
	assert(!fclose(file));
	return text;
}

static size_t namespace_allocations(size_t after)
{
	struct ir_graph *graph = ir_graph_create(); assert(graph);
	struct ir_language language; ir_language_init(&language, graph);
	struct ir_pi pi; assert(ir_pi_init(&pi, &language));
	const struct ir_term *left = ir_universe(&pi, "0"), *right = ir_universe(&pi, "1");
	struct ir_namespace space = {0};
	/* These two distinct names have the same complete string hash. */
	assert(ir_namespace_add(&space, graph, "ab", 2, left));
	assert(ir_namespace_add(&space, graph, "bA", 2, right));
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	size_t added = 0;
	for (; added < 4096; ++added) {
		char name[32]; int length = snprintf(name, sizeof(name), "name_%zu", added);
		if (!ir_namespace_add(&space, graph, name, (size_t)length, added & 1 ? right : left)) break;
	}
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(!failed && added == 4096);
	else assert(failed && added < 4096);
	assert(space.count == added + 2);
	for (size_t i = 0; i < added; ++i) {
		char name[32]; int length = snprintf(name, sizeof(name), "name_%zu", i);
		assert(ir_namespace_find(&space, name, (size_t)length) == (i & 1 ? right : left));
	}
	assert(ir_namespace_find(&space, "ab", 2) == left && ir_namespace_find(&space, "bA", 2) == right);
	assert(!ir_namespace_find(&space, "missing", 7));
	assert(ir_namespace_add(&space, graph, "ab", 2, right));
	assert(ir_namespace_find(&space, "ab", 2) == right && ir_namespace_find(&space, "bA", 2) == right);
	/* Module loading transfers namespaces by value. Index links must survive. */
	struct ir_namespace moved = space; space = (struct ir_namespace){0};
	assert(ir_namespace_find(&moved, "ab", 2) == right);
	ir_namespace_destroy(&moved); ir_namespace_destroy(&space);
	ir_language_destroy(&language); ir_graph_destroy(graph); return memory.attempts;
}

int main(void)
{
	size_t count = namespace_allocations(SIZE_MAX);
	for (size_t i = 0; i < count; ++i) namespace_allocations(i);
	struct ir_graph *graph = ir_graph_create();
	struct ir_language language;
	ir_language_init(&language, graph);
	struct ir_pi pi;
	assert(graph && ir_pi_init(&pi, &language));
	struct ir_module module, roundtrip, provider, consumer;
	ir_module_init(&module, &pi); ir_module_init(&roundtrip, &pi);
	ir_module_init(&provider, &pi); ir_module_init(&consumer, &pi);
	const char *source = "id := \\A:@ => \\x:A => x; id :: (A:@)->A->A; alias := id; import := id; main := import;";
	read_source(&module, source);
	assert(module.count == 5 && !module.artifact);
	const struct ir_term *id = ir_module_export(&module, "id", 2);
	assert(id && ir_module_export(&module, "alias", 5) == id && ir_module_export(&module, "main", 4) == id);
	const struct ir_term *domain, *body;
	const struct ir_object *outer, *inner;
	assert(ir_typed_lambda_view(&pi, id, &domain, &outer, &body));
	assert(domain == ir_universe(&pi, "0"));
	assert(ir_typed_lambda_view(&pi, body, &domain, &inner, &body));
	assert(domain == ir_reference(graph, outer) && body == ir_reference(graph, inner));
	char *first = write_module(&module);
	read_source(&roundtrip, first);
	assert(roundtrip.artifact && roundtrip.count == module.count);
	const struct ir_term *loaded = ir_module_export(&roundtrip, "id", 2);
	assert(ir_alpha_equal(id, loaded) == 1);
	assert(loaded == ir_module_export(&roundtrip, "alias", 5));
	char *second = write_module(&roundtrip);
	assert(!strcmp(first, second));
	free(first); free(second);

	/* Type dependencies are visible to the same Core substitution as bodies. */
	read_source(&module, "f := \\A:@ => \\x:A => x; f :: (A:@)->A->A;");
	id = ir_module_export(&module, "f", 1);
	assert(ir_typed_lambda_view(&pi, id, NULL, &outer, &body));
	struct ir_binding binding = {outer, ir_universe(&pi, "0")};
	const struct ir_term *instantiated = ir_substitute(graph, body, 1, &binding);
	assert(ir_typed_lambda_view(&pi, instantiated, &domain, NULL, NULL));
	assert(domain == ir_universe(&pi, "0"));

	read_source(&module, "f := \\A:@ => \\A:A => A;");
	assert(ir_typed_lambda_view(&pi, ir_module_export(&module, "f", 1), NULL, &outer, &body));
	assert(ir_typed_lambda_view(&pi, body, &domain, &inner, &body));
	assert(outer != inner && domain == ir_reference(graph, outer) && body == ir_reference(graph, inner));

	/* Descriptive parse retains a wrong check; it does not claim validation. */
	read_source(&module, "wrong := @; wrong :: @;");
	assert(module.statements[1].kind == IR_EXPECTATION && module.statements[1].term == module.statements[1].type);
	const struct ir_term *prior = ir_module_export(&module, "wrong", 5);
	const char *invalid[] = {
		"x := missing;", "x := #U01;", "x := (\\x:@ => x;", "#import missing;",
		"#artifact v2;", "#artifact v1; #binder x; #binder x;", "/* missing end",
		"x := \\x => x;", "#binder x;", "#artifact v1; #root x missing;",
		"x := @; x ::: #U1;", "#artifact v1; @ :::: #U1;", "@ ::::: #U1;"
	};
	for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
		struct ir_diagnostic diagnostic;
		assert(!ir_module_read(&module, invalid[i], strlen(invalid[i]), 0, NULL, &diagnostic));
		assert(diagnostic.message && ir_module_export(&module, "wrong", 5) == prior);
	}
	const char embedded[] = {'x', ':', '=', '@', ';', 0, 'x'};
	struct ir_diagnostic diagnostic;
	assert(!ir_module_read(&module, embedded, sizeof(embedded), 0, NULL, &diagnostic));

	read_source(&provider, "base := \\A:@ => A; base :: @;");
	const struct ir_module *imports[] = {&provider};
	const char *importing = "#import base; main := base;";
	assert(ir_module_read(&consumer, importing, strlen(importing), 1, imports, &diagnostic));
	assert(!ir_module_export(&consumer, "base", 4));
	assert(ir_module_export(&consumer, "main", 4) == ir_module_export(&provider, "base", 4));
	first = write_module(&consumer);
	assert(strstr(first, "#require ") && strstr(first, " :: "));
	read_source(&roundtrip, first);
	assert(roundtrip.count == 3 && roundtrip.statements[0].kind == IR_REQUIRED && roundtrip.statements[1].kind == IR_EXPECTATION);
	free(first);

	/* Loading and saving an assurance retains its kind without proving it. */
	read_source(&module, "#artifact v1; d := @; #root main d; d :: @; d ::: @;");
	assert(module.statements[1].kind == IR_EXPECTATION && module.statements[2].kind == IR_ASSURANCE);
	first = write_module(&module);
	assert(strstr(first, " :: ") && strstr(first, " ::: "));
	read_source(&roundtrip, first);
	assert(roundtrip.count == 3 && roundtrip.statements[1].kind == IR_EXPECTATION && roundtrip.statements[2].kind == IR_ASSURANCE);
	assert(roundtrip.statements[1].term == roundtrip.statements[2].term && roundtrip.statements[1].type == roundtrip.statements[2].type);
	free(first);

	/* Generated identity names do not collide with ordinary user exports. */
	read_source(&module, "_ir0_t0 := \\A:@ => A; main := _ir0_t0;");
	first = write_module(&module);
	assert(strstr(first, "#binder _ir1_"));
	read_source(&roundtrip, first);
	assert(ir_module_export(&roundtrip, "_ir0_t0", 7));
	free(first);
	/* Repeated references retain graph sharing; writing is semantically inert. */
	read_source(&module, "main := @;");
	const struct ir_term *dag = ir_universe(&pi, "0");
	for (size_t i = 0; i < 512; ++i) dag = ir_application(graph, dag, dag);
	module.statements[0].term = dag;
	size_t terms_before = ir_graph_term_count(graph);
	first = write_module(&module);
	assert(strlen(first) < 100000 && ir_graph_term_count(graph) == terms_before);
	read_source(&roundtrip, first);
	const struct ir_term *copy = ir_module_export(&roundtrip, "main", 4);
	assert(ir_alpha_equal(dag, copy) == 1);
	for (size_t i = 0; i < 512; ++i) {
		assert(copy->as.application.function == copy->as.application.argument);
		copy = copy->as.application.function;
	}
	free(first);

	/* Unknown semantic payloads cannot become an apparently valid saved object. */
	const struct ir_object *unknown = ir_object_create(graph, IR_SEMANTIC, NULL, NULL);
	module.statements[0].term = ir_reference(graph, unknown);
	FILE *file = tmpfile();
	assert(file && !ir_module_write(file, &module, &diagnostic) && diagnostic.message);
	assert(ftell(file) == 0 && !fclose(file));
	char output[] = "/tmp/ir-rewrite-preservation-XXXXXX";
	int descriptor = mkstemp(output);
	assert(descriptor >= 0 && write(descriptor, "prior", 5) == 5 && !close(descriptor));
	assert(!ir_module_save(output, &module, &diagnostic));
	file = fopen(output, "rb");
	char prior_bytes[6] = {0};
	assert(file && fread(prior_bytes, 1, 5, file) == 5 && !strcmp(prior_bytes, "prior") && !fclose(file));
	assert(!unlink(output));

	/* Import cycles reject before publishing any artifact bytes. */
	provider.dependencies = malloc(sizeof(*provider.dependencies));
	assert(provider.dependencies);
	provider.dependencies[0] = &consumer;
	provider.dependency_count = provider.dependency_capacity = 1;
	file = tmpfile();
	assert(file && !ir_module_write(file, &consumer, &diagnostic) && diagnostic.message);
	assert(ftell(file) == 0 && !fclose(file));
	ir_module_destroy(&module); ir_module_destroy(&roundtrip);
	ir_module_destroy(&provider); ir_module_destroy(&consumer);
	ir_language_destroy(&language); ir_graph_destroy(graph);
	printf("module: source/IR grammar, explicit imports, scoped domains, shared round trips, inert invalid-claim retention, exact name collisions/shadowing and %zu namespace allocation faults passed\n", count);
	return 0;
}
