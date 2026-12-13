#include "source_view.h"
#include "declaration.h"
#include "module.h"
#include "store.h"
#include "memory.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void ir_source_view_destroy(struct ir_source_view *view)
{
	free(view->tokens); free(view->items); *view = (struct ir_source_view){0};
}

int ir_source_view_copy(struct ir_source_view *output, const struct ir_source_view *input)
{
	if (!input || !input->present) return 1;
	if (!ir_source_view_valid(input)) return 0;
	struct ir_source_view copy = *input;
	copy.tokens = NULL; copy.items = NULL;
	if (input->count) {
		copy.tokens = ir_calloc(input->count, sizeof(*copy.tokens));
		if (!copy.tokens) goto failed;
		memcpy(copy.tokens, input->tokens, input->count * sizeof(*copy.tokens));
	}
	if (input->item_count) {
		copy.items = ir_calloc(input->item_count, sizeof(*copy.items));
		if (!copy.items) goto failed;
		memcpy(copy.items, input->items, input->item_count * sizeof(*copy.items));
	}
	copy.capacity = copy.count; copy.item_capacity = copy.item_count;
	ir_source_view_destroy(output); *output = copy; return 1;
failed:
	free(copy.tokens); free(copy.items); return 0;
}

int ir_source_view_token(struct ir_source_view *view, struct ir_graph *graph, int kind,
	const char *text, size_t length, size_t line, size_t column)
{
	if (!text || !length || length == SIZE_MAX || view->count == SIZE_MAX ||
		!ir_reserve((void **)&view->tokens, &view->capacity, view->count + 1, sizeof(*view->tokens))) return 0;
	char *copy = ir_graph_allocate(graph, length + 1);
	if (!copy) return 0;
	memcpy(copy, text, length); copy[length] = 0;
	view->tokens[view->count++] = (struct ir_source_token){
		.kind = kind, .text = copy, .length = length, .line = line,
		.column = column, .binding = SIZE_MAX};
	return 1;
}

int ir_source_view_item(struct ir_source_view *view, enum ir_source_item_kind kind,
	size_t first, size_t count, size_t name, const struct ir_term *term, const struct ir_term *type)
{
	if (!view->present || (unsigned)kind > IR_SOURCE_IMPORT || !term || first > view->count || !count || count > view->count - first ||
		(kind == IR_SOURCE_EXPECTATION ? name != SIZE_MAX || !type : name < first || name - first >= count) ||
		view->item_count == SIZE_MAX || !ir_reserve((void **)&view->items, &view->item_capacity,
			view->item_count + 1, sizeof(*view->items))) return 0;
	view->items[view->item_count++] = (struct ir_source_item){kind, first, count, name, term, type, NULL};
	return 1;
}

int ir_source_view_roots(const struct ir_source_view *view,
	int (*visit)(void *, const struct ir_term *), void *state)
{
	for (size_t i = 0; i < view->count; ++i) {
		if (view->tokens[i].resolved && !visit(state, view->tokens[i].resolved)) return 0;
		if (view->tokens[i].origin && !visit(state, view->tokens[i].origin)) return 0;
	}
	for (size_t i = 0; i < view->item_count; ++i)
		if (!visit(state, view->items[i].term) || !visit(state, view->items[i].type) || !visit(state, view->items[i].result)) return 0;
	return 1;
}

static const char *symbol(int kind)
{
	switch (kind) {
	case IR_SOURCE_ASSIGN: return ":=";
	case IR_SOURCE_EXPECT: return "::";
	case IR_SOURCE_ARROW: return "->";
	case IR_SOURCE_LAMBDA_ARROW: return "=>";
	case IR_SOURCE_EQUAL: return "==";
	default: return NULL;
	}
}

int ir_source_view_valid(const struct ir_source_view *view)
{
	if (!view || !view->present) return 0;
	size_t end = 0;
	for (size_t i = 0; i < view->item_count; ++i) {
		const struct ir_source_item *item = &view->items[i];
		if ((unsigned)item->kind > IR_SOURCE_IMPORT || !item->term || item->first != end ||
			!item->count || item->count > view->count - end) return 0;
		if (item->kind == IR_SOURCE_EXPECTATION) {
			if (item->name != SIZE_MAX || !item->type) return 0;
		} else {
			if (item->name < end || item->name - end >= item->count || item->type) return 0;
			const struct ir_source_token *name = &view->tokens[item->name];
			if (name->role != IR_SOURCE_BINDER || name->resolved != item->term) return 0;
		}
		end += item->count;
	}
	if (end != view->count) return 0;
	for (size_t i = 0; i < view->count; ++i) {
		const struct ir_source_token *token = &view->tokens[i];
		if (token->kind == IR_SOURCE_IDENT || token->kind == IR_SOURCE_INTRINSIC) {
			if (!ir_identifier(token->text, token->length)) return 0;
		} else {
			const char *compound = symbol(token->kind);
			if (compound) {
				if (token->length != strlen(compound) || memcmp(token->text, compound, token->length)) return 0;
			} else if (token->kind <= 0 || token->kind > 127 || !strchr("@;():\\{}.*&", token->kind) ||
				token->length != 1 || token->text[0] != token->kind) return 0;
		}
		if ((unsigned)token->role > IR_SOURCE_SELF ||
			(token->role == IR_SOURCE_NONE) != (token->resolved == NULL)) return 0;
		if (token->origin && !ir_declaration_view(token->origin)) return 0;
		if (token->binding == SIZE_MAX) {
			if (token->role == IR_SOURCE_BINDER || token->role == IR_SOURCE_INDUCTION) return 0;
		} else {
			if (token->binding > i || token->role == IR_SOURCE_NONE) return 0;
			const struct ir_source_token *binding = &view->tokens[token->binding];
			if (binding->role != IR_SOURCE_BINDER || binding->kind != IR_SOURCE_IDENT || token->kind != IR_SOURCE_IDENT ||
				binding->length != token->length || memcmp(binding->text, token->text, token->length)) return 0;
			if (token->role == IR_SOURCE_BINDER && token->binding != i) return 0;
			if (token->role != IR_SOURCE_INDUCTION && token->resolved != binding->resolved) return 0;
		}
	}
	return 1;
}

int ir_source_view_write(FILE *file, const struct ir_source_view *view, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!file || !view || !view->present) {
		diagnostic->message = "source presentation is unavailable"; return 0;
	}
	if (!ir_source_view_valid(view)) { diagnostic->message = "invalid source presentation"; return 0; }
	for (size_t i = 0; i < view->count; ++i) {
		const struct ir_source_token *token = &view->tokens[i];
		const char *compound = symbol(token->kind);
		if (token->kind == IR_SOURCE_IDENT || token->kind == IR_SOURCE_INTRINSIC) {
			if (token->kind == IR_SOURCE_INTRINSIC && fputc('#', file) == EOF) goto failed;
			if (fwrite(token->text, 1, token->length, file) != token->length) goto failed;
		} else if (compound) {
			if (fputs(compound, file) == EOF) goto failed;
		} else if (fputc(token->kind, file) == EOF) goto failed;
		if (fputc(token->kind == ';' ? '\n' : ' ', file) == EOF) goto failed;
	}
	return 1;
failed:
	diagnostic->message = "source output failure"; return 0;
}
