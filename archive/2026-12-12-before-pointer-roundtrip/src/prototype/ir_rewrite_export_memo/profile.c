#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

struct ir_verifier;
struct ir_term;
int __real_ir_verifier_exportable(const struct ir_verifier *, const struct ir_term *);

static unsigned long long queries, nanoseconds;

static void report(void)
{
	fprintf(stderr, "export-profile: queries=%llu seconds=%.6f\n", queries, nanoseconds/1000000000.0);
}

int __wrap_ir_verifier_exportable(const struct ir_verifier *verifier, const struct ir_term *term)
{
	if (!queries && atexit(report)) abort();
	struct timespec start, end;
	if (clock_gettime(CLOCK_MONOTONIC, &start)) abort();
	int result = __real_ir_verifier_exportable(verifier, term);
	if (clock_gettime(CLOCK_MONOTONIC, &end)) abort();
	++queries;
	nanoseconds += (unsigned long long)(end.tv_sec - start.tv_sec)*1000000000ULL + end.tv_nsec - start.tv_nsec;
	return result;
}
