#ifndef A_PROGRAM_IR_REWRITE_MODULE_CLI_H
#define A_PROGRAM_IR_REWRITE_MODULE_CLI_H

#include "module.h"

/* Shared file/import/publication client. The optional transform owns semantic
 * work; native source projection can supply a separate checked writer.
 * Reading/ordinary saving are inert; failed work preserves the output. */
int ir_module_command(int argc, char **argv, struct ir_pi *, const char *result_label,
	void *state, int (*transform)(void *, const struct ir_module *, struct ir_module *, struct ir_diagnostic *),
	int (*source)(void *, const struct ir_module *, const char *, struct ir_diagnostic *));

#endif
