#include "module.h"
#include "source_rebuild.h"
#include "store.h"
#include "declaration.h"
#include "memory.h"
#include "stage_symbols.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum token_kind {
	IDENT = IR_SOURCE_IDENT, INTRINSIC = IR_SOURCE_INTRINSIC,
	ASSIGN = IR_SOURCE_ASSIGN, EXPECT = IR_SOURCE_EXPECT, ASSURE = IR_SOURCE_ASSURE,
	ARROW = IR_SOURCE_ARROW, LAMBDA_ARROW = IR_SOURCE_LAMBDA_ARROW,
	EQUAL = IR_SOURCE_EQUAL, BAD = IR_SOURCE_BAD
};
struct token { int kind; const char *text; size_t length, line, column, ordinal; };
struct reader {
	const char *source;
	size_t length, offset, line, column;
	struct token token;
	const char *error;
	const struct ir_source_view *presentation;
	size_t position;
};
struct local { const char *name; size_t length; const struct ir_term *term, *ih; size_t site; };
struct parser {
	struct reader reader;
	struct ir_module *module;
	struct local *locals;
	size_t local_count, local_capacity, depth;
	size_t import_count;
	const struct ir_module *const *imports;
	struct ir_diagnostic *diagnostic;
	const struct ir_term *data_self;
	size_t *name_sites, site_capacity;
	const struct ir_source_view *source_seed;
	struct ir_table declarations;
	struct ir_table origins, constructions;
	const struct ir_term *origin;
	const struct ir_term *import_result;
	int missing_origin;
};

static int letter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int name_char(int c) { return letter(c) || (c >= '0' && c <= '9'); }
static int peek(const struct reader *r, size_t n) { return n < r->length - r->offset ? (unsigned char)r->source[r->offset + n] : 0; }
static void consume(struct reader *r)
{
	if (peek(r, 0) == '\n') { ++r->line; r->column = 1; }
	else ++r->column;
	++r->offset;
}

static void next(struct reader *r)
{
	if (r->error) { r->token.kind = BAD; return; }
	if (r->presentation) {
		const struct ir_source_view *view = r->presentation;
		r->token = (struct token){.ordinal = view->count, .line = view->end_line, .column = view->end_column};
		if (r->position < view->count) {
			const struct ir_source_token *token = &view->tokens[r->position];
			r->token = (struct token){token->kind, token->text, token->length,
				token->line, token->column, r->position++};
		}
		return;
	}
	for (;;) {
		int c = peek(r, 0);
		if (c == ' ' || c == '\n' || c == '\r' || c == '\t') { consume(r); continue; }
		if (c == '/' && peek(r, 1) == '/') {
			while (peek(r, 0) && peek(r, 0) != '\n') consume(r);
			continue;
		}
		if (c == '/' && peek(r, 1) == '*') {
			consume(r); consume(r);
			while (peek(r, 0) && !(peek(r, 0) == '*' && peek(r, 1) == '/')) consume(r);
			if (!peek(r, 0)) { r->error = "unterminated comment"; r->token.kind = BAD; return; }
			consume(r); consume(r); continue;
		}
		break;
	}
	r->token = (struct token){.text = r->source + r->offset, .line = r->line, .column = r->column};
	int c = peek(r, 0);
	if (!c) return;
	if (letter(c) || (c == '#' && letter(peek(r, 1)))) {
		r->token.kind = c == '#' ? INTRINSIC : IDENT;
		if (c == '#') { consume(r); r->token.text = r->source + r->offset; }
		while (name_char(peek(r, 0))) consume(r);
		r->token.length = (size_t)(r->source + r->offset - r->token.text);
		return;
	}
	consume(r);
	r->token.kind = c; r->token.length = 1;
	int pair = 0;
	if (c == ':' && peek(r, 0) == '=') pair = ASSIGN;
	if (c == ':' && peek(r, 0) == ':') pair = EXPECT;
	if (c == '-' && peek(r, 0) == '>') pair = ARROW;
	if (c == '=' && peek(r, 0) == '>') pair = LAMBDA_ARROW;
	if (c == '=' && peek(r, 0) == '=') pair = EQUAL;
	if (pair) {
		consume(r); r->token.kind = pair; r->token.length = 2;
		if (pair == EXPECT && peek(r, 0) == ':') {
			consume(r); r->token.kind = ASSURE; r->token.length = 3;
			if (peek(r, 0) == ':') { r->error = "unsupported colon sequence"; r->token.kind = BAD; }
		}
	}
	else if (!strchr("@;():\\{}.*&", c)) { r->error = "unsupported token in current grammar"; r->token.kind = BAD; }
}

static int fail(struct parser *p, const char *message)
{
	if (!p->diagnostic->message) *p->diagnostic = (struct ir_diagnostic){message, p->reader.token.line, p->reader.token.column};
	return 0;
}

static int require(struct parser *p, int kind, const char *message)
{
	if (p->reader.token.kind != kind) return fail(p, message);
	next(&p->reader);
	return 1;
}

static int named(struct token token, const char *name)
{
	return token.length == strlen(name) && !memcmp(token.text, name, token.length);
}

void ir_module_init(struct ir_module *module, struct ir_pi *pi) { *module = (struct ir_module){.pi = pi}; }
void ir_module_destroy(struct ir_module *module)
{
	ir_namespace_destroy(&module->names); ir_namespace_destroy(&module->identities);
	free(module->statements); free(module->dependencies);
	ir_source_view_destroy(&module->source);
	*module = (struct ir_module){0};
}

static void source_mark(struct parser *p, struct token token, enum ir_source_role role,
	const struct ir_term *resolved, size_t binding)
{
	if (!p->module->source.present) return;
	struct ir_source_token *item = &p->module->source.tokens[token.ordinal];
	item->role = role; item->resolved = resolved; item->binding = binding;
}

/* Exact source construction identity is independent of alpha-equal typed
 * values. Aliases supply their selected lexical origin explicitly. */
static int source_origin(struct parser *p, struct token site, const struct ir_term *term,
	const struct ir_term *preferred, int construction)
{
	if (!p->module->source.present) { p->origin = NULL; p->missing_origin = 0; return 1; }
	const struct ir_term *origin = NULL;
	if (p->source_seed) {
		origin = p->source_seed->tokens[site.ordinal].origin;
		if (origin && preferred && origin != preferred) return fail(p, "inconsistent source construction origin");
	} else if (preferred) origin = preferred;
	else if (!p->missing_origin) {
		struct ir_entry *entry = ir_table_find(&p->origins, term, NULL, 0);
		origin = entry && entry->first ? entry->value : ir_declaration(p->module->pi->language);
		if (!origin) return fail(p, "source origin allocation failure");
	}
	if (origin && construction) {
		struct ir_entry *entry = ir_table_find(&p->constructions, origin, NULL, 0);
		if (entry && entry->first && entry->value != term) return fail(p, "source origin merges independent constructions");
		if (!ir_table_put(&p->constructions, origin, NULL, 0, term) ||
			!ir_table_put(&p->origins, term, NULL, 0, origin)) return fail(p, "source origin allocation failure");
	}
	p->module->source.tokens[site.ordinal].origin = origin;
	p->origin = origin; p->missing_origin = !origin;
	return 1;
}

static int source_name(struct parser *p, struct token name, const struct ir_term *term)
{
	if (!p->module->source.present) return 1;
	size_t count = p->module->names.count;
	if (!ir_reserve((void **)&p->name_sites, &p->site_capacity, count, sizeof(*p->name_sites)))
		return fail(p, "allocation failure");
	p->name_sites[count - 1] = name.ordinal;
	source_mark(p, name, IR_SOURCE_BINDER, term, name.ordinal);
	return source_origin(p, name, term, p->origin, !p->origin && !p->missing_origin);
}

static int source_item(struct parser *p, size_t first, enum ir_source_item_kind kind,
	size_t name, const struct ir_term *term, const struct ir_term *type)
{
	if (!p->module->source.present) return 1;
	return ir_source_view_item(&p->module->source, kind, first,
		p->reader.token.ordinal - first, name, term, type) || fail(p, "invalid source item or allocation failure");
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

static int append(struct parser *p, enum ir_statement_kind kind, struct token name,
	const struct ir_term *term, const struct ir_term *type)
{
	struct ir_module *module = p->module;
	if (!term || !ir_reserve((void **)&module->statements, &module->capacity, module->count + 1, sizeof(*module->statements)))
		return fail(p, "allocation failure");
	const char *label = NULL;
	if (kind == IR_DEFINITION) {
		if (!ir_namespace_add(&module->names, module->pi->language->graph, name.text, name.length, term)) return fail(p, "allocation failure");
		if (!source_name(p, name, term)) return 0;
		label = module->names.items[module->names.count - 1].name;
	}
	module->statements[module->count++] = (struct ir_statement){kind, label, term, type};
	return 1;
}

static const struct ir_term *expression(struct parser *);
static const struct ir_term *expression_mode(struct parser *, int eliminate);
static const struct ir_term *atom(struct parser *);

static const struct ir_object *bind(struct parser *p, struct token name)
{
	struct ir_graph *graph = p->module->pi->language->graph;
	const struct ir_term *identity = p->module->artifact ? ir_namespace_find(&p->module->identities, name.text, name.length) : NULL;
	if (identity && identity->as.reference->kind != IR_BINDER) {
		fail(p, "lambda requires a binder identity"); return NULL;
	}
	const struct ir_object *binder = identity ? identity->as.reference : ir_object_create(graph, IR_BINDER, NULL, NULL);
	const struct ir_term *term = binder ? ir_reference(graph, binder) : NULL;
	if (!term || !ir_reserve((void **)&p->locals, &p->local_capacity, p->local_count + 1, sizeof(*p->locals))) {
		fail(p, "allocation failure"); return NULL;
	}
	p->locals[p->local_count++] = (struct local){name.text, name.length, term, NULL, name.ordinal};
	source_mark(p, name, IR_SOURCE_BINDER, term, name.ordinal);
	p->missing_origin = 0;
	if (!source_origin(p, name, term, NULL, 1)) return NULL;
	return binder;
}

static int identity_record(struct parser *p, int owned)
{
	next(&p->reader);
	struct token name = p->reader.token;
	struct ir_module *module = p->module;
	if (name.kind != IDENT || ir_namespace_find(&module->identities, name.text, name.length) ||
		ir_namespace_find(&module->names, name.text, name.length)) return fail(p, "invalid/duplicate object identity");
	next(&p->reader);
	const struct ir_object *object;
	if (owned) {
		struct token codec = p->reader.token;
		if (!require(p, INTRINSIC, "expected object codec")) return 0;
		struct token literal = p->reader.token;
		if (!require(p, IDENT, "expected object payload literal") || !require(p, ';', "expected ';'")) return 0;
		object = ir_language_object(module->pi->language, codec.text, codec.length, literal.text, literal.length);
		if (!object) return fail(p, "unknown object codec or invalid payload");
	} else {
		if (!require(p, ';', "expected ';'")) return 0;
		object = ir_object_create(module->pi->language->graph, IR_BINDER, NULL, NULL);
	}
	const struct ir_term *term = object ? ir_reference(module->pi->language->graph, object) : NULL;
	return term && ir_namespace_add(&module->identities, module->pi->language->graph, name.text, name.length, term)
		? 1 : fail(p, "allocation failure");
}

static const struct ir_term *syntax_apply(struct parser *p, const char *name, size_t count,
	const struct ir_term *const *arguments)
{
	struct ir_language *language = p->module->pi->language;
	const struct ir_term *term = ir_language_resolve(language, name, strlen(name));
	for (size_t i = 0; term && i < count; ++i) term = ir_application(language->graph, term, arguments[i]);
	if (!term) fail(p, "unavailable source owner or allocation failure");
	return term;
}

static const struct ir_term *constructor_label(struct parser *p, struct token name)
{
	static const char prefix[] = "constructor_label_v1_";
	if (name.length > SIZE_MAX - (sizeof(prefix) - 1)) { fail(p, "constructor name too long"); return NULL; }
	size_t length = sizeof(prefix) - 1 + name.length;
	char *text = ir_malloc(length);
	if (!text) { fail(p, "allocation failure"); return NULL; }
	memcpy(text, prefix, sizeof(prefix) - 1); memcpy(text + sizeof(prefix) - 1, name.text, name.length);
	const struct ir_term *term = ir_language_resolve(p->module->pi->language, text, length);
	free(text);
	if (!term) fail(p, "constructor label owner unavailable");
	source_mark(p, name, IR_SOURCE_LABEL, term, SIZE_MAX);
	return term;
}

static const struct ir_term *declaration(struct parser *p, struct token site)
{
	struct ir_graph *graph = p->module->pi->language->graph;
	struct source_index { const struct ir_term *domain; const struct ir_object *binder; };
	struct source_index *indices = NULL;
	size_t count = 0, capacity = 0, locals = p->local_count;
	const struct ir_term *saved = p->data_self, *result = NULL;
	while (p->reader.token.kind == '\\' || p->reader.token.kind == '@') {
		if (p->reader.token.kind == '@') next(&p->reader);
		if (!require(p, '\\', "expected index lambda")) goto done;
		struct token name = p->reader.token;
		if (!require(p, IDENT, "expected index binder") || !require(p, ':', "expected index domain")) goto done;
		const struct ir_term *domain = expression(p);
		if (!domain || !require(p, LAMBDA_ARROW, "expected '=>' after index domain")) goto done;
		const struct ir_object *binder = bind(p, name);
		if (!binder || !ir_reserve((void **)&indices, &capacity, count + 1, sizeof(*indices))) goto done;
		indices[count++] = (struct source_index){domain, binder};
	}
	if (!require(p, '{', "expected constructor block")) goto done;
	const struct ir_term *seal = NULL;
	if (p->source_seed) {
		const struct ir_source_token *token = &p->source_seed->tokens[site.ordinal];
		seal = token->resolved;
		struct ir_entry *prior = ir_table_find(&p->declarations, seal, NULL, 0);
		if (token->role != IR_SOURCE_NOMINAL || !ir_declaration_view(seal) || (prior && prior->first)) {
			fail(p, "invalid or repeated source declaration identity"); goto done;
		}
		if (!ir_table_put(&p->declarations, seal, NULL, 0, seal)) goto done;
	} else seal = ir_declaration(p->module->pi->language);
	source_mark(p, site, IR_SOURCE_NOMINAL, seal, SIZE_MAX);
	const struct ir_object *self = ir_object_create(graph, IR_BINDER, NULL, NULL);
	p->data_self = self ? ir_reference(graph, self) : NULL;
	const struct ir_term *empty = syntax_apply(p, "data_schemas_empty_v1", 0, NULL), *reversed = empty;
	const struct ir_term *captures = syntax_apply(p, "data_captures_empty_v1", 0, NULL);
	for (size_t i = locals; captures && i; --i)
		captures = syntax_apply(p, "data_captures_push_v1", 2, (const struct ir_term *[]){p->locals[i - 1].term, captures});
	if (!seal || !p->data_self || !empty || !captures) goto done;
	while (p->reader.token.kind != '}') {
		struct token name = p->reader.token;
		if (!require(p, IDENT, "expected constructor name") || !require(p, ':', "expected ':' after constructor name")) goto done;
		const struct ir_term *body = expression(p);
		if (!body || !require(p, ';', "expected ';' after constructor type")) goto done;
		/* Bind only free declaration indices, including the dependencies of
		 * later used domains. Shadowing uses exact binder identities. */
		for (size_t i = count; body && i; --i) {
			int occurs = ir_free_occurs(body, indices[i - 1].binder);
			if (occurs < 0) goto done;
			if (occurs) body = ir_pi_type(p->module->pi, indices[i - 1].domain, indices[i - 1].binder, body);
		}
		const struct ir_term *label = constructor_label(p, name), *abstraction = body ? ir_lambda(graph, self, body) : NULL;
		const struct ir_term *row = label && abstraction ? syntax_apply(p, "data_schema_row_v1", 2,
			(const struct ir_term *[]){label, abstraction}) : NULL;
		reversed = row ? syntax_apply(p, "data_schemas_push_v1", 2, (const struct ir_term *[]){row, reversed}) : NULL;
		if (!reversed) goto done;
	}
	if (!require(p, '}', "expected '}' after constructors")) goto done;
	const struct ir_term *rows = empty, *head, *a[2];
	while (reversed != empty) {
		if (!ir_spine(reversed, 2, &head, a)) goto done;
		rows = syntax_apply(p, "data_schemas_push_v1", 2, (const struct ir_term *[]){a[0], rows});
		if (!rows) goto done;
		reversed = a[1];
	}
	const struct ir_term *signature = syntax_apply(p, "data_indices_empty_v1", 0, NULL);
	for (size_t i = count; signature && i; --i)
		signature = ir_pi_type(p->module->pi, indices[i - 1].domain, indices[i - 1].binder, signature);
	result = signature ? syntax_apply(p, "data_declaration_v3", 4, (const struct ir_term *[]){seal, captures, signature, rows}) : NULL;
	p->missing_origin = 0;
	if (result && !source_origin(p, site, result, seal, 0)) result = NULL;
done:
	p->data_self = saved; p->local_count = locals; free(indices);
	if (!result) fail(p, "invalid datatype declaration or allocation failure");
	return result;
}

static const struct ir_term *block_tail(struct parser *p)
{
	if (++p->depth > 512) { --p->depth; fail(p, "syntax nesting exceeds current limit"); return NULL; }
	const struct ir_term *result = NULL;
	size_t locals = p->local_count;
	struct token name = p->reader.token;
	struct reader look = p->reader; next(&look);
	int definition = name.kind == IDENT && look.token.kind == ASSIGN;
	if (definition) { next(&p->reader); next(&p->reader); }
	const struct ir_term *first = expression(p);
	if (!first || !require(p, ';', "expected ';' after block statement")) goto done;
	if (!definition && p->reader.token.kind == '}') { result = first; goto done; }
	const struct ir_object *binder = definition ? bind(p, name)
		: ir_object_create(p->module->pi->language->graph, IR_BINDER, NULL, NULL);
	const struct ir_term *body = binder ? block_tail(p) : NULL;
	body = body ? ir_lambda(p->module->pi->language->graph, binder, body) : NULL;
	result = body ? syntax_apply(p, "source_let_v1", 2, (const struct ir_term *[]){first, body}) : NULL;
done:
	p->local_count = locals; --p->depth;
	return result;
}

static const struct ir_term *primary(struct parser *p)
{
	struct token token = p->reader.token;
	struct ir_language *language = p->module->pi->language;
	p->origin = NULL; p->missing_origin = 0;
	if (token.kind == '&') {
		if (++p->depth > 512) { --p->depth; fail(p, "syntax nesting exceeds current limit"); return NULL; }
		next(&p->reader);
		const struct ir_term *operand = atom(p);
		--p->depth;
		return operand ? syntax_apply(p, "source_quote_v1", 1, &operand) : NULL;
	}
	if (token.kind == '{') {
		next(&p->reader);
		const struct ir_term *body = block_tail(p);
		return body && require(p, '}', "expected '}' after block") ? body : NULL;
	}
	if (token.kind == IDENT) {
		next(&p->reader);
		for (size_t i = p->local_count; i; --i)
			if (p->locals[i - 1].length == token.length && !memcmp(p->locals[i - 1].name, token.text, token.length)) {
				source_mark(p, token, IR_SOURCE_REFERENCE, p->locals[i - 1].term, p->locals[i - 1].site);
				p->origin = ir_stage_graph_origin(language);
				if (!p->origin) { fail(p, "source graph origin vocabulary is unavailable"); return NULL; }
				p->missing_origin = p->module->source.present && !p->origin;
				return p->locals[i - 1].term;
			}
		const struct ir_named_term *entry = ir_namespace_lookup(&p->module->names, token.text, token.length);
		const struct ir_term *term = entry ? entry->term : NULL;
		size_t site = entry && p->module->source.present ? p->name_sites[entry - p->module->names.items] : SIZE_MAX;
		if (!term) term = ir_namespace_find(&p->module->identities, token.text, token.length);
		if (!term) fail(p, "unknown name");
		source_mark(p, token, IR_SOURCE_REFERENCE, term, site);
		p->origin = site != SIZE_MAX ? p->module->source.tokens[site].origin : NULL;
		p->missing_origin = site != SIZE_MAX && !p->origin;
		return term;
	}
	if (token.kind == INTRINSIC) {
		next(&p->reader);
		const struct ir_term *term = ir_language_resolve(language, token.text, token.length);
		if (!term) fail(p, "unknown intrinsic");
		source_mark(p, token, IR_SOURCE_REFERENCE, term, SIZE_MAX);
		return term;
	}
	if (token.kind == '@') {
		next(&p->reader);
		return p->reader.token.kind == '{' || p->reader.token.kind == '\\' ? declaration(p, token) : ir_universe(p->module->pi, "0");
	}
	if (token.kind == '*') {
		next(&p->reader);
		if (p->reader.token.kind == IDENT) {
			struct token name = p->reader.token;
			for (size_t i = p->local_count; i; --i) {
				struct local *local = &p->locals[i - 1];
				if (local->length != name.length || memcmp(local->name, name.text, name.length)) continue;
				if (local->ih) {
					next(&p->reader);
					source_mark(p, name, IR_SOURCE_INDUCTION, local->ih, local->site);
					return syntax_apply(p, "FORCE", 1, &local->ih);
				}
				break;
			}
		}
		if (!p->data_self) fail(p, "self marker requires a datatype declaration");
		source_mark(p, token, IR_SOURCE_SELF, p->data_self, SIZE_MAX);
		return p->data_self;
	}
	if (token.kind == '(') {
		next(&p->reader);
		struct reader look = p->reader;
		next(&look);
		if (p->reader.token.kind == IDENT && look.token.kind == ':') {
			struct token name = p->reader.token;
			next(&p->reader); next(&p->reader);
			const struct ir_term *domain = expression(p);
			if (!domain || !require(p, ')', "expected ')' after Pi domain") || !require(p, ARROW, "expected '->' after Pi binder")) return NULL;
			size_t locals = p->local_count;
			const struct ir_object *binder = bind(p, name);
			const struct ir_term *body = binder ? expression(p) : NULL;
			p->local_count = locals;
			const struct ir_term *type = body ? ir_pi_type(p->module->pi, domain, binder, body) : NULL;
			p->missing_origin = 0;
			return type && source_origin(p, token, type, NULL, 1) ? type : NULL;
		}
		const struct ir_term *term = expression(p);
		return term && require(p, ')', "expected ')'") ? term : NULL;
	}
	fail(p, p->reader.error ? p->reader.error : "expected term");
	return NULL;
}

static const struct ir_term *atom(struct parser *p)
{
	const struct ir_term *term = primary(p);
	while (term && p->reader.token.kind == '.') {
		struct token site = p->reader.token;
		next(&p->reader);
		struct token name = p->reader.token;
		if (!require(p, IDENT, "expected constructor member name")) return NULL;
		const struct ir_term *label = constructor_label(p, name);
		term = label ? syntax_apply(p, "data_member_v1", 2, (const struct ir_term *[]){term, label}) : NULL;
		p->missing_origin = 0;
		if (term && !source_origin(p, site, term, NULL, 1)) return NULL;
	}
	return term;
}

/* A universe/literal argument is distinct from a following match clause. */
static int starts_clause(const struct reader *reader)
{
	if (reader->token.kind != '@') return 0;
	struct reader look = *reader; next(&look);
	if (look.token.kind == '(') next(&look);
	if (look.token.kind != IDENT) return 0;
	do next(&look); while (look.token.kind == IDENT);
	return look.token.kind == LAMBDA_ARROW;
}

static const struct ir_term *elimination(struct parser *p, const struct ir_term *scrutinee)
{
	struct token site = p->reader.token;
	struct ir_graph *graph = p->module->pi->language->graph;
	const struct ir_term *empty = syntax_apply(p, "data_branches_empty_v1", 0, NULL), *reversed = empty;
	const struct ir_term *motive = syntax_apply(p, "data_match_infer_v1", 0, NULL);
	if (!empty || !motive) return NULL;
	int has_motive = 0;
	while (starts_clause(&p->reader)) {
		next(&p->reader);
		size_t locals = p->local_count;
		if (p->reader.token.kind == '(') {
			if (has_motive || reversed != empty) { fail(p, "motive must precede clauses"); return NULL; }
			has_motive = 1; next(&p->reader);
			while (p->reader.token.kind == IDENT) {
				struct token name = p->reader.token; next(&p->reader);
				if (!bind(p, name)) { p->local_count = locals; return NULL; }
			}
			if (p->local_count == locals || !require(p, LAMBDA_ARROW, "expected '=>' after motive binders")) { p->local_count = locals; return NULL; }
			const struct ir_term *body = expression_mode(p, 0);
			for (size_t i = p->local_count; body && i > locals; --i)
				body = ir_lambda(graph, p->locals[i - 1].term->as.reference, body);
			p->local_count = locals;
			if (!body || !require(p, ')', "expected ')' after motive")) return NULL;
			motive = body;
			if (!motive) return NULL;
			continue;
		}
		struct token name = p->reader.token;
		if (!require(p, IDENT, "expected constructor clause label")) return NULL;
		const struct ir_term *label = constructor_label(p, name);
		while (label && p->reader.token.kind == IDENT) {
			name = p->reader.token; next(&p->reader);
			const struct ir_object *field = bind(p, name);
			const struct ir_object *ih = field ? ir_object_create(graph, IR_BINDER, NULL, NULL) : NULL;
			const struct ir_term *reference = ih ? ir_reference(graph, ih) : NULL;
			if (!reference) { p->local_count = locals; return NULL; }
			p->locals[p->local_count - 1].ih = reference;
		}
		if (!label || !require(p, LAMBDA_ARROW, "expected '=>' after clause binders")) { p->local_count = locals; return NULL; }
		const struct ir_term *body = expression_mode(p, 0);
		for (size_t i = p->local_count; body && i > locals; --i) {
			body = ir_lambda(graph, p->locals[i - 1].ih->as.reference, body);
			body = body ? ir_lambda(graph, p->locals[i - 1].term->as.reference, body) : NULL;
		}
		p->local_count = locals;
		const struct ir_term *row = body ? syntax_apply(p, "data_branch_v1", 2, (const struct ir_term *[]){label, body}) : NULL;
		reversed = row ? syntax_apply(p, "data_branches_push_v1", 2, (const struct ir_term *[]){row, reversed}) : NULL;
		if (!reversed) return NULL;
	}
	const struct ir_term *branches = empty;
	while (reversed != empty) {
		const struct ir_term *head, *a[2];
		if (!ir_spine(reversed, 2, &head, a)) return NULL;
		branches = syntax_apply(p, "data_branches_push_v1", 2, (const struct ir_term *[]){a[0], branches});
		if (!branches) return NULL;
		reversed = a[1];
	}
	const struct ir_term *result = syntax_apply(p, "data_match_v1", 3, (const struct ir_term *[]){scrutinee, motive, branches});
	p->missing_origin = 0;
	return result && source_origin(p, site, result, NULL, 1) ? result : NULL;
}

static const struct ir_term *application(struct parser *p)
{
	struct token site = p->reader.token;
	const struct ir_term *term = atom(p);
	const struct ir_term *origin = p->origin; int missing = p->missing_origin;
	while (term && (p->reader.token.kind == IDENT || p->reader.token.kind == INTRINSIC ||
		p->reader.token.kind == '@' || p->reader.token.kind == '(' || p->reader.token.kind == '*' ||
		p->reader.token.kind == '&' || p->reader.token.kind == '{')) {
		if (starts_clause(&p->reader)) break;
		const struct ir_term *argument = atom(p);
		if (!p->module->artifact && term == ir_universe(p->module->pi, "0")) {
			if (!argument || !source_origin(p, site, argument, p->origin, !p->origin && !p->missing_origin)) return NULL;
			if (!p->origin) { fail(p, "graph callable has no retained construction origin; recompile its provider"); return NULL; }
			origin = p->origin; missing = 0;
			const struct ir_term *operation = ir_stage_symbol(p->module->pi->language, IR_STAGE_GRAPH_SOURCE);
			term = operation ? ir_application(p->module->pi->language->graph, operation, origin) : NULL;
			term = term ? ir_application(p->module->pi->language->graph, term, argument) : NULL;
		} else term = argument ? ir_application(p->module->pi->language->graph, term, argument) : NULL;
	}
	p->origin = origin; p->missing_origin = missing;
	return term;
}

static const struct ir_term *expression_mode(struct parser *p, int eliminate)
{
	struct token site = p->reader.token;
	if (++p->depth > 512) { --p->depth; fail(p, "syntax nesting exceeds current limit"); return NULL; }
	const struct ir_term *term = NULL;
	if (p->reader.token.kind == '\\') {
		next(&p->reader);
		struct token name = p->reader.token;
		if (!require(p, IDENT, "expected lambda binder")) goto done;
		const struct ir_term *domain = NULL;
		if (p->reader.token.kind == ':') { next(&p->reader); domain = expression(p); if (!domain) goto done; }
		if (!domain && !p->module->artifact) { fail(p, "source lambda requires a domain"); goto done; }
		if (!require(p, LAMBDA_ARROW, "expected '=>'")) goto done;
		size_t locals = p->local_count;
		const struct ir_object *binder = bind(p, name);
		const struct ir_term *body = binder ? expression_mode(p, eliminate) : NULL;
		p->local_count = locals;
		if (body) term = domain ? ir_typed_lambda(p->module->pi, domain, binder, body)
			: ir_lambda(p->module->pi->language->graph, binder, body);
		p->missing_origin = 0;
		if (term && !source_origin(p, site, term, NULL, 1)) term = NULL;
	} else {
		term = application(p);
		if (term && p->reader.token.kind == EQUAL) {
			next(&p->reader);
			const struct ir_term *right = application(p);
			const struct ir_term *operation = ir_language_resolve(p->module->pi->language, "equal_v1", 8);
			if (!operation) { fail(p, "equality owner is unavailable"); goto done; }
			if (p->reader.token.kind == EQUAL) { fail(p, "equality is non-associative; add parentheses"); goto done; }
			term = right ? ir_application(p->module->pi->language->graph,
				ir_application(p->module->pi->language->graph, operation, term), right) : NULL;
		}
		if (term && p->reader.token.kind == ARROW) {
			next(&p->reader);
			const struct ir_term *body = expression_mode(p, eliminate);
			const struct ir_object *binder = ir_object_create(p->module->pi->language->graph, IR_BINDER, NULL, NULL);
			term = body && binder ? ir_pi_type(p->module->pi, term, binder, body) : NULL;
		}
	}
	if (term && eliminate && starts_clause(&p->reader)) term = elimination(p, term);
done:
	--p->depth;
	return term;
}

static const struct ir_term *expression(struct parser *p)
{
	return expression_mode(p, 1);
}

/* Source code refers to compiled imports without embedding their proof data.
 * This is only a structural proposal; the compiler checks retained inputs and
 * keeps each supplied descriptor in its ordinary binding environment. */
static int imported_descriptor(struct parser *p, const struct ir_term *term)
{
	const struct ir_term *head, *fields[3];
	if (!(ir_spine(term, 2, &head, fields) || ir_spine(term, 3, &head, fields)) ||
		head->kind != IR_REFERENCE) return 0;
	const char *name = ir_language_name(p->module->pi->language, head->as.reference);
	return name && (!strcmp(name, "inferred_v1") || !strcmp(name, "inferred_v2"));
}

static int import_name(struct parser *p)
{
	struct token name = p->reader.token;
	if (!require(p, IDENT, "expected imported name")) return 0;
	const struct ir_term *term = NULL, *origin = NULL;
	for (size_t i = 0; i < p->import_count; ++i) {
		const struct ir_term *candidate = ir_module_export(p->imports[i], name.text, name.length);
		if (!candidate) continue;
		const struct ir_source_view *view = &p->imports[i]->source;
		const struct ir_term *candidate_origin = NULL;
		for (size_t j = view->item_count; j; --j) {
			const struct ir_source_item *item = &view->items[j - 1];
			if (item->kind != IR_SOURCE_DEFINITION && item->kind != IR_SOURCE_IMPORT) continue;
			const struct ir_source_token *binding = &view->tokens[item->name];
			if (binding->length == name.length && !memcmp(binding->text, name.text, name.length)) {
				candidate_origin = binding->origin; break;
			}
		}
		if (term && term != candidate) return fail(p, "ambiguous import");
		if (term && origin != candidate_origin) return fail(p, "ambiguous import construction origin");
		term = candidate;
		origin = candidate_origin;
		struct ir_module *module = p->module;
		int seen = 0;
		for (size_t j = 0; j < module->dependency_count; ++j) if (module->dependencies[j] == p->imports[i]) seen = 1;
		if (!seen) {
			if (!ir_reserve((void **)&module->dependencies, &module->dependency_capacity,
				module->dependency_count + 1, sizeof(*module->dependencies))) return fail(p, "allocation failure");
			module->dependencies[module->dependency_count++] = p->imports[i];
		}
	}
	if (!term) return fail(p, "missing supplied import");
	p->import_result = NULL;
	if (!p->module->artifact) {
		const struct ir_source_item *seed = p->source_seed && p->module->source.item_count < p->source_seed->item_count
			? &p->source_seed->items[p->module->source.item_count] : NULL;
		if (seed && seed->kind != IR_SOURCE_IMPORT) return fail(p, "inconsistent source import seed");
		if (imported_descriptor(p, term)) {
			p->import_result = term;
			term = seed ? seed->term : ir_declaration(p->module->pi->language);
			if (!term) return fail(p, "source import reference allocation failure");
		} else if (seed) p->import_result = seed->result;
	}
	if (!ir_namespace_add(&p->module->names, p->module->pi->language->graph, name.text, name.length, term))
		return fail(p, "allocation failure");
	p->origin = origin; p->missing_origin = !origin;
	return source_name(p, name, term);
}

static int source_capture(struct parser *p)
{
	struct reader scan = p->reader;
	struct ir_source_view *view = &p->module->source;
	if (p->source_seed) {
		if (!ir_source_view_copy(view, p->source_seed)) return fail(p, "source presentation allocation failure");
		free(view->items); view->items = NULL; view->item_count = view->item_capacity = 0;
		for (size_t i = 0; i < view->count; ++i) {
			view->tokens[i].role = IR_SOURCE_NONE; view->tokens[i].resolved = NULL;
			view->tokens[i].origin = NULL;
			view->tokens[i].binding = SIZE_MAX;
		}
		p->reader.presentation = view; p->reader.position = 0; next(&p->reader); return 1;
	}
	while (scan.token.kind) {
		if (scan.token.kind == BAD || !ir_source_view_token(view, p->module->pi->language->graph,
			scan.token.kind, scan.token.text, scan.token.length, scan.token.line, scan.token.column)) {
			p->reader = scan;
			return fail(p, scan.error ? scan.error : "source presentation allocation failure");
		}
		next(&scan);
	}
	view->end_line = scan.token.line; view->end_column = scan.token.column; view->present = 1;
	p->reader.presentation = view; p->reader.position = 0; next(&p->reader); return 1;
}

static int read_module(struct ir_module *module, const char *source, size_t length,
	const struct ir_source_view *source_seed,
	size_t import_count, const struct ir_module *const *imports, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0};
	if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!module || !module->pi || (!source && !source_seed) || (import_count && !imports)) return 0;
	if (source_seed && !ir_source_view_valid(source_seed)) { diagnostic->message = "invalid source presentation"; return 0; }
	for (size_t i = 0; i < import_count; ++i) {
		if (!imports[i] || !imports[i]->pi || imports[i]->pi->language != module->pi->language) {
			diagnostic->message = "import must use the receiving language's reference namespace"; return 0;
		}
	}
	for (size_t i = 0; i < length; ++i) if (!source[i]) { diagnostic->message = "NUL byte in source"; return 0; }
	struct ir_module temporary;
	ir_module_init(&temporary, module->pi);
	struct parser p = {.reader = {.source = source, .length = length, .line = 1, .column = 1},
		.module = &temporary, .import_count = import_count, .imports = imports, .diagnostic = diagnostic,
		.source_seed = source_seed};
	if (source_seed) {
		if (!source_capture(&p)) goto error;
	} else next(&p.reader);
	if (!source_seed && p.reader.token.kind == INTRINSIC && named(p.reader.token, "artifact")) {
		next(&p.reader);
		if (p.reader.token.kind != IDENT || !named(p.reader.token, "v1")) { fail(&p, "unsupported artifact version"); goto error; }
		next(&p.reader);
		if (!require(&p, ';', "expected ';'")) goto error;
		temporary.artifact = 1;
	} else if (!source_seed && !source_capture(&p)) goto error;
	while (p.reader.token.kind && !diagnostic->message) {
		struct token name = p.reader.token;
		size_t first = name.ordinal;
		if (name.kind == INTRINSIC && named(name, "import")) {
			next(&p.reader);
			struct token imported = p.reader.token;
			if (!import_name(&p) || !require(&p, ';', "expected ';'")) goto error;
			if (!source_item(&p, first, IR_SOURCE_IMPORT, imported.ordinal,
				temporary.names.items[temporary.names.count - 1].term, NULL)) goto error;
			if (temporary.source.present)
				temporary.source.items[temporary.source.item_count - 1].result = p.import_result;
			continue;
		}
		if (temporary.artifact && name.kind == INTRINSIC && (named(name, "binder") || named(name, "object"))) {
			if (!identity_record(&p, named(name, "object"))) goto error;
			continue;
		}
		if (temporary.artifact && name.kind == INTRINSIC && (named(name, "root") || named(name, "require"))) {
			int required = named(name, "require");
			next(&p.reader); name = p.reader.token;
			if (!required && !require(&p, IDENT, "expected root name")) goto error;
			if (!required && ir_namespace_find(&temporary.identities, name.text, name.length)) {
				fail(&p, "root name collides with object identity"); goto error;
			}
			const struct ir_term *term = expression(&p);
			if (!term || !append(&p, required ? IR_REQUIRED : IR_DEFINITION, name, term, NULL) || !require(&p, ';', "expected ';'")) goto error;
			continue;
		}
		struct reader look = p.reader;
		next(&look);
		if (name.kind == IDENT && look.token.kind == ASSIGN) {
			next(&p.reader); next(&p.reader);
			const struct ir_term *term = expression(&p);
			if (!term) goto error;
			if (temporary.artifact) {
				if (ir_namespace_find(&temporary.identities, name.text, name.length) ||
					ir_namespace_find(&temporary.names, name.text, name.length)) { fail(&p, "duplicate artifact label"); goto error; }
				if (!ir_namespace_add(&temporary.names, module->pi->language->graph, name.text, name.length, term)) { fail(&p, "allocation failure"); goto error; }
			} else if (!append(&p, IR_DEFINITION, name, term, NULL)) goto error;
		} else {
			const struct ir_term *term = expression(&p);
			if (!term) goto error;
			int assurance = p.reader.token.kind == ASSURE;
			if (!assurance && p.reader.token.kind != EXPECT) { fail(&p, "expected '::' or ':::'"); goto error; }
			if (assurance && !temporary.artifact) { fail(&p, "compiler assurance requires an artifact"); goto error; }
			next(&p.reader);
			const struct ir_term *type = expression(&p);
			if (!type || !append(&p, assurance ? IR_ASSURANCE : IR_EXPECTATION, (struct token){0}, term, type)) goto error;
		}
		if (!require(&p, ';', "expected ';'")) goto error;
		if (!temporary.artifact) {
			const struct ir_statement *statement = &temporary.statements[temporary.count - 1];
			if (!source_item(&p, first, statement->kind == IR_DEFINITION ? IR_SOURCE_DEFINITION : IR_SOURCE_EXPECTATION,
				statement->kind == IR_DEFINITION ? name.ordinal : SIZE_MAX, statement->term, statement->type)) goto error;
		}
	}
	if (diagnostic->message || p.reader.error) goto error;
	free(p.locals); free(p.name_sites); free(p.declarations.entries); free(p.origins.entries); free(p.constructions.entries);
	ir_module_destroy(module); *module = temporary;
	return 1;
error:
	if (!diagnostic->message) fail(&p, p.reader.error ? p.reader.error : "allocation failure");
	free(p.locals); free(p.name_sites); free(p.declarations.entries); free(p.origins.entries); free(p.constructions.entries); ir_module_destroy(&temporary);
	return 0;
}

int ir_module_read(struct ir_module *module, const char *source, size_t length,
	size_t import_count, const struct ir_module *const *imports, struct ir_diagnostic *diagnostic)
{
	return read_module(module, source, length, NULL, import_count, imports, diagnostic);
}

int ir_module_source_read(struct ir_module *module, const struct ir_source_view *source,
	size_t count, const struct ir_module *const *imports, struct ir_diagnostic *diagnostic)
{
	struct ir_source_view seed = {0};
	struct parser proposal = {.module = module};
	const struct ir_term **references = NULL;
	int result = 0;
	if (!module || !module->pi || !ir_source_view_copy(&seed, source)) goto done;
	if (seed.count && !(references = ir_calloc(seed.count, sizeof(*references)))) goto done;
	for (size_t i = 0; i < seed.item_count; ++i) {
		struct ir_source_item *item = &seed.items[i];
		if (item->kind != IR_SOURCE_IMPORT || !imported_descriptor(&proposal, item->term)) continue;
		item->result = item->term;
		item->term = ir_declaration(module->pi->language);
		if (!item->term) goto done;
		references[item->name] = item->term;
	}
	for (size_t i = 0; i < seed.count; ++i) {
		struct ir_source_token *token = &seed.tokens[i];
		if (token->binding != SIZE_MAX && references[token->binding] && token->role != IR_SOURCE_INDUCTION)
			token->resolved = references[token->binding];
	}
	result = read_module(module, NULL, 0, &seed, count, imports, diagnostic);
done:
	free(references);
	ir_source_view_destroy(&seed);
	if (!result && diagnostic && !diagnostic->message) diagnostic->message = "source reconstruction failed";
	return result;
}

int ir_module_source_check(const struct ir_module *module, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!module || !module->pi || !ir_source_view_valid(&module->source)) {
		diagnostic->message = "invalid source presentation"; return 0;
	}
	const struct ir_source_view *view = &module->source;
	struct ir_module imports, parsed;
	ir_module_init(&imports, module->pi); ir_module_init(&parsed, module->pi);
	const struct ir_term **left = NULL, **right = NULL;
	int result = 0;
	for (size_t i = 0; i < view->item_count; ++i) {
		const struct ir_source_item *item = &view->items[i];
		if (item->kind == IR_SOURCE_IMPORT && !ir_module_emit(&imports, NULL,
			IR_DEFINITION, view->tokens[item->name].text, item->term, NULL)) {
			diagnostic->message = "source import allocation failure"; goto done;
		}
	}
	const struct ir_module *provider = &imports;
	if (!read_module(&parsed, NULL, 0, view, 1, &provider, diagnostic)) goto done;
	if (parsed.source.count != view->count || parsed.source.item_count != view->item_count) goto done;
	for (size_t i = 0; i < view->count; ++i)
		if (parsed.source.tokens[i].role != view->tokens[i].role ||
			parsed.source.tokens[i].binding != view->tokens[i].binding ||
			parsed.source.tokens[i].origin != view->tokens[i].origin) goto done;
	if (view->item_count > SIZE_MAX / 2) { diagnostic->message = "source root count overflows"; goto done; }
	size_t count = view->item_count * 2;
	if (count) {
		left = ir_calloc(count, sizeof(*left)); right = ir_calloc(count, sizeof(*right));
		if (!left || !right) { diagnostic->message = "source root allocation failure"; goto done; }
	}
	for (size_t i = 0; i < view->item_count; ++i) {
		const struct ir_source_item *a = &view->items[i], *b = &parsed.source.items[i];
		if (a->kind != b->kind || a->first != b->first || a->count != b->count || a->name != b->name) goto done;
		left[2 * i] = a->term; left[2 * i + 1] = a->type;
		right[2 * i] = b->term; right[2 * i + 1] = b->type;
	}
	int compared = ir_alpha_equal_many(count, left, right);
	if (compared < 0) diagnostic->message = "source graph comparison allocation failure";
	result = compared == 1;
done:
	free(left); free(right); ir_module_destroy(&parsed); ir_module_destroy(&imports);
	if (!result && !diagnostic->message) diagnostic->message = "source presentation does not describe its retained graph";
	return result;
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
