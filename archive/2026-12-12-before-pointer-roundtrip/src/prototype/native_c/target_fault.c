/* Test-only wrapper around the exact generated program entry. */
#define main nc_target_entry
#include NC_GENERATED_SOURCE
#undef main

int main(void)
{
	for (size_t limit = 0; limit < 200000; ++limit) {
		char text[64]; snprintf(text, sizeof(text), "%zu", limit);
		char *arguments[] = {"target", "--alloc-limit", text, "2", "0", "1", NULL};
		int status = nc_target_entry(6, arguments);
		if (!status) { fprintf(stderr, "target allocation failures checked: %zu\n", limit); return 0; }
		if (status != 2) { fprintf(stderr, "unexpected status=%d at limit=%zu\n", status, limit); return 10; }
	}
	return 11;
}
