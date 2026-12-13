#ifndef __STAGE_SYMBOLS_H__
#define __STAGE_SYMBOLS_H__

#include "language.h"

enum ir_stage_domain { IR_STAGE_DOMAIN_ELABORATION, IR_STAGE_DOMAIN_PI, IR_STAGE_DOMAIN_CBPV,
	IR_STAGE_DOMAIN_HOTT, IR_STAGE_DOMAIN_PI_ACTION, IR_STAGE_DOMAIN_GENERATOR, IR_STAGE_DOMAIN_COMPILER,
	IR_STAGE_DOMAIN_DATATYPE, IR_STAGE_DOMAIN_GRAPH, IR_STAGE_DOMAIN_COUNT };
enum ir_stage_symbol {
#define IR_STAGE_SYMBOL(identifier, domain, name) identifier,
#include "stage_symbols.def"
#undef IR_STAGE_SYMBOL
	IR_STAGE_SYMBOL_COUNT
};
/* Vocabulary only: decoding a symbol registers no computation or proof rule. */
const struct ir_term *ir_stage_symbol(struct ir_language *, enum ir_stage_symbol);
const void *ir_stage_owner(enum ir_stage_domain);
int ir_stage_symbols_init(struct ir_language *);
/* Inert named declaration only; creates no formation/checking capability. */
const struct ir_term *ir_stage_graph_origin(struct ir_language *);

#endif
