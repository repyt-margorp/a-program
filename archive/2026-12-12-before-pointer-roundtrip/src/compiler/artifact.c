#include "artifact.h"
#include "module_graph.h"
#include "memory.h"
#include "file.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const unsigned char magic[8] = {'A', 'P', 'G', 'A', 'R', 'T', 1, 0};
static const char *const tags[] = {"META", "OBJS", "TERM", "MODS", "SRCE"};
enum section_kind { META, OBJECTS, TERMS, MODULES, SOURCE, SECTION_COUNT };
enum object_form { PLAIN_BINDER, INTRINSIC, OWNED };

struct sink { FILE *file; uint64_t size; int failed; };
struct input { const unsigned char *bytes; size_t left; };
struct object_entry {
	const struct ir_object *object;
	const char *name;
	const struct ir_graph_object *owned;
	size_t id, codec;
};
struct writer {
	struct ir_module_graph graph;
	struct ir_table objects, codecs;
	struct object_entry **entries;
	size_t count, capacity;
	const struct ir_codec **catalog;
	size_t catalog_count, catalog_capacity;
};

static int put(struct sink *out, const void *bytes, size_t count)
{
	if (out->failed || count > UINT64_MAX - out->size ||
		(out->file && fwrite(bytes, 1, count, out->file) != count)) {
		out->failed = 1; return 0;
	}
	out->size += count; return 1;
}

static int number(struct sink *out, uint64_t value)
{
	unsigned char bytes[8];
	for (size_t i = 0; i < 8; ++i) bytes[i] = (unsigned char)(value >> (8 * i));
	return put(out, bytes, sizeof(bytes));
}

static int word(struct sink *out, const char *text, size_t length)
{
	return number(out, length) && (!length || put(out, text, length));
}

static int string(struct sink *out, const char *text)
{
	return word(out, text, text ? strlen(text) : 0);
}

static int take(struct input *in, void *bytes, size_t count)
{
	if (count > in->left) return 0;
	if (count) memcpy(bytes, in->bytes, count);
	in->bytes += count; in->left -= count; return 1;
}

static int read_number(struct input *in, uint64_t *value)
{
	unsigned char bytes[8]; if (!take(in, bytes, sizeof(bytes))) return 0;
	*value = 0;
	for (size_t i = 0; i < 8; ++i) *value |= (uint64_t)bytes[i] << (8 * i);
	return 1;
}

static int read_size(struct input *in, size_t *value)
{
	uint64_t number;
	if (!read_number(in, &number) || number > SIZE_MAX) return 0;
	*value = (size_t)number; return 1;
}

static int read_index(struct input *in, size_t *value)
{
	uint64_t number;
	if (!read_number(in, &number) || (number != UINT64_MAX && number >= SIZE_MAX)) return 0;
	*value = number == UINT64_MAX ? SIZE_MAX : (size_t)number; return 1;
}

static int read_word(struct input *in, const char **text, size_t *length)
{
	if (!read_size(in, length) || *length > in->left) return 0;
	*text = (const char *)in->bytes; in->bytes += *length; in->left -= *length; return 1;
}

static int count(struct input *in, size_t minimum, size_t *value)
{
	return read_size(in, value) && *value <= in->left / minimum;
}

static int object_add(struct writer *writer, const struct ir_language *language, const struct ir_object *object)
{
	struct ir_entry *old = ir_table_find(&writer->objects, object, NULL, 0);
	if (old && old->first) return 1;
	struct object_entry *entry = ir_graph_allocate(writer->graph.scratch, sizeof(*entry));
	if (!entry || !ir_reserve((void **)&writer->entries, &writer->capacity, writer->count + 1, sizeof(*writer->entries))) return 0;
	*entry = (struct object_entry){.object = object, .id = writer->count, .codec = SIZE_MAX};
	if (object->kind == IR_SEMANTIC) entry->name = ir_language_name(language, object);
	struct ir_entry *owned = ir_table_find(&writer->graph.objects, object, NULL, 0);
	if (owned && owned->first) {
		entry->owned = owned->value;
		const struct ir_codec *codec = entry->owned->codec;
		struct ir_entry *known = ir_table_find(&writer->codecs, codec, NULL, 0);
		if (known && known->first) entry->codec = *(const size_t *)known->value;
		else {
			size_t *id = ir_graph_allocate(writer->graph.scratch, sizeof(*id));
			if (!id || !ir_reserve((void **)&writer->catalog, &writer->catalog_capacity,
				writer->catalog_count + 1, sizeof(*writer->catalog)) ||
				!ir_table_put(&writer->codecs, codec, NULL, 0, id)) return 0;
			*id = entry->codec = writer->catalog_count;
			writer->catalog[writer->catalog_count++] = codec;
		}
	}
	if (object->kind != IR_BINDER && !entry->name && !entry->owned) return 0;
	if (!ir_table_put(&writer->objects, object, NULL, 0, entry)) return 0;
	writer->entries[writer->count++] = entry; return 1;
}

static size_t object_id(const struct writer *writer, const struct ir_object *object)
{
	const struct ir_entry *entry = ir_table_find(&writer->objects, object, NULL, 0);
	return entry && entry->first ? ((const struct object_entry *)entry->value)->id : SIZE_MAX;
}

static int term_id(struct sink *out, const struct writer *writer, const struct ir_term *term)
{
	size_t id = ir_module_graph_term_id(&writer->graph, term);
	return (!term || id != SIZE_MAX) && number(out, id == SIZE_MAX ? UINT64_MAX : id);
}

static int namespace_write(struct sink *out, const struct writer *writer, const struct ir_namespace *space)
{
	if (!number(out, space->count)) return 0;
	for (size_t i = 0; i < space->count; ++i)
		if (!word(out, space->items[i].name, space->items[i].length) || !term_id(out, writer, space->items[i].term)) return 0;
	return 1;
}

static int source_write(struct sink *out, const struct writer *writer, const struct ir_source_view *view)
{
	if (!number(out, view->present != 0) || !view->present) return !out->failed;
	if (!number(out, view->end_line) || !number(out, view->end_column) || !number(out, view->count)) return 0;
	for (size_t i = 0; i < view->count; ++i) {
		const struct ir_source_token *token = &view->tokens[i];
		if (!number(out, token->kind) || !word(out, token->text, token->length) ||
			!number(out, token->line) || !number(out, token->column) || !number(out, token->role) ||
			!number(out, token->binding == SIZE_MAX ? UINT64_MAX : token->binding) ||
			!term_id(out, writer, token->resolved) || !term_id(out, writer, token->origin)) return 0;
	}
	if (!number(out, view->item_count)) return 0;
	for (size_t i = 0; i < view->item_count; ++i) {
		const struct ir_source_item *item = &view->items[i];
		if (!number(out, item->kind) || !number(out, item->first) || !number(out, item->count) ||
			!number(out, item->name == SIZE_MAX ? UINT64_MAX : item->name) ||
			!term_id(out, writer, item->term) || !term_id(out, writer, item->type) || !term_id(out, writer, item->result)) return 0;
	}
	return 1;
}

static int section_write(struct sink *out, const struct writer *writer, enum section_kind section)
{
	const struct ir_module_graph *graph = &writer->graph;
	if (section == META) {
		if (!number(out, 1) || !number(out, 3) || !number(out, writer->catalog_count)) return 0;
		for (size_t i = 0; i < writer->catalog_count; ++i)
			if (!string(out, writer->catalog[i]->name) || !number(out, writer->catalog[i]->kind)) return 0;
	} else if (section == OBJECTS) {
		if (!number(out, writer->count)) return 0;
		for (size_t i = 0; i < writer->count; ++i) {
			const struct object_entry *entry = writer->entries[i];
			if (entry->owned) {
				if (!number(out, OWNED) || !number(out, entry->codec) || !string(out, entry->owned->literal)) return 0;
			} else if (entry->name) {
				if (!number(out, INTRINSIC) || !string(out, entry->name)) return 0;
			} else if (!number(out, PLAIN_BINDER)) return 0;
		}
	} else if (section == TERMS) {
		if (!number(out, graph->count)) return 0;
		for (size_t i = 0; i < graph->count; ++i) {
			const struct ir_term *term = graph->nodes[i]->term;
			if (!number(out, term->kind)) return 0;
			if (term->kind == IR_REFERENCE) {
				if (!number(out, object_id(writer, term->as.reference))) return 0;
			} else if (term->kind == IR_LAMBDA) {
				if (!number(out, object_id(writer, term->as.lambda.binder)) || !term_id(out, writer, term->as.lambda.body)) return 0;
			} else if (term->kind == IR_APPLICATION) {
				if (!term_id(out, writer, term->as.application.function) || !term_id(out, writer, term->as.application.argument)) return 0;
			} else return 0;
		}
	} else if (section == MODULES) {
		if (!number(out, graph->module_count) || !number(out, graph->module_count - 1)) return 0;
		for (size_t i = 0; i < graph->module_count; ++i) {
			const struct ir_module *module = graph->module_records[i]->module;
			if (!number(out, module->artifact != 0) || !number(out, module->dependency_count)) return 0;
			for (size_t j = 0; j < module->dependency_count; ++j)
				if (!number(out, ir_module_graph_module_id(graph, module->dependencies[j]))) return 0;
			if (module->artifact) {
				if (!number(out, 0) || !number(out, 0)) return 0;
			} else if (!namespace_write(out, writer, &module->names) || !namespace_write(out, writer, &module->identities)) return 0;
			if (!number(out, module->count)) return 0;
			for (size_t j = 0; j < module->count; ++j) {
				const struct ir_statement *s = &module->statements[j];
				if ((unsigned)s->kind > IR_REQUIRED || !s->term ||
					((s->kind == IR_DEFINITION) != (s->name != NULL)) ||
					((s->kind == IR_EXPECTATION || s->kind == IR_ASSURANCE) != (s->type != NULL)) ||
					!number(out, s->kind) || !string(out, s->name) || !term_id(out, writer, s->term) || !term_id(out, writer, s->type)) return 0;
			}
		}
	} else {
		if (!number(out, graph->module_count)) return 0;
		for (size_t i = 0; i < graph->module_count; ++i)
			if (!source_write(out, writer, &graph->module_records[i]->module->source)) return 0;
	}
	return !out->failed;
}

int ir_artifact_magic(const void *bytes, size_t length)
{
	return bytes && length >= sizeof(magic) && !memcmp(bytes, magic, sizeof(magic));
}

int ir_artifact_write(FILE *file, const struct ir_module *module, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!file || !module || !module->pi) return 0;
	struct writer writer = {.graph = {.scratch = ir_graph_create(), .diagnostic = diagnostic, .include_source = 1}};
	struct sink out = {.file = file}; int result = 0;
	if (!writer.graph.scratch || !ir_module_graph_collect(&writer.graph, module) ||
		!ir_module_graph_prepare(&writer.graph, module->pi->language)) goto done;
	for (size_t i = 0; i < writer.graph.variable_count; ++i)
		if (!object_add(&writer, module->pi->language, writer.graph.variables[i]->object)) goto done;
	for (size_t i = 0; i < writer.graph.count; ++i) {
		const struct ir_term *term = writer.graph.nodes[i]->term;
		if (term->kind == IR_REFERENCE && !object_add(&writer, module->pi->language, term->as.reference)) goto done;
	}
	if (!put(&out, magic, sizeof(magic)) || !number(&out, SECTION_COUNT)) goto done;
	for (size_t i = 0; i < SECTION_COUNT; ++i) {
		struct sink size = {0};
		if (!section_write(&size, &writer, (enum section_kind)i) || !put(&out, tags[i], 4) ||
			!number(&out, size.size) || !section_write(&out, &writer, (enum section_kind)i)) goto done;
	}
	result = !ferror(file);
done:
	if (!result && !diagnostic->message) diagnostic->message = "artifact allocation, reference or output failure";
	free(writer.entries); free(writer.catalog); free(writer.objects.entries); free(writer.codecs.entries);
	ir_module_graph_destroy(&writer.graph); return result;
}

void ir_artifact_init(struct ir_artifact *artifact, struct ir_pi *pi)
{
	*artifact = (struct ir_artifact){.pi = pi};
}

void ir_artifact_destroy(struct ir_artifact *artifact)
{
	for (size_t i = 0; i < artifact->count; ++i) ir_module_destroy(&artifact->modules[i]);
	free(artifact->modules); *artifact = (struct ir_artifact){0};
}

struct ir_module *ir_artifact_root(const struct ir_artifact *artifact)
{
	return artifact && artifact->root < artifact->count ? &artifact->modules[artifact->root] : NULL;
}

int ir_artifact_visit_roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct ir_artifact *artifact = state;
	struct ir_module *root = ir_artifact_root(artifact);
	return !root || ir_module_visit_roots(root, visit, work);
}

struct reader {
	struct ir_artifact artifact;
	unsigned source_schema;
	const struct ir_codec **catalog;
	size_t catalog_count;
	const struct ir_object **objects;
	size_t object_count;
	const struct ir_term **terms;
	size_t term_count;
};

static int catalog_read(struct reader *reader, struct input *in)
{
	uint64_t core, source;
	if (!read_number(in, &core) || core != 1 || !read_number(in, &source) || (source != 2 && source != 3) ||
		!count(in, 17, &reader->catalog_count)) return 0;
	reader->source_schema = (unsigned)source;
	if (reader->catalog_count) {
		reader->catalog = ir_calloc(reader->catalog_count, sizeof(*reader->catalog));
		if (!reader->catalog) return 0;
	}
	const struct ir_language *language = reader->artifact.pi->language;
	struct ir_table seen = {0}; int result = 0;
	for (size_t i = 0; i < reader->catalog_count; ++i) {
		const char *name; size_t length; uint64_t kind;
		if (!read_word(in, &name, &length) || !ir_identifier(name, length) || !read_number(in, &kind)) goto done;
		const struct ir_codec *codec = NULL;
		for (size_t j = 0; j < language->codec_count; ++j)
			if (strlen(language->codecs[j].name) == length && !memcmp(language->codecs[j].name, name, length)) {
				codec = &language->codecs[j]; break;
			}
		if (!codec || codec->kind != kind) goto done;
		struct ir_entry *prior = ir_table_find(&seen, codec, NULL, 0);
		if ((prior && prior->first) || !ir_table_put(&seen, codec, NULL, 0, codec)) goto done;
		reader->catalog[i] = codec;
	}
	result = !in->left;
done:
	free(seen.entries); return result;
}

static int objects_read(struct reader *reader, struct input *in)
{
	if (!count(in, 8, &reader->object_count)) return 0;
	if (reader->object_count) {
		reader->objects = ir_calloc(reader->object_count, sizeof(*reader->objects));
		if (!reader->objects) return 0;
	}
	struct ir_language *language = reader->artifact.pi->language;
	struct ir_table seen = {0}; int result = 0;
	for (size_t i = 0; i < reader->object_count; ++i) {
		uint64_t form; const struct ir_object *object = NULL;
		if (!read_number(in, &form)) goto done;
		if (form == PLAIN_BINDER) object = ir_object_create(language->graph, IR_BINDER, NULL, NULL);
		else {
			const char *text; size_t length;
			if (form == INTRINSIC) {
				if (!read_word(in, &text, &length) || !ir_identifier(text, length)) goto done;
				const struct ir_term *term = ir_language_resolve(language, text, length);
				if (!term || term->kind != IR_REFERENCE || term->as.reference->kind != IR_SEMANTIC) goto done;
				object = term->as.reference;
			} else if (form == OWNED) {
				size_t codec;
				if (!read_size(in, &codec) || codec >= reader->catalog_count ||
					!read_word(in, &text, &length) || !ir_identifier(text, length)) goto done;
				const struct ir_codec *owner = reader->catalog[codec];
				object = ir_language_object(language, owner->name, strlen(owner->name), text, length);
				if (!object || object->kind != owner->kind) goto done;
			} else goto done;
		}
		if (!object) goto done;
		struct ir_entry *prior = ir_table_find(&seen, object, NULL, 0);
		if ((prior && prior->first) || !ir_table_put(&seen, object, NULL, 0, object)) goto done;
		reader->objects[i] = object;
	}
	result = !in->left;
done:
	free(seen.entries); return result;
}

static int terms_read(struct reader *reader, struct input *in)
{
	if (!count(in, 16, &reader->term_count)) return 0;
	if (reader->term_count) {
		reader->terms = ir_calloc(reader->term_count, sizeof(*reader->terms));
		if (!reader->terms) return 0;
	}
	struct ir_graph *graph = reader->artifact.pi->language->graph;
	for (size_t i = 0; i < reader->term_count; ++i) {
		uint64_t kind; size_t first, second; const struct ir_term *term;
		if (!read_number(in, &kind) || !read_size(in, &first)) return 0;
		if (kind == IR_REFERENCE) {
			if (first >= reader->object_count) return 0;
			term = ir_reference(graph, reader->objects[first]);
		} else if (kind == IR_LAMBDA) {
			if (first >= reader->object_count || reader->objects[first]->kind != IR_BINDER ||
				!read_size(in, &second) || second >= i) return 0;
			term = ir_lambda(graph, reader->objects[first], reader->terms[second]);
		} else if (kind == IR_APPLICATION) {
			if (first >= i || !read_size(in, &second) || second >= i) return 0;
			term = ir_application(graph, reader->terms[first], reader->terms[second]);
		} else return 0;
		if (!term) return 0;
		reader->terms[i] = term;
	}
	return !in->left;
}

static int read_term(const struct reader *reader, struct input *in, const struct ir_term **term)
{
	size_t id;
	if (!read_index(in, &id) || (id != SIZE_MAX && id >= reader->term_count)) return 0;
	*term = id == SIZE_MAX ? NULL : reader->terms[id]; return 1;
}

static int namespace_read(struct reader *reader, struct input *in, struct ir_namespace *space)
{
	size_t entries;
	if (!count(in, 17, &entries)) return 0;
	for (size_t i = 0; i < entries; ++i) {
		const char *name; size_t length; const struct ir_term *term;
		if (!read_word(in, &name, &length) || !ir_identifier(name, length) ||
			!read_term(reader, in, &term) || !term ||
			!ir_namespace_add(space, reader->artifact.pi->language->graph, name, length, term)) return 0;
	}
	return 1;
}

static int modules_read(struct reader *reader, struct input *in)
{
	size_t modules, root;
	if (!count(in, 40, &modules) || !modules || !read_size(in, &root) || root != modules - 1 ||
		modules > SIZE_MAX / sizeof(*reader->artifact.modules)) return 0;
	reader->artifact.modules = ir_calloc(modules, sizeof(*reader->artifact.modules));
	if (!reader->artifact.modules) return 0;
	reader->artifact.count = modules; reader->artifact.root = root;
	for (size_t i = 0; i < modules; ++i) ir_module_init(&reader->artifact.modules[i], reader->artifact.pi);
	for (size_t i = 0; i < modules; ++i) {
		struct ir_module *module = &reader->artifact.modules[i]; uint64_t native;
		if (!read_number(in, &native) || native > 1 || !count(in, 8, &module->dependency_count)) return 0;
		module->artifact = (int)native;
		if (module->dependency_count) {
			module->dependencies = ir_calloc(module->dependency_count, sizeof(*module->dependencies));
			if (!module->dependencies) return 0;
			module->dependency_capacity = module->dependency_count;
		}
		for (size_t j = 0; j < module->dependency_count; ++j) {
			size_t id;
			if (!read_size(in, &id) || id >= i) return 0;
			module->dependencies[j] = &reader->artifact.modules[id];
		}
		if (!namespace_read(reader, in, &module->names) || !namespace_read(reader, in, &module->identities)) return 0;
		size_t statements;
		if (!count(in, 32, &statements)) return 0;
		for (size_t j = 0; j < statements; ++j) {
			uint64_t kind; const char *name; size_t length;
			const struct ir_term *term, *type;
			if (!read_number(in, &kind) || kind > IR_REQUIRED || !read_word(in, &name, &length) ||
				!read_term(reader, in, &term) || !term || !read_term(reader, in, &type) ||
				((kind == IR_DEFINITION) != (length != 0)) ||
				((kind == IR_EXPECTATION || kind == IR_ASSURANCE) != (type != NULL))) return 0;
			char *copy = NULL;
			if (length) {
				if (!ir_identifier(name, length) || length == SIZE_MAX) return 0;
				copy = ir_graph_allocate(reader->artifact.pi->language->graph, length + 1);
				if (!copy) return 0;
				memcpy(copy, name, length); copy[length] = 0;
			}
			if (!ir_module_emit(module, NULL, (enum ir_statement_kind)kind, copy, term, type)) return 0;
		}
	}
	/* Module reachability is a flat postorder pass, not another Core traversal. */
	unsigned char *reachable = ir_calloc(modules, 1); if (!reachable) return 0;
	reachable[root] = 1; int result = !in->left;
	for (size_t i = modules; i; --i) {
		if (!reachable[i - 1]) { result = 0; break; }
		const struct ir_module *module = &reader->artifact.modules[i - 1];
		for (size_t j = 0; j < module->dependency_count; ++j)
			reachable[module->dependencies[j] - reader->artifact.modules] = 1;
	}
	free(reachable); return result;
}

static int source_read(struct reader *reader, struct input *in, struct ir_source_view *view)
{
	uint64_t present;
	if (!read_number(in, &present) || present > 1) return 0;
	if (!present) return 1;
	view->present = 1; size_t tokens;
	if (!read_size(in, &view->end_line) || !read_size(in, &view->end_column) ||
		!count(in, reader->source_schema == 3 ? 64 : 56, &tokens)) return 0;
	for (size_t i = 0; i < tokens; ++i) {
		uint64_t kind, role; size_t line, column, binding, length; const char *text; const struct ir_term *resolved;
		if (!read_number(in, &kind) || kind > INT_MAX || !read_word(in, &text, &length) ||
			!read_size(in, &line) || !read_size(in, &column) || !read_number(in, &role) || role > IR_SOURCE_SELF ||
			!read_index(in, &binding) || !read_term(reader, in, &resolved) ||
			!ir_source_view_token(view, reader->artifact.pi->language->graph, (int)kind, text, length, line, column)) return 0;
		view->tokens[i].role = (enum ir_source_role)role;
		view->tokens[i].binding = binding; view->tokens[i].resolved = resolved;
		if (reader->source_schema == 3 && !read_term(reader, in, &view->tokens[i].origin)) return 0;
	}
	size_t items;
	if (!count(in, 56, &items)) return 0;
	for (size_t i = 0; i < items; ++i) {
		uint64_t kind; size_t first, size, name; const struct ir_term *term, *type, *result;
		if (!read_number(in, &kind) || kind > IR_SOURCE_IMPORT || !read_size(in, &first) ||
			!read_size(in, &size) || !read_index(in, &name) || !read_term(reader, in, &term) ||
			!read_term(reader, in, &type) || !read_term(reader, in, &result) ||
			!ir_source_view_item(view, (enum ir_source_item_kind)kind, first, size, name, term, type)) return 0;
		view->items[i].result = result;
	}
	return ir_source_view_valid(view);
}

int ir_artifact_read(struct ir_artifact *artifact, const void *bytes, size_t length, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!artifact || !artifact->pi || !ir_artifact_magic(bytes, length)) {
		diagnostic->message = "invalid structured artifact header"; return 0;
	}
	struct input in = {(const unsigned char *)bytes + sizeof(magic), length - sizeof(magic)}, sections[SECTION_COUNT] = {{0}};
	struct reader reader = {.artifact = {.pi = artifact->pi}};
	struct ir_memory_scope memory; ir_memory_begin(&memory, SIZE_MAX);
	uint64_t n; unsigned seen = 0; int result = 0;
	if (!read_number(&in, &n) || n < SECTION_COUNT - 1 || n > SECTION_COUNT) goto done;
	for (uint64_t i = 0; i < n; ++i) {
		char tag[4]; size_t size, section;
		if (!take(&in, tag, sizeof(tag)) || !read_size(&in, &size) || size > in.left) goto done;
		for (section = 0; section < SECTION_COUNT; ++section) if (!memcmp(tag, tags[section], 4)) break;
		if (section == SECTION_COUNT || (seen & (1u << section))) goto done;
		seen |= 1u << section; sections[section] = (struct input){in.bytes, size};
		in.bytes += size; in.left -= size;
	}
	if (in.left || (seen & 15) != 15 || !catalog_read(&reader, &sections[META]) ||
		!objects_read(&reader, &sections[OBJECTS]) || !terms_read(&reader, &sections[TERMS]) ||
		!modules_read(&reader, &sections[MODULES])) goto done;
	if (seen & (1u << SOURCE)) {
		size_t modules;
		if (!read_size(&sections[SOURCE], &modules) || modules != reader.artifact.count) goto done;
		for (size_t i = 0; i < modules; ++i)
			if (!source_read(&reader, &sections[SOURCE], &reader.artifact.modules[i].source)) goto done;
		if (sections[SOURCE].left) goto done;
	}
	result = 1;
done:
	if (ir_memory_end(&memory)) { result = 0; diagnostic->message = "structured artifact allocation failure"; }
	free(reader.catalog); free(reader.objects); free(reader.terms);
	if (result) {
		ir_artifact_destroy(artifact); *artifact = reader.artifact;
		reader.artifact = (struct ir_artifact){0};
	} else if (!diagnostic->message) diagnostic->message = "invalid structured artifact graph, owner or source records";
	ir_artifact_destroy(&reader.artifact); return result;
}

int ir_artifact_load(struct ir_artifact *artifact, const char *path, size_t import_count,
	const struct ir_module *const *imports, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!artifact || !artifact->pi || (import_count && !imports)) return 0;
	/* A replacement cannot borrow storage that it destroys on publication. */
	for (size_t i = 0; i < import_count; ++i)
		for (size_t j = 0; j < artifact->count; ++j)
			if (imports[i] == &artifact->modules[j]) { diagnostic->message = "import belongs to replaced bundle"; return 0; }
	unsigned char *bytes = NULL; size_t size = 0;
	if (!ir_file_read(path, &bytes, &size, diagnostic)) return 0;
	int result;
	if (ir_artifact_magic(bytes, size)) result = ir_artifact_read(artifact, bytes, size, diagnostic);
	else {
		struct ir_artifact source = {.pi = artifact->pi, .modules = ir_calloc(1, sizeof(*source.modules))};
		result = 0;
		if (source.modules) {
			source.count = 1; ir_module_init(source.modules, source.pi);
			result = ir_module_read(source.modules, (const char *)bytes, size, import_count, imports, diagnostic);
		}
		if (result) { ir_artifact_destroy(artifact); *artifact = source; source = (struct ir_artifact){0}; }
		ir_artifact_destroy(&source);
	}
	free(bytes);
	if (!result && !diagnostic->message) diagnostic->message = "artifact input allocation failure";
	return result;
}

static int write_file(FILE *file, const void *state, struct ir_diagnostic *diagnostic)
{
	return ir_artifact_write(file, state, diagnostic);
}

int ir_artifact_save(const char *path, const struct ir_module *module, struct ir_diagnostic *diagnostic)
{
	return ir_file_save(path, module, write_file, diagnostic);
}
