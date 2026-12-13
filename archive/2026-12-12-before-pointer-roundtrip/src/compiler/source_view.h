#ifndef __SOURCE_VIEW_H__
#define __SOURCE_VIEW_H__

#include "core.h"
#include <stdio.h>

/* Concrete source syntax, not executable graph nodes or typing evidence.
 * Punctuation uses its ASCII value; compound tokens have versioned codes. */
enum ir_source_token_kind {
	IR_SOURCE_IDENT = 256, IR_SOURCE_INTRINSIC, IR_SOURCE_ASSIGN,
	IR_SOURCE_EXPECT, IR_SOURCE_ASSURE, IR_SOURCE_ARROW,
	IR_SOURCE_LAMBDA_ARROW, IR_SOURCE_EQUAL, IR_SOURCE_BAD
};
enum ir_source_role {
	IR_SOURCE_NONE, IR_SOURCE_BINDER, IR_SOURCE_REFERENCE,
	IR_SOURCE_INDUCTION, IR_SOURCE_LABEL, IR_SOURCE_NOMINAL, IR_SOURCE_SELF
};
struct ir_source_token {
	int kind;
	const char *text;
	size_t length, line, column;
	enum ir_source_role role;
	const struct ir_term *resolved;
	/* Optional lexical construction/request identity, not proof authority. */
	const struct ir_term *origin;
	/* Token ordinal of a lexical definition; SIZE_MAX for non-lexical uses. */
	size_t binding;
};
enum ir_source_item_kind { IR_SOURCE_DEFINITION, IR_SOURCE_EXPECTATION, IR_SOURCE_IMPORT };
struct ir_source_item {
	enum ir_source_item_kind kind;
	size_t first, count, name;
	const struct ir_term *term, *type;
	/* Exact completed descriptor associated by compiler publication. This
	 * reference is descriptive; it is not an admitted proof receipt. */
	const struct ir_term *result;
};
/* Arrays are owned here; strings/terms have graph lifetime. Occurrences stay
 * distinct even when resolution gives them the same shared term pointer. */
struct ir_source_view {
	struct ir_source_token *tokens;
	size_t count, capacity, end_line, end_column;
	struct ir_source_item *items;
	size_t item_count, item_capacity;
	int present;
};
struct ir_diagnostic;
void ir_source_view_destroy(struct ir_source_view *);
int ir_source_view_copy(struct ir_source_view *, const struct ir_source_view *);
int ir_source_view_token(struct ir_source_view *, struct ir_graph *, int kind,
	const char *, size_t length, size_t line, size_t column);
int ir_source_view_item(struct ir_source_view *, enum ir_source_item_kind,
	size_t first, size_t count, size_t name,
	const struct ir_term *term, const struct ir_term *type);
int ir_source_view_roots(const struct ir_source_view *,
	int (*visit)(void *, const struct ir_term *), void *);
/* Flat occurrence/edge consistency only, not grammatical or typed admission. */
int ir_source_view_valid(const struct ir_source_view *);
/* Canonical ordinary .p tokens; no source inference, checking or evaluation.
 * Missing presentation rejects instead of falling back to a native dump. */
int ir_source_view_write(FILE *, const struct ir_source_view *, struct ir_diagnostic *);

#endif
