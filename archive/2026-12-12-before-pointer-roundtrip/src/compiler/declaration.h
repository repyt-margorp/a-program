#ifndef A_PROGRAM_IR_REWRITE_DECLARATION_H
#define A_PROGRAM_IR_REWRITE_DECLARATION_H

#include "language.h"

/* Governed fresh nominal tokens only. A declaration's schema, fields and parameters
 * belong in ordinary Core operands. A token establishes no type/isomorphism. */
int ir_declarations_init(struct ir_language *);
const struct ir_term *ir_declaration(struct ir_language *);
int ir_declaration_view(const struct ir_term *);

#endif
