#define _POSIX_C_SOURCE 200809L
#include "verify.h"
#include "store.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

struct comparison_cost {
	uint64_t calls, nanoseconds;
};

static struct ir_table pairs;
static struct comparison_cost identical, first, repeated;
static const struct ir_graph *graph;
static size_t epoch, windows;
static int observing;

static uint64_t monotonic_ns(void)
{
	struct timespec time;
	if (clock_gettime(CLOCK_MONOTONIC, &time)) abort();
	return UINT64_C(1000000000) * (uint64_t)time.tv_sec + (uint64_t)time.tv_nsec;
}

int __real_ir_alpha_equal(const struct ir_term *, const struct ir_term *);
int __wrap_ir_alpha_equal(const struct ir_term *left, const struct ir_term *right)
{
	if (!observing) return __real_ir_alpha_equal(left, right);
	struct comparison_cost *cost = &identical;
	if (left != right) {
		const struct ir_entry *entry = left && right ? ir_table_find(&pairs, left, right, 0) : NULL;
		cost = entry && entry->first ? &repeated : &first;
		if (cost == &first && left && right) {
			/* Bound diagnostic memory. A reset can only undercount repeats. */
			if (pairs.count >= 262144) { ir_table_clear(&pairs); ++windows; }
			if (!ir_table_put(&pairs, left, right, 0, left)) abort();
		}
	}
	uint64_t start = monotonic_ns();
	int equal = __real_ir_alpha_equal(left, right);
	cost->nanoseconds += monotonic_ns() - start;
	++cost->calls;
	return equal;
}

int __real_ir_graph_collect_boundary(struct ir_graph *, const struct ir_term *);
int __wrap_ir_graph_collect_boundary(struct ir_graph *current, const struct ir_term *root)
{
	int result = __real_ir_graph_collect_boundary(current, root);
	size_t next = ir_graph_epoch(current);
	if (observing && (graph != current || epoch != next)) {
		ir_table_clear(&pairs); graph = current; epoch = next; ++windows;
	}
	return result;
}

enum ir_compute_status __real_ir_verification_advance(struct ir_verification *, uint64_t);
enum ir_compute_status __wrap_ir_verification_advance(struct ir_verification *verification, uint64_t budget)
{
	/* The same Native checker owns all verification state. Only split its
	 * ordinary fuel budget to sample work during one live verification. */
	uint64_t start_frames = ir_verification_steps(verification), start = monotonic_ns();
	enum ir_compute_status status = IR_COMPUTE_PENDING;
	observing = 1;
	while (budget && status == IR_COMPUTE_PENDING) {
		const uint64_t chunk = budget < 100000 ? budget : 100000;
		status = __real_ir_verification_advance(verification, chunk);
		budget -= chunk;
		fprintf(stderr, "native profile steps=%" PRIu64 " status=%d seconds=%.6f "
			"alpha_identical=%" PRIu64 "/%.6f alpha_first=%" PRIu64 "/%.6f "
			"alpha_repeated=%" PRIu64 "/%.6f pair_windows=%zu\n",
			ir_verification_steps(verification) - start_frames, status,
			(monotonic_ns() - start) / 1e9, identical.calls, identical.nanoseconds / 1e9,
			first.calls, first.nanoseconds / 1e9, repeated.calls, repeated.nanoseconds / 1e9, windows);
	}
	observing = 0;
	free(pairs.entries); pairs = (struct ir_table){0};
	graph = NULL; identical = first = repeated = (struct comparison_cost){0}; windows = 0;
	return status;
}
