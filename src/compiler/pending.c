#include "synthesis_work.h"
#include "typed_query.h"

struct pg_synthesis_job *pg_pending_job(struct pg_pending *pending)
{
	return pending && *pending->role == PG_PENDING_SYNTHESIS ? (void *)pending : NULL;
}

struct pg_typed_query *pg_pending_typed(struct pg_pending *pending)
{
	return pending && *pending->role == PG_PENDING_TYPED ? (void *)pending : NULL;
}

struct pg_synthesis_input pg_pending_resolve(struct pg_pending *pending, const void *job_owner)
{
	for (struct pg_synthesis_job *job; (job = pg_pending_job(pending));) {
		if (job_owner && pending->owner != job_owner) return (struct pg_synthesis_input){0};
		if (job->status != PG_SYNTHESIS_DONE) break;
		const struct pg_synthesis_work_class *role = (const void *)pending->role;
		struct pg_synthesis_input output = role->output ? role->output(job) : (struct pg_synthesis_input){0};
		if (output.checked) return output;
		if (!output.pending) {
			if (job->result) return (struct pg_synthesis_input){.checked = job->result};
			break;
		}
		pending = output.pending;
	}
	return (struct pg_synthesis_input){.pending = pending};
}

struct pg_typed_query *pg_pending_query(struct pg_pending *pending)
{
	return pg_pending_typed(pg_pending_resolve(pending, NULL).pending);
}

const struct pg_evidence *pg_pending_result(const struct pg_pending *pending)
{
	struct pg_synthesis_input output = pg_pending_resolve((void *)pending, NULL);
	return output.checked ? output.checked : pg_typed_query_result(pg_pending_typed(output.pending));
}
