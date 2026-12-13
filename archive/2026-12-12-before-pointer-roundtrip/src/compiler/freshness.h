#ifndef __FRESHNESS_H__
#define __FRESHNESS_H__

#include "language.h"

/* Governed nominal creation above Core. Input identities are never remapped. */
struct ir_freshness {
	struct ir_language *language;
	const struct ir_term *strategy, *entry, *empty;
};
struct ir_fresh_run;
int ir_freshness_init(struct ir_freshness *, struct ir_language *);
const struct ir_term *ir_fresh_strategy(struct ir_freshness *);
struct ir_fresh_run *ir_fresh_start(struct ir_freshness *, const struct ir_term *certificate, const struct ir_term *strategy);
void ir_fresh_destroy(struct ir_fresh_run *);
const struct ir_identity_source *ir_fresh_source(struct ir_fresh_run *);
/* End replay only after every saved event has been consumed. */
int ir_fresh_ready(struct ir_fresh_run *);
int ir_fresh_invalid(const struct ir_fresh_run *);
const struct ir_term *ir_fresh_snapshot(struct ir_fresh_run *);

#endif
