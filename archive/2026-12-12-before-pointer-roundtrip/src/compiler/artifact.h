#ifndef __ARTIFACT_H__
#define __ARTIFACT_H__

#include "module.h"

/* Own module/index storage; graph/language storage is borrowed. Modules in a
 * bundle share one object world. Borrowed roots do not outlive the bundle. */
struct ir_artifact {
	struct ir_pi *pi;
	struct ir_module *modules;
	size_t count, root;
};
void ir_artifact_init(struct ir_artifact *, struct ir_pi *);
void ir_artifact_destroy(struct ir_artifact *);
struct ir_module *ir_artifact_root(const struct ir_artifact *);
int ir_artifact_visit_roots(void *, int (*visit)(void *, const struct ir_term *), void *);
int ir_artifact_magic(const void *, size_t);
/* Inert shared-graph transport using only owner codecs/resolvers. No evaluator,
 * synthesis or proof admission. Failed reads preserve the previous bundle. */
int ir_artifact_write(FILE *, const struct ir_module *, struct ir_diagnostic *);
int ir_artifact_read(struct ir_artifact *, const void *, size_t, struct ir_diagnostic *);
/* Generic file input: structured bundles or existing source/native text.
 * Explicit imported modules are borrowed and must outlive this bundle. */
int ir_artifact_load(struct ir_artifact *, const char *, size_t,
	const struct ir_module *const *, struct ir_diagnostic *);
int ir_artifact_save(const char *, const struct ir_module *, struct ir_diagnostic *);

#endif
