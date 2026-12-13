#ifndef __SCALAR_H__
#define __SCALAR_H__

#include "language.h"
#include <stdint.h>

/* Canonical metadata scalars; no universe or source-language type judgement. */
struct ir_scalars { struct ir_language *language; };
int ir_scalars_init(struct ir_scalars *, struct ir_language *);
int ir_u64_parse(const char *, size_t, uint64_t *);
const struct ir_term *ir_u64(struct ir_scalars *, uint64_t);
int ir_u64_view(const struct ir_term *, uint64_t *);
enum ir_label_kind { IR_LABEL_COMPILE, IR_LABEL_REWRITE, IR_LABEL_CONSTRUCTOR, IR_LABEL_COUNT };
const struct ir_term *ir_label(struct ir_scalars *, enum ir_label_kind, const char *, size_t);
const char *ir_label_view(const struct ir_term *, enum ir_label_kind);

#endif
