#define _POSIX_C_SOURCE 200809L
#include "artifact.h"
#include "runtime.h"
#include "memory.h"
#include "file.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct bytes { unsigned char *data; size_t size; };

static const char binder_owner;

static int binder_encode(void *state, const struct ir_object *object, char **text)
{
	(void)state;
	if (object->kind != IR_BINDER || object->owner != &binder_owner) return 0;
	*text = ir_malloc(3); if (!*text) return 0;
	memcpy(*text, "v1", 3); return 1;
}

static int binder_decode(void *state, struct ir_graph *graph, const char *text, size_t size, const void **payload)
{
	(void)state;
	if (size != 2 || memcmp(text, "v1", 2)) return 0;
	char *copy = ir_graph_allocate(graph, 3); if (!copy) return 0;
	memcpy(copy, "v1", 3); *payload = copy; return 1;
}

static void binder_codec(struct ir_runtime *runtime)
{
	assert(ir_language_codec(&runtime->language, (struct ir_codec){
		"artifact_test_binder_v1", &binder_owner, IR_BINDER, NULL, binder_encode, binder_decode}));
}

static void read_source(struct ir_module *module, const char *text,
	size_t count, const struct ir_module *const *imports)
{
	struct ir_diagnostic d;
	if (!ir_module_read(module, text, strlen(text), count, imports, &d)) {
		fprintf(stderr, "%zu:%zu: %s\n", d.line, d.column, d.message); abort();
	}
}

static struct bytes encode(const struct ir_module *module)
{
	FILE *file = tmpfile(); struct ir_diagnostic d; assert(file);
	if (!ir_artifact_write(file, module, &d)) { fprintf(stderr, "%s\n", d.message); abort(); }
	long length = ftell(file); assert(length >= 0 && !fseek(file, 0, SEEK_SET));
	struct bytes bytes = {malloc((size_t)length), (size_t)length}; assert(bytes.data);
	assert(fread(bytes.data, 1, bytes.size, file) == bytes.size && !fclose(file));
	assert(ir_artifact_magic(bytes.data, bytes.size)); return bytes;
}

static uint64_t get(const unsigned char *p)
{
	uint64_t value = 0;
	for (size_t i = 0; i < 8; ++i) value |= (uint64_t)p[i] << (8 * i);
	return value;
}

static void set(unsigned char *p, uint64_t value)
{
	for (size_t i = 0; i < 8; ++i) p[i] = (unsigned char)(value >> (8 * i));
}

static unsigned char *section(struct bytes *bytes, const char *tag, size_t *length)
{
	size_t offset = 16;
	for (uint64_t i = 0; i < get(bytes->data + 8); ++i) {
		assert(offset <= bytes->size - 12);
		size_t size = (size_t)get(bytes->data + offset + 4); assert(size <= bytes->size - offset - 12);
		if (!memcmp(bytes->data + offset, tag, 4)) { *length = size; return bytes->data + offset + 12; }
		offset += 12 + size;
	}
	abort();
}

static struct bytes producer(void)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_module provider, consumer; ir_module_init(&provider, &runtime.pi); ir_module_init(&consumer, &runtime.pi);
	read_source(&provider, "T1:=@{zero:*;one:*;};T2:=@{zero:*;one:*;};alias:=T1;"
		"id:=\\A:@ => \\A:A => A;", 0, NULL);
	const struct ir_module *imports[] = {&provider};
	read_source(&consumer, "#import T1;#import T2;#import alias;#import id;"
		"a:=T1.one;b:=T2.one;a::T1;b::T2;shared:=alias;", 1, imports);
	struct bytes bytes = encode(&consumer);
	ir_module_destroy(&consumer); ir_module_destroy(&provider); assert(ir_runtime_destroy(&runtime));
	return bytes;
}

static void inspect(const struct ir_artifact *artifact)
{
	assert(artifact->count == 2);
	struct ir_module *consumer = ir_artifact_root(artifact);
	assert(consumer && consumer->dependency_count == 1 && consumer->count == 5);
	const struct ir_module *provider = consumer->dependencies[0];
	assert(provider == &artifact->modules[0]);
	const struct ir_term *t1 = ir_module_export(provider, "T1", 2), *t2 = ir_module_export(provider, "T2", 2);
	assert(t1 && t2 && ir_alpha_equal(t1, t2) == 0);
	assert(ir_module_export(provider, "alias", 5) == t1 && ir_module_export(consumer, "shared", 6) == t1);
	assert(consumer->statements[2].type == t1 && consumer->statements[3].type == t2);
	assert(consumer->source.item_count == 9 && ir_source_view_valid(&consumer->source));
	assert(ir_module_source_matches(consumer));
	const struct ir_term *original = consumer->statements[0].term;
	consumer->statements[0].term = consumer->statements[1].term;
	assert(!ir_module_source_matches(consumer)); consumer->statements[0].term = original;
	FILE *source = tmpfile(); struct ir_diagnostic d; assert(source);
	assert(ir_source_view_write(source, &consumer->source, &d) && !fclose(source));
	struct bytes copy = encode(consumer); free(copy.data);
}

static size_t decode_fault(const struct bytes *bytes, size_t after)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_artifact artifact; ir_artifact_init(&artifact, &runtime.pi);
	struct ir_diagnostic d;
	struct ir_module sentinel; ir_module_init(&sentinel, &runtime.pi);
	read_source(&sentinel, "sentinel:=@;", 0, NULL);
	struct bytes initial = encode(&sentinel); ir_module_destroy(&sentinel);
	assert(ir_artifact_read(&artifact, initial.data, initial.size, &d)); free(initial.data);
	const struct ir_term *before = ir_module_export(ir_artifact_root(&artifact), "sentinel", 8);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_artifact_read(&artifact, bytes->data, bytes->size, &d);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result && !failed);
	else {
		assert(failed && !result && d.message);
		assert(ir_module_export(ir_artifact_root(&artifact), "sentinel", 8) == before);
		assert(ir_artifact_read(&artifact, bytes->data, bytes->size, &d));
	}
	inspect(&artifact);
	ir_artifact_destroy(&artifact); assert(ir_runtime_destroy(&runtime)); return memory.attempts;
}

static void corruptions(const struct bytes *original)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_artifact artifact; ir_artifact_init(&artifact, &runtime.pi);
	struct ir_diagnostic d; assert(ir_artifact_read(&artifact, original->data, original->size, &d));
	struct ir_module *before = ir_artifact_root(&artifact);
	for (size_t i = 0; i < original->size; ++i) {
		assert(!ir_artifact_read(&artifact, original->data, i, &d));
		assert(ir_artifact_root(&artifact) == before);
	}
	struct bytes changed = {malloc(original->size + 1), original->size}; assert(changed.data);
	for (size_t test = 0; test < 12; ++test) {
		memcpy(changed.data, original->data, original->size); size_t length;
		unsigned char *p;
		switch (test) {
		case 0: changed.data[0] = '!'; break;
		case 1: set(changed.data + 8, UINT64_MAX); break;
		case 2: memcpy(changed.data + 16, "TERM", 4); break;
		case 3: set(changed.data + 20, UINT64_MAX); break;
		case 4: p = section(&changed, "META", &length); set(p, 2); break;
		case 5: p = section(&changed, "META", &length); assert(get(p + 16)); p[32] = '!'; break;
		case 6: p = section(&changed, "OBJS", &length); set(p, UINT64_MAX); break;
		case 7: p = section(&changed, "TERM", &length); set(p + 8, IR_APPLICATION); set(p + 16, 0); break;
		case 8: p = section(&changed, "MODS", &length); set(p + 8, 0); break;
		case 9: p = section(&changed, "MODS", &length); set(p + 16, 2); break;
		case 10: p = section(&changed, "SRCE", &length); set(p + 8, 2); break;
		default: changed.data[changed.size++] = 0; break;
		}
		assert(!ir_artifact_read(&artifact, changed.data, changed.size, &d));
		assert(ir_artifact_root(&artifact) == before);
	}
	free(changed.data); ir_artifact_destroy(&artifact); assert(ir_runtime_destroy(&runtime));
}

static void native_claims(void)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_module module; ir_module_init(&module, &runtime.pi);
	read_source(&module, "#artifact v1;"
		"e:=#proof_context_empty_v1;p:=#proof_universe_v1 e #U0;"
		"j:=#sequent_v1 #value_type_judgement_v1 #context_empty_v1 #U0 #U1;"
		"d:=#inferred_v1 p j;#root u d;d ::: #U1;", 0, NULL);
	struct bytes bytes = encode(&module); ir_module_destroy(&module); assert(ir_runtime_destroy(&runtime));
	assert(ir_runtime_init(&runtime));
	struct ir_artifact artifact; ir_artifact_init(&artifact, &runtime.pi); struct ir_diagnostic d;
	assert(ir_artifact_read(&artifact, bytes.data, bytes.size, &d));
	struct ir_module *root = ir_artifact_root(&artifact);
	const struct ir_term *claim = ir_inferred_obligation(&runtime.inferred, &root->statements[0]); assert(claim);
	struct ir_verification *verification = ir_verification_start(&runtime.verifier, claim); assert(verification);
	assert(ir_verification_advance(verification, UINT64_MAX) == IR_COMPUTE_DONE);
	struct ir_sequent s; assert(ir_verification_result(verification, &s)); ir_verification_destroy(verification);
	struct ir_root_scope roots = {0}; assert(ir_graph_roots_begin(runtime.graph, &roots, &artifact, ir_artifact_visit_roots));
	assert(ir_graph_collect(runtime.graph, 0, NULL));
	assert(ir_graph_owns(runtime.graph, root->statements[0].term)); ir_graph_roots_end(&roots);
	ir_artifact_destroy(&artifact); assert(ir_runtime_destroy(&runtime)); free(bytes.data);
}

static void owned_binders(void)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime)); binder_codec(&runtime);
	struct ir_module module; ir_module_init(&module, &runtime.pi);
	read_source(&module, "#artifact v1;"
		"#object x #artifact_test_binder_v1 v1;#object y #artifact_test_binder_v1 v1;"
		"first:=\\x=>x;second:=\\y=>y;cross:=\\x=>y;"
		"#root first first;#root second second;#root cross cross;#root alias first;", 0, NULL);
	struct bytes bytes = encode(&module);
	ir_module_destroy(&module); assert(ir_runtime_destroy(&runtime));
	assert(ir_runtime_init(&runtime)); binder_codec(&runtime);
	struct ir_artifact artifact; ir_artifact_init(&artifact, &runtime.pi); struct ir_diagnostic d;
	assert(ir_artifact_read(&artifact, bytes.data, bytes.size, &d));
	struct ir_module *root = ir_artifact_root(&artifact);
	const struct ir_term *first = ir_module_export(root, "first", 5), *second = ir_module_export(root, "second", 6);
	const struct ir_term *cross = ir_module_export(root, "cross", 5);
	assert(first->kind == IR_LAMBDA && second->kind == IR_LAMBDA);
	assert(first->as.lambda.binder != second->as.lambda.binder && ir_alpha_equal(first, second) == 1);
	assert(first->as.lambda.binder->payload != second->as.lambda.binder->payload);
	assert(ir_alpha_equal(cross, first) == 0 && ir_alpha_equal(cross, second) == 0);
	assert(ir_module_export(root, "alias", 5) == first);
	ir_artifact_destroy(&artifact); assert(ir_runtime_destroy(&runtime)); free(bytes.data);
}

static size_t write_fault(size_t after)
{
	struct ir_runtime runtime; assert(ir_runtime_init(&runtime));
	struct ir_module module; ir_module_init(&module, &runtime.pi);
	read_source(&module, "T:=@{zero:*;one:*;};alias:=T;", 0, NULL);
	char path[] = "/tmp/a-program-artifact-write-XXXXXX";
	int fd = mkstemp(path); assert(fd >= 0);
	FILE *file = fdopen(fd, "wb"); assert(file);
	assert(fwrite("previous output\n", 1, 16, file) == 16 && !fclose(file));
	struct ir_diagnostic d; struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int result = ir_artifact_save(path, &module, &d);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(result && !failed);
	else {
		assert(!result && failed && d.message);
		unsigned char *bytes = NULL; size_t size;
		assert(ir_file_read(path, &bytes, &size, &d) && size == 16 && !memcmp(bytes, "previous output\n", size));
		free(bytes); assert(ir_artifact_save(path, &module, &d));
	}
	struct ir_artifact loaded; ir_artifact_init(&loaded, &runtime.pi);
	assert(ir_artifact_load(&loaded, path, 0, NULL, &d));
	struct ir_module *root = ir_artifact_root(&loaded);
	assert(ir_module_export(root, "T", 1) == ir_module_export(root, "alias", 5));
	assert(ir_module_source_matches(root));
	ir_artifact_destroy(&loaded); assert(!unlink(path));
	ir_module_destroy(&module); assert(ir_runtime_destroy(&runtime)); return memory.attempts;
}

int main(void)
{
	struct bytes bytes = producer();
	size_t faults = decode_fault(&bytes, SIZE_MAX);
	for (size_t i = 0; i < faults; ++i) decode_fault(&bytes, i);
	corruptions(&bytes); native_claims(); owned_binders();
	size_t writes = write_fault(SIZE_MAX);
	for (size_t i = 0; i < writes; ++i) write_fault(i);
	printf("artifact: source-free nominal/owned-binder/alias/import/scoped restore, source recovery, native admission, GC, all %zu truncations, altered records and %zu read/%zu atomic-write allocation-fault retries passed\n", bytes.size, faults, writes);
	free(bytes.data); return 0;
}
