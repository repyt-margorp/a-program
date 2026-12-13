#ifndef __GENERATE_H__
#define __GENERATE_H__

#include "elaborator.h"

/* Certificate generation is a checked program; publication keeps only its
 * expanded native evidence, never this program or a trusted saved result.
 * Registered state borrows runtime and lives until its teardown. Destroy only
 * immediately before runtime destruction, with no active handles. */
struct ir_generator {
	struct ir_runtime *runtime;
	struct ir_elaborator elaborator;
	const struct ir_term *proof, *begin, *admit, *finish, *result;
};
int ir_generator_init(struct ir_generator *, struct ir_runtime *);
int ir_generator_destroy(struct ir_generator *);
const struct ir_term *ir_generate_rewrite(struct ir_generator *, const struct ir_term *source_certificate,
	const struct ir_term *type_certificate, const char *root_name, const char *type_name);
/* Descriptive data decoding only. Publication requires fresh successful
 * generation; neither this view nor an encoded record admits any proof. */
int ir_generated_rewrite_view(struct ir_generator *, const struct ir_sequent *data, struct ir_sequent *record);

#endif
