#include "wire.h"
#include "graph.h"

void *pg_wire_array(struct pg_graph *graph, uint64_t count, size_t element_size)
{
	if (!element_size || count > SIZE_MAX / element_size) return NULL;
	return pg_alloc(graph, (size_t)count * element_size);
}

int pg_wire_write_u64(FILE *file, uint64_t value)
{
	unsigned char bytes[8];
	for (size_t i = 0; i < 8; ++i) bytes[i] = (unsigned char)(value >> (8 * i));
	return fwrite(bytes, 1, 8, file) == 8 ? 0 : -1;
}

int pg_wire_read_u64(FILE *file, uint64_t *value)
{
	unsigned char bytes[8];
	if (fread(bytes, 1, 8, file) != 8) return -1;
	*value = (uint64_t)bytes[0] | (uint64_t)bytes[1] << 8
		| (uint64_t)bytes[2] << 16 | (uint64_t)bytes[3] << 24
		| (uint64_t)bytes[4] << 32 | (uint64_t)bytes[5] << 40
		| (uint64_t)bytes[6] << 48 | (uint64_t)bytes[7] << 56;
	return 0;
}
