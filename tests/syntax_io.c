#include "syntax_io.h"
#include "synthesis.h"
#include "wire.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void compare_files(FILE *a, FILE *b)
{
	rewind(a); rewind(b);
	int x, y;
	do { x = fgetc(a); y = fgetc(b); assert(x == y); } while (x != EOF);
	assert(!ferror(a) && !ferror(b));
}

static void run(struct pg_graph *graph, const struct pg_syntax *syntax)
{
	assert(!pg_syntax_validate(1, &syntax));
	struct pg_typing typing;
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_typing_init(&typing, graph));
	assert(!pg_whnf_work_init(&work, graph));
	assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	struct pg_synthesis_job *job = pg_synthesis_request(&synthesis, pg_synthesis_root(&synthesis), syntax);
	assert(job && !synthesis.steps && !pg_synthesis_result(job));
	while (synthesis.ready) { assert(synthesis.steps < 10000); pg_synthesis_advance(&synthesis, 1); }
	assert(pg_synthesis_status(job) == PG_SYNTHESIS_DONE);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	pg_typing_destroy(&typing);
}

static void source_file(const char *path)
{
	FILE *file = fopen(path, "rb");
	assert(file && !fseek(file, 0, SEEK_END));
	long length = ftell(file);
	assert(length >= 0 && !fseek(file, 0, SEEK_SET));
	char *text = malloc((size_t)length + 1);
	assert(text && fread(text, 1, (size_t)length, file) == (size_t)length);
	assert(!fclose(file));
	struct pg_graph graph;
	struct pg_parser parser;
	assert(!pg_graph_init(&graph));
	pg_parser_init(&parser, &graph, text, (size_t)length);
	const struct pg_syntax *root = pg_parser_program(&parser);
	assert(root && !parser.error && !pg_syntax_validate(1, &root));
	file = tmpfile();
	assert(file && !pg_syntax_write(file, 1, &root));
	rewind(file);
	size_t count;
	const struct pg_syntax *const *loaded;
	assert(!pg_syntax_read(file, &graph, 1000000, &count, &loaded));
	assert(count == 1 && !pg_syntax_validate(count, loaded));
	assert(!fclose(file));
	pg_graph_destroy(&graph);
	free(text);
}

static void reject_checked(FILE *file, size_t limit)
{
	struct pg_graph graph = {0};
	const struct pg_syntax *const sentinel[] = {NULL};
	const struct pg_syntax *const *roots = sentinel;
	size_t count = 123;
	rewind(file);
	assert(pg_syntax_read_checked(file, &graph, limit, &count, &roots) == -1);
	assert(count == 123 && roots == sentinel);
	pg_graph_destroy(&graph);
}

static void checked_rows(void)
{
	const struct pg_syntax valid = {.kind = PG_SYNTAX_ATOM, .token = {.kind = '@'}};
	const struct pg_syntax invalid = {.kind = PG_SYNTAX_ATOM, .token = {.kind = PG_TOKEN_ERROR}};
	const struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "x", .length = 1, .text_length = 1};
	const struct pg_syntax lambda = {.kind = PG_SYNTAX_LAMBDA,
		.token = name, .binder_marker = '*', .left = &invalid, .right = &valid};
	const struct pg_syntax_item assignment = {.name = name,
		.operation = PG_TOKEN_ASSIGN, .expression = &valid, .annotation = &lambda};
	const struct pg_syntax_item selector = {.name = name, .expression = &invalid};
	const struct pg_syntax clause = {.kind = PG_SYNTAX_CLAUSE, .left = &valid, .right = &valid};
	const struct pg_syntax_item branch = {.expression = &clause};
	const struct pg_syntax parents[] = {
		lambda,
		{.kind = PG_SYNTAX_ELIMINATION, .left = &valid, .right = &invalid, .items = &branch, .item_count = 1},
		{.kind = PG_SYNTAX_CLAUSE, .left = &valid, .right = &valid, .items = &selector, .item_count = 1},
		{.kind = PG_SYNTAX_BLOCK, .items = &assignment, .item_count = 1},
	};
	/* Each parent would have a valid local shape if the invalid reference
	 * were treated as absent. With a different root the same rows can be unused. */
	for (size_t i = 0; i <= sizeof(parents) / sizeof(*parents); ++i) {
		const struct pg_syntax *roots[] = {&valid, i ? &parents[i - 1] : &invalid};
		FILE *file = tmpfile();
		assert(file && !pg_syntax_write(file, 2, roots));
		reject_checked(file, 200);
		assert(!fseek(file, -8, SEEK_END) && !pg_wire_write_u64(file, 1));
		rewind(file);
		struct pg_graph graph = {0};
		size_t count;
		const struct pg_syntax *const *loaded;
		assert(!pg_syntax_read_checked(file, &graph, 200, &count, &loaded));
		assert(count == 2 && loaded[0] == loaded[1] && !pg_syntax_validate(count, loaded));
		assert(!fclose(file));
		pg_graph_destroy(&graph);
	}
}

static void checked_wire_errors(void)
{
	const struct pg_syntax atom = {.kind = PG_SYNTAX_ATOM, .token = {.kind = '@'}};
	const struct pg_syntax spare = atom;
	const struct pg_syntax *roots[] = {&atom, &spare};
	FILE *file = tmpfile();
	assert(file && !pg_syntax_write(file, 2, roots));
	assert(!fseek(file, -8, SEEK_END));
	long last_root = ftell(file);
	assert(last_root >= 0 && !pg_wire_write_u64(file, 1));
	reject_checked(file, 3);
	/* An empty atom row occupies twelve words after the three-word header.
	 * Its left edge is at word nine. The second atom is now unselected. */
	const long spare_left = (3 + 12 + 9) * 8;
	for (uint64_t id = 2; id <= 3; ++id) {
		assert(!fseek(file, spare_left, SEEK_SET) && !pg_wire_write_u64(file, id));
		reject_checked(file, 200);
	}
	assert(!fseek(file, spare_left, SEEK_SET) && !pg_wire_write_u64(file, 0));
	const uint64_t bad_roots[] = {0, 3};
	for (size_t i = 0; i < sizeof(bad_roots) / sizeof(*bad_roots); ++i) {
		assert(!fseek(file, last_root, SEEK_SET) && !pg_wire_write_u64(file, bad_roots[i]));
		reject_checked(file, 200);
	}
	assert(!fseek(file, last_root, SEEK_SET) && !pg_wire_write_u64(file, 1));
	FILE *prefix = tmpfile();
	assert(prefix);
	rewind(file);
	for (long i = 0; i < last_root + 7; ++i) {
		int byte = fgetc(file);
		assert(byte != EOF && fputc(byte, prefix) != EOF);
	}
	reject_checked(prefix, 200);
	assert(!fclose(prefix) && !fclose(file));
}

int main(int argc, char **argv)
{
	for (int i = 1; i < argc; ++i) source_file(argv[i]);
	checked_rows();
	checked_wire_errors();
	struct pg_graph source, destination;
	assert(!pg_graph_init(&source) && !pg_graph_init(&destination));
	const char text[] = "{{ id:=&(\\A:@ => \\x:A => x); id::(A:@)->A->A; }}.id";
	struct pg_parser parser;
	pg_parser_init(&parser, &source, text, strlen(text));
	const struct pg_syntax *program = pg_parser_program(&parser);
	assert(program && !parser.error);
	assert(!pg_syntax_validate(1, &program));
	struct pg_syntax bad = {.kind = PG_SYNTAX_APPLICATION, .left = program};
	const struct pg_syntax *invalid = &bad;
	assert(pg_syntax_validate(1, &invalid) == -1);
	bad = (struct pg_syntax){.kind = PG_SYNTAX_LAMBDA, .left = program, .right = program,
		.token = {.kind = PG_TOKEN_IDENT, .text = "x", .length = 2, .text_length = 1}};
	assert(pg_syntax_validate(1, &invalid) == -1);
	bad = (struct pg_syntax){.kind = PG_SYNTAX_BLOCK};
	assert(pg_syntax_validate(1, &invalid) == -1);
	struct pg_syntax nodes[PG_SYNTAX_IMPORT + 1] = {0};
	const struct pg_syntax_item item = {.name = {.kind = PG_TOKEN_IDENT, .text = "x", .text_length = 1},
		.expression = program, .annotation = program, .operation = PG_TOKEN_EXPECT};
	for (size_t i = 0; i <= PG_SYNTAX_IMPORT; ++i) {
		nodes[i] = (struct pg_syntax){.kind = i, .left = i ? &nodes[i - 1] : NULL,
			.right = program, .items = &item, .item_count = 1, .binder_marker = '*',
			.token = {.kind = PG_TOKEN_TEXT, .text = "a\0b", .text_length = 3,
				.offset = 2, .length = 5, .line = 3, .column = 4, .integer = INT64_MIN}};
	}
	const struct pg_syntax *roots[] = {program, &nodes[PG_SYNTAX_IMPORT], program};
	assert(pg_syntax_validate(3, roots) == -1);
	FILE *file = tmpfile(), *copy = tmpfile();
	assert(file && copy && !pg_syntax_write(file, 3, roots));
	rewind(file);
	size_t count;
	const struct pg_syntax *const *loaded;
	assert(!pg_syntax_read(file, &destination, 10000, &count, &loaded));
	assert(count == 3 && loaded[0] == loaded[2] && loaded[0] != program);
	assert(loaded[1]->right == loaded[0] && loaded[1]->items[0].expression == loaded[0]);
	assert(loaded[1]->items[0].annotation == loaded[0]);
	assert(loaded[1]->token.integer == INT64_MIN && !memcmp(loaded[1]->token.text, "a\0b", 3));
	assert(!source.terms.count && !destination.terms.count);
	assert(!pg_syntax_write(copy, count, loaded));
	compare_files(file, copy);
	run(&destination, loaded[0]);
	/* Every truncated prefix leaves the output parameters untouched. */
	rewind(file);
	FILE *prefix = tmpfile();
	assert(prefix);
	int byte;
	while ((byte = fgetc(file)) != EOF) {
		struct pg_graph incomplete;
		assert(!pg_graph_init(&incomplete));
		rewind(prefix);
		size_t sentinel = 123;
		const struct pg_syntax *const *unchanged = roots;
		assert(pg_syntax_read(prefix, &incomplete, 10000, &sentinel, &unchanged) == -1);
		assert(sentinel == 123 && unchanged == roots);
		pg_graph_destroy(&incomplete);
		assert(!fseek(prefix, 0, SEEK_END) && fputc(byte, prefix) != EOF && !fflush(prefix));
	}
	assert(!fclose(prefix));
	/* Shared deep syntax is transported iteratively; cycles remain invalid. */
	const struct pg_syntax *chain = program;
	for (size_t i = 0; i < 40000; ++i) {
		struct pg_syntax *s = pg_alloc(&source, sizeof(*s));
		assert(s);
		*s = (struct pg_syntax){.kind = PG_SYNTAX_APPLICATION, .left = chain, .right = chain};
		chain = s;
	}
	FILE *deep = tmpfile();
	assert(deep && !pg_syntax_write(deep, 1, &chain));
	rewind(deep);
	assert(!pg_syntax_read_checked(deep, &destination, 50000, &count, &loaded));
	assert(count == 1 && loaded[0]->left == loaded[0]->right);
	assert(!fclose(deep));
	nodes[0].left = &nodes[PG_SYNTAX_IMPORT];
	assert(pg_syntax_write(copy, 3, roots) == -1);
	assert(pg_syntax_validate(3, roots) == -1);
	assert(!fclose(file) && !fclose(copy));
	pg_graph_destroy(&destination); pg_graph_destroy(&source);
	puts("syntax image: exact DAG/token transport, ordinary Solve, sparse edges, truncation and deep sharing passed");
	return 0;
}
