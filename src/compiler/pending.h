#ifndef A_PROGRAM_POINTER_PENDING_H
#define A_PROGRAM_POINTER_PENDING_H

#include "graph.h"

struct pg_evidence;
struct pg_synthesis_job;
struct pg_typed_query;
struct pg_pending;
/* A checked result or the borrowed owner of work. Completion preserves the
 * identity of the original input even when this view reaches another owner. */
struct pg_synthesis_input {
	const struct pg_evidence *checked;
	struct pg_pending *pending;
};
enum pg_pending_kind { PG_PENDING_TYPED, PG_PENDING_SYNTHESIS };
/* Existing request identity prefix, embedded once in the actual work owner.
 * It owns no cursor, completion flag or result. Class descriptors are static. */
struct pg_pending {
	struct pg_index_entry index;
	const void *owner;
	const enum pg_pending_kind *role;
};

struct pg_synthesis_job *pg_pending_job(struct pg_pending *);
struct pg_typed_query *pg_pending_typed(struct pg_pending *);
/* Follow published outputs. An optional owner limits the ordinary jobs a
 * scheduler may wait on. The typed endpoint has its own ownership check. */
struct pg_synthesis_input pg_pending_resolve(struct pg_pending *, const void *job_owner);
struct pg_typed_query *pg_pending_query(struct pg_pending *);
const struct pg_evidence *pg_pending_result(const struct pg_pending *);

#endif
