#include "synthesis.h"
#include "host.h"
#include "synthesis_effect.h"
#include "synthesis_handler.h"
#include "synthesis_work.h"
#include "synthesis_source.h"
#include "synthesis_schema.h"
#include "synthesis_conversion.h"
#include "computation.h"
#include "identity.h"
#include "action.h"
#include "iadt.h"
#include "prelude.h"
#include "effect_inference.h"
#include "derivation.h"
#include "derivation_io.h"
#include "dag.h"
#include "typed_query.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct owner_test_state { long double aligned; unsigned starts; };

static struct pg_synthesis_input checked_input(const struct pg_evidence *proof)
{
	return (struct pg_synthesis_input){.checked = proof};
}

static struct pg_synthesis_input pending_input(struct pg_synthesis_job *job)
{
	return (struct pg_synthesis_input){.pending = pg_synthesis_pending(job)};
}

static int input_same(struct pg_synthesis_input left, struct pg_synthesis_input right)
{
	return left.checked == right.checked && left.pending == right.pending;
}

static struct pg_synthesis_input forwarded_output(const struct pg_synthesis_job *job)
{
	const struct pg_synthesis_work_class *role = pg_synthesis_work_role(job);
	return role && role->output && job->status == PG_SYNTHESIS_DONE
		? role->output(job) : (struct pg_synthesis_input){0};
}

static void borrowed_result(const struct pg_synthesis_job *job, const struct pg_evidence *expected)
{
	assert(job && !job->result && pg_synthesis_result(job) == expected);
	struct pg_synthesis_input output = forwarded_output(job);
	if (expected) assert(output.pending && pg_synthesis_input_result(output) == expected);
	else assert(!output.checked && !output.pending);
}

static int inspect_root_keys(void *owner, const struct pg_derivation_view *view)
{
	const void *const *keys = owner;
	assert(keys && !keys[view->count]);
	for (size_t i = 0; i < view->count; ++i) {
		const void *key = view->root(view->owner, i), *child;
		struct pg_derivation_input header;
		assert(key == keys[i] && !view->header(view->owner, key, &header));
		for (size_t j = 0; j < header.count; ++j)
			assert(view->child(view->owner, key, j, &child) == 1 && child);
		assert(view->child(view->owner, key, header.count, &child) == 0);
	}
	return 0;
}

static void owner_test_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
}

static struct pg_synthesis_projection prepared_rule(const struct pg_synthesis_job *job)
{
	return (struct pg_synthesis_projection){.rule = (void *)job->inputs[0], .value_kind = 0};
}

/* Test-only owner: production consumers retain queries in their own state.
 * Exercise borrowing and dispatch limits without restoring a wrapper API. */
static void query_consumer_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	for (size_t i = 0; i < job->input_count; ++i) {
		if (pg_synthesis_wait_pending(synthesis, job, (void *)job->inputs[i])) return;
		if (((const struct pg_typed_query *)job->inputs[i])->status < 0) {
			pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_ERROR); return;
		}
	}
	job->result = pg_typed_query_result(job->inputs[job->input_count - 1]);
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
}

static struct pg_synthesis_job *query_consumer(struct pg_synthesis *synthesis,
	struct pg_typed_query *first, struct pg_typed_query *second)
{
	static const struct pg_synthesis_work_class role = {
	.pending = PG_PENDING_SYNTHESIS,.advance = query_consumer_step};
	const void *inputs[] = {first, second};
	return pg_synthesis_work_request(synthesis, &role, 2, inputs);
}

static int failing_query_step(struct pg_typed_query *query)
{
	(void)query;
	return -1;
}

static void owner_test_start(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	struct owner_test_state *state = pg_synthesis_work_state(job, pg_synthesis_work_role(job));
	assert(state && !state->starts && state->aligned == 0);
	assert((uintptr_t)state % _Alignof(struct owner_test_state) == 0);
	state->starts = 1;
	pg_synthesis_enqueue(synthesis, job);
}

static void owner_test_destroy(struct pg_synthesis_job *job)
{
	unsigned *destroyed = (void *)pg_synthesis_work_input(job, 0);
	++*destroyed;
}

static void owner_work_storage(struct pg_typing *typing)
{
	static const struct pg_synthesis_work_class aligned = {
	.pending = PG_PENDING_SYNTHESIS,.size = sizeof(struct owner_test_state),
		.start = owner_test_start, .advance = owner_test_step, .destroy = owner_test_destroy};
	static const struct pg_synthesis_work_class empty = {
	.pending = PG_PENDING_SYNTHESIS,.advance = owner_test_step, .destroy = owner_test_destroy};
	static const struct pg_synthesis_work_class oversized = {
	.pending = PG_PENDING_SYNTHESIS,.size = SIZE_MAX, .advance = owner_test_step};
	struct pg_synthesis synthesis;
	struct pg_whnf_work normalization;
	assert(!pg_whnf_work_init(&normalization, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
	unsigned destroyed = 0;
	const void *inputs[] = {&destroyed, typing};
	struct pg_synthesis_job *jobs[2];
	for (size_t count = 1; count <= 2; ++count) {
		struct pg_synthesis_job *job = pg_synthesis_work_request(&synthesis, &aligned, count, inputs);
		assert(job && pg_synthesis_work_request(&synthesis, &aligned, count, inputs) == job);
		assert(!pg_synthesis_work_state(job, &empty));
		assert(pg_synthesis_work_input(job, count - 1) == inputs[count - 1]);
		assert(!pg_synthesis_work_input(job, count));
		assert(!pg_synthesis_allocation_object(&synthesis, job));
		assert(!pg_synthesis_match_allocation(pending_input(job), typing->graph));
		assert(!pg_synthesis_definition(job, (struct pg_token){.text = "x", .length = 1}));
		jobs[count - 1] = job;
	}
	assert(jobs[0] != jobs[1]);
	/* A copied owner tag does not give caller storage a canonical lifetime. */
	struct pg_synthesis_job copied = *jobs[0];
	assert(pg_synthesis_input_owned(&synthesis, pending_input(jobs[0])));
	assert(!pg_synthesis_input_owned(&synthesis, pending_input(&copied)));
	size_t retained_jobs = synthesis.jobs.count, retained_rules = synthesis.rule_inputs.count;
	struct pg_synthesis_job *retained_ready = synthesis.ready, *retained_tail = synthesis.ready_tail;
	struct pg_synthesis_input copied_inputs[] = {pending_input(&copied), pending_input(&copied)};
	assert(!pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, copied_inputs));
	assert(synthesis.jobs.count == retained_jobs && synthesis.rule_inputs.count == retained_rules && !synthesis.steps);
	assert(synthesis.ready == retained_ready && synthesis.ready_tail == retained_tail);
	copied.pending.owner = NULL;
	assert(!pg_synthesis_input_owned(&synthesis, pending_input(&copied)));
	struct pg_synthesis inactive = {0};
	assert(!pg_synthesis_input_owned(&inactive, pending_input(&copied)));
	struct pg_synthesis_job *zero = pg_synthesis_work_request(&synthesis, &empty, 1, inputs);
	assert(zero && zero != jobs[0] && !pg_synthesis_work_state(zero, &empty));
	assert(!pg_synthesis_work_request(&synthesis, &oversized, 0, NULL));
	assert(!pg_synthesis_work_request(&synthesis, &aligned, 1, NULL));
	assert(!pg_synthesis_work_request(NULL, &aligned, 1, inputs));
	assert(!pg_synthesis_work_request(&synthesis, NULL, 1, inputs));
	assert(!pg_synthesis_work_request(&synthesis, &aligned, SIZE_MAX, inputs));
	assert(synthesis.jobs.count == 3);
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && pg_synthesis_status(zero) == PG_SYNTHESIS_PENDING);
	pg_synthesis_advance(&synthesis, 64);
	assert(synthesis.steps == 3 && !synthesis.ready);
	assert(pg_synthesis_status(zero) == PG_SYNTHESIS_DONE && !pg_synthesis_result(zero));
	assert(pg_synthesis_work_request(&synthesis, &aligned, 1, inputs) == jobs[0]);
	assert(((struct owner_test_state *)pg_synthesis_work_state(jobs[0], &aligned))->starts == 1);
	pg_synthesis_advance(&synthesis, 64);
	assert(synthesis.steps == 3 && synthesis.jobs.count == 3);
	const void *combined[] = {&destroyed, jobs[0]};
	uint64_t hash;
	assert(!pg_synthesis_work_find(&synthesis, &aligned, 2, combined, &hash));
	struct pg_synthesis_job *pending = pg_synthesis_work_insert(&synthesis, &aligned, 2, combined, hash);
	assert(pending == pg_synthesis_work_request(&synthesis, &aligned, 2, combined));
	assert(pending == pg_synthesis_work_find(&synthesis, &aligned, 2, combined, NULL));
	assert(pg_synthesis_status(pending) == PG_SYNTHESIS_PENDING);
	/* Opaque untyped inputs isolate request ordering from source preparation.
	 * An APP shape requests both children before waiting for either one. */
	struct pg_derivation_input application = {.rule = PG_APP_ELIM, .count = 2};
	struct pg_synthesis_input arguments[] = {{.pending = pg_synthesis_pending(zero)}, {.pending = pg_synthesis_pending(jobs[0])}};
	struct pg_synthesis_job *app = pg_synthesis_rule_inputs(&synthesis, &application, arguments, NULL, NULL);
	struct pg_synthesis_structure shape = pg_synthesis_term_structure(&synthesis, app);
	pg_synthesis_advance(&synthesis, 3);
	size_t requests = synthesis.jobs.count;
	assert(pg_synthesis_structure_valid(pg_synthesis_term_structure(&synthesis, zero)));
	assert(pg_synthesis_structure_valid(pg_synthesis_term_structure(&synthesis, jobs[0])));
	assert(synthesis.jobs.count == requests);
	assert(pg_synthesis_structure_status(shape) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(shape.pending));
	pg_synthesis_destroy(&synthesis);
	assert(destroyed == 4);
	pg_whnf_work_destroy(&normalization);
	printf("owner work: %zu-byte shared header, private alignment, exact reuse and single lifecycle passed\n", sizeof(struct pg_synthesis_job));
}

static int total_effect_type_view(const struct pg_term *term,
	const struct pg_effect_row **effects, const struct pg_term **value)
{
	enum pg_totality totality;
	return pg_computation_type_view(term, &totality, effects, value) && totality == PG_TOTALITY_TOTAL;
}

static int total_return_type_view(const struct pg_term *term, const struct pg_term **value)
{
	const struct pg_effect_row *effects;
	return total_effect_type_view(term, &effects, value) && !pg_effect_count(effects);
}

static const struct pg_term *total_return_type(struct pg_graph *graph, const struct pg_term *value)
{
	return pg_computation_type(graph, PG_TOTALITY_TOTAL, pg_effect_row(graph, 0, NULL), value);
}

/* Different proof paths may establish the same judgement without being interned
 * as one derivation. Check its semantic fields independently of that choice. */
static void same_judgement(const struct pg_evidence *left, const struct pg_evidence *right)
{
	assert(left && right);
	assert(pg_evidence_context(left) == pg_evidence_context(right));
	assert(pg_evidence_judgement(left) == pg_evidence_judgement(right));
	assert(pg_alpha_equal(pg_evidence_subject(left)->core, pg_evidence_subject(right)->core) == 1);
	assert(pg_alpha_equal(pg_evidence_classifier(left), pg_evidence_classifier(right)) == 1);
}

static struct pg_synthesis_job *request(struct pg_synthesis *synthesis,
	const struct pg_source_scope *scope, const char *source)
{
	struct pg_parser parser;
	struct pg_definition definition;
	pg_parser_init(&parser, synthesis->typing->graph, source, strlen(source));
	assert(pg_parser_next(&parser, &definition) == 1);
	size_t jobs = synthesis->jobs.count, proofs = synthesis->typing->proofs.count;
	uint64_t steps = synthesis->steps;
	struct pg_synthesis_job *job = pg_synthesis_request(synthesis, scope, definition.expression);
	assert(job && synthesis->steps == steps && synthesis->typing->proofs.count == proofs);
	if (synthesis->jobs.count > jobs) {
		assert(pg_synthesis_status(job) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(job));
	}
	jobs = synthesis->jobs.count;
	assert(pg_synthesis_request(synthesis, scope, definition.expression) == job);
	assert(synthesis->jobs.count == jobs);
	assert(pg_parser_next(&parser, &definition) == 0);
	return job;
}

static struct pg_synthesis_job *program(struct pg_synthesis *synthesis,
	const struct pg_source_scope *scope, const char *source)
{
	struct pg_parser parser;
	pg_parser_init(&parser, synthesis->typing->graph, source, strlen(source));
	const struct pg_syntax *syntax = pg_parser_program(&parser);
	assert(syntax);
	struct pg_synthesis_job *job = pg_synthesis_request(synthesis, scope, syntax);
	assert(job && pg_synthesis_status(job) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_request(synthesis, scope, syntax) == job);
	return job;
}

static const struct pg_evidence *complete_with_budget(struct pg_synthesis *synthesis,
	struct pg_synthesis_job *job, enum pg_synthesis_status expected, unsigned budget)
{
	unsigned steps = 0;
	while (pg_synthesis_status(job) == PG_SYNTHESIS_PENDING) {
		assert(!pg_synthesis_result(job));
		assert(++steps < budget);
		pg_synthesis_advance(synthesis, 1);
	}
	assert(pg_synthesis_status(job) == expected);
	assert(!pg_synthesis_dependency(job));
	assert(!pg_synthesis_cycle(job));
	return pg_synthesis_result(job);
}

static const struct pg_evidence *complete(struct pg_synthesis *synthesis,
	struct pg_synthesis_job *job, enum pg_synthesis_status expected)
{
	return complete_with_budget(synthesis, job, expected, 10000);
}

static int structure_same(struct pg_synthesis_structure left, struct pg_synthesis_structure right)
{
	return left.term == right.term && left.pending == right.pending;
}

static void complete_structure(struct pg_synthesis *synthesis,
	struct pg_synthesis_structure input, enum pg_synthesis_status expected)
{
	if (input.pending) complete(synthesis, input.pending, expected);
	assert(pg_synthesis_structure_status(input) == expected);
}

static void transparent_structural_inputs(struct pg_typing *typing)
{
	for (unsigned chunk = 1; chunk <= 17; chunk *= 17) {
		struct pg_whnf_work normalization;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&normalization, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
		const struct pg_evidence *empty = pg_prove_empty_context(typing);
		struct pg_synthesis_input context = checked_input(empty);
		struct pg_synthesis_job *universe = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &context);
		struct pg_synthesis_job *value = pg_synthesis_plain_rule_inputs(&synthesis, PG_VALUE_FROM_TYPE, NULL, 1,
			&(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe)});
		struct pg_synthesis_job *type = pg_synthesis_plain_rule_inputs(&synthesis, PG_TYPE_FROM_VALUE, NULL, 1,
			&(struct pg_synthesis_input){.pending = pg_synthesis_pending(value)});
		size_t leaf_jobs = synthesis.jobs.count, leaf_proofs = typing->proofs.count;
		size_t leaf_occurrences = typing->occurrences.count;
		uint64_t leaf_steps = synthesis.steps;
		struct pg_synthesis_structure term = pg_synthesis_term_structure(&synthesis, universe);
		struct pg_synthesis_structure classifier = pg_synthesis_classifier_structure(&synthesis, universe);
		assert(!term.pending && term.term == pg_universe(typing->graph, 0));
		assert(!classifier.pending && classifier.term == pg_universe(typing->graph, 1));
		assert(synthesis.jobs.count == leaf_jobs && synthesis.steps == leaf_steps);
		assert(typing->proofs.count == leaf_proofs && typing->occurrences.count == leaf_occurrences);
		size_t jobs = synthesis.jobs.count;
		assert(structure_same(pg_synthesis_term_structure(&synthesis, value), term));
		assert(structure_same(pg_synthesis_type_structure(&synthesis, type), term));
		assert(structure_same(pg_synthesis_term_structure(&synthesis, type), term));
		assert(structure_same(pg_synthesis_classifier_structure(&synthesis, value), classifier));
		assert(structure_same(pg_synthesis_classifier_structure(&synthesis, type), classifier));
		assert(jobs == synthesis.jobs.count);
		struct pg_synthesis_job *tail = type;
		for (size_t i = 0; i < 4096; ++i)
			tail = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
				(struct pg_synthesis_input[]){context, {.pending = pg_synthesis_pending(tail)}});
		assert(tail);
		jobs = synthesis.jobs.count;
		assert(structure_same(pg_synthesis_term_structure(&synthesis, tail), term));
		assert(structure_same(pg_synthesis_type_structure(&synthesis, tail), term));
		assert(structure_same(pg_synthesis_classifier_structure(&synthesis, tail), classifier));
		assert(jobs == synthesis.jobs.count);
		uint64_t steps = synthesis.steps;
		size_t proofs = typing->proofs.count, terms = typing->graph->terms.count;
		pg_synthesis_advance_pending(&synthesis, pg_synthesis_pending(tail), 0);
		assert(steps == synthesis.steps && jobs == synthesis.jobs.count);
		assert(proofs == typing->proofs.count && terms == typing->graph->terms.count);
		while (pg_synthesis_status(tail) == PG_SYNTHESIS_PENDING) {
			assert(synthesis.steps - steps < 20000);
			pg_synthesis_advance(&synthesis, chunk);
		}
		assert(pg_synthesis_status(tail) == PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(term) == pg_evidence_subject(pg_synthesis_result(tail))->core);
		assert(pg_synthesis_type_structure_result(classifier) == pg_evidence_classifier(pg_synthesis_result(tail)));
		/* A fresh checked view reads typed data; retained raw views are not
		 * overwritten or taken as acceptance of the transparent rules. */
		struct pg_synthesis_structure checked = pg_synthesis_type_structure(&synthesis, tail);
		assert(!checked.pending && checked.term == pg_synthesis_type_structure_result(term));
		const struct pg_object *binder = pg_binder(typing->graph);
		const struct pg_evidence *scope = pg_prove_context_extension(typing, empty, binder,
			pg_prove_universe(typing, empty, 0));
		const struct pg_evidence *variable = pg_prove_variable(typing, scope, binder);
		/* Raw syntax is available without a shape Job, including before a
		 * malformed premise is rejected. It does not grant typing admission. */
		const struct pg_object *objects[] = {binder, pg_host_type("Int"),
			pg_host_integer(typing->graph, pg_host_type("Int"), 7), pg_host_function(0)};
		const enum pg_evidence_rule rules[] = {PG_VARIABLE, PG_HOST_TYPE_FORM,
			PG_HOST_VALUE_INTRO, PG_HOST_FUNCTION_INTRO};
		for (size_t i = 0; i < sizeof(rules) / sizeof(*rules); ++i) {
			struct pg_derivation_input header = {.rule = rules[i], .count = 1};
			if (i) header.parameters.constant = objects[i];
			else header.parameters.binder = objects[i];
			struct pg_synthesis_job *leaf = pg_synthesis_rule_inputs(&synthesis, &header,
				&(struct pg_synthesis_input){.checked = variable}, NULL, NULL);
			assert(leaf);
			size_t count = synthesis.jobs.count, proofs = typing->proofs.count;
			size_t occurrences = typing->occurrences.count;
			uint64_t steps = synthesis.steps;
			struct pg_synthesis_structure raw = pg_synthesis_term_structure(&synthesis, leaf);
			assert(!raw.pending && raw.term == pg_reference(typing->graph, objects[i]));
			size_t terms = typing->graph->terms.count;
			assert(structure_same(raw, pg_synthesis_term_structure(&synthesis, leaf)));
			pg_synthesis_advance(&synthesis, 0);
			assert(count == synthesis.jobs.count && steps == synthesis.steps);
			assert(proofs == typing->proofs.count && occurrences == typing->occurrences.count);
			assert(terms == typing->graph->terms.count && !pg_synthesis_result(leaf));
			complete(&synthesis, leaf, PG_SYNTHESIS_REJECTED);
		}
		struct pg_derivation_input overflow = {.rule = PG_UNIVERSE_FORM,
			.parameters.level = UINT64_MAX, .count = 1};
		struct pg_synthesis_job *too_high = pg_synthesis_rule_inputs(&synthesis, &overflow, &context, NULL, NULL);
		struct pg_synthesis_structure overflow_type = pg_synthesis_classifier_structure(&synthesis, too_high);
		assert(!overflow_type.term);
		complete(&synthesis, too_high, PG_SYNTHESIS_REJECTED);
		complete_structure(&synthesis, overflow_type, PG_SYNTHESIS_REJECTED);
		struct pg_synthesis_job *invalid = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
			(struct pg_synthesis_input[]){context, checked_input(variable)});
		struct pg_synthesis_structure raw = pg_synthesis_term_structure(&synthesis, invalid);
		assert(!raw.pending && raw.term == pg_evidence_subject(variable)->core);
		assert(!pg_synthesis_result(invalid));
		complete(&synthesis, invalid, PG_SYNTHESIS_REJECTED);
		const struct pg_evidence *computation = pg_prove_return(typing, variable);
		invalid = pg_synthesis_plain_rule_inputs(&synthesis, PG_TYPE_FROM_VALUE, NULL, 1,
			&(struct pg_synthesis_input){.checked = computation});
		raw = pg_synthesis_type_structure(&synthesis, invalid);
		assert(raw.term == pg_evidence_subject(computation)->core);
		assert(!pg_synthesis_result(invalid));
		complete(&synthesis, invalid, PG_SYNTHESIS_REJECTED);
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&normalization);
	}
	puts("transparent structure: borrowed queries, 4096 inputs, split/zero fuel and invalid rule rejection passed");
}

static void borrowed_subject_shapes(struct pg_typing *typing)
{
	for (unsigned chunk = 1; chunk <= 17; chunk *= 17) {
		for (unsigned checked = 0; checked < 2; ++checked) {
			struct pg_whnf_work normalization;
			struct pg_synthesis synthesis, foreign;
			assert(!pg_whnf_work_init(&normalization, typing->graph));
			assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
			assert(!pg_synthesis_init(&foreign, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
			const struct pg_evidence *empty = pg_prove_empty_context(typing);
			const struct pg_evidence *value = pg_prove_type_value(typing, pg_prove_universe(typing, empty, 0));
			const struct pg_evidence *quoted = pg_prove_thunk(typing, pg_prove_return(typing, value));
			const struct pg_evidence *expected = pg_prove_thunk_type(typing,
				pg_prove_return_type(typing, pg_prove_universe(typing, empty, 1)));
			assert(quoted && expected);
			struct pg_synthesis_input input = checked_input(quoted);
			if (!checked) {
				struct pg_synthesis_job *returned = pg_synthesis_plain_rule_inputs(&synthesis,
					PG_RETURN_INTRO, NULL, 1, &(struct pg_synthesis_input){.checked = value});
				struct pg_synthesis_job *thunk = pg_synthesis_plain_rule_inputs(&synthesis,
					PG_THUNK_INTRO, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)});
				input = pending_input(thunk);
			}
			struct pg_synthesis_structure shape = pg_synthesis_term_structure_input(&synthesis, input);
			struct pg_synthesis_input tail = input;
			for (size_t i = 0; i < 512; ++i) {
				tail = pending_input(pg_synthesis_expect_inputs(&synthesis, tail, checked_input(expected)));
				tail = pg_synthesis_normalize_classifier(&synthesis, checked_input(empty), tail);
				assert(tail.pending);
			}
			struct pg_synthesis_job *bad = pg_synthesis_expect_inputs(&synthesis, tail,
				checked_input(pg_prove_universe(typing, empty, 0)));
			size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
			size_t occurrences = typing->occurrences.count, terms = typing->graph->terms.count;
			uint64_t steps = synthesis.steps;
			assert(structure_same(shape, pg_synthesis_term_structure_input(&synthesis, tail)));
			assert(structure_same(shape, pg_synthesis_term_structure(&synthesis, bad)));
			assert(!pg_synthesis_structure_valid(pg_synthesis_term_structure_input(&foreign, tail)));
			pg_synthesis_advance(&synthesis, 0);
			assert(jobs == synthesis.jobs.count && steps == synthesis.steps);
			assert(proofs == typing->proofs.count && occurrences == typing->occurrences.count);
			assert(terms == typing->graph->terms.count && !pg_synthesis_input_result(tail));
			complete_structure(&synthesis, shape, PG_SYNTHESIS_DONE);
			assert(pg_synthesis_type_structure_result(shape) == pg_evidence_subject(quoted)->core);
			steps = synthesis.steps;
			while (pg_synthesis_pending_status(tail.pending) == PG_SYNTHESIS_PENDING) {
				assert(synthesis.steps - steps < 20000);
				pg_synthesis_advance(&synthesis, chunk);
			}
			assert(pg_synthesis_pending_status(tail.pending) == PG_SYNTHESIS_DONE);
			const struct pg_evidence *result = pg_synthesis_input_result(tail);
			assert(pg_evidence_subject(result)->core == pg_synthesis_type_structure_result(shape));
			complete(&synthesis, bad, PG_SYNTHESIS_REJECTED);
			jobs = synthesis.jobs.count;
			assert(structure_same(shape, pg_synthesis_term_structure_input(&synthesis, tail)));
			assert(structure_same(shape, pg_synthesis_term_structure(&synthesis, bad)));
			assert(jobs == synthesis.jobs.count && !pg_synthesis_result(bad));
			pg_synthesis_destroy(&foreign);
			pg_synthesis_destroy(&synthesis);
			pg_whnf_work_destroy(&normalization);
		}
	}
	puts("subject shapes: post-check/normalization borrow one query through 1024 aliases without accepting assertions");
}

static const struct pg_evidence *complete_pending(struct pg_synthesis *synthesis,
	struct pg_pending *pending, enum pg_synthesis_status expected)
{
	for (size_t steps = 0; pg_synthesis_pending_status(pending) == PG_SYNTHESIS_PENDING; ++steps) {
		assert(steps < 10000);
		pg_synthesis_advance_pending(synthesis, pending, 1);
	}
	assert(pg_synthesis_pending_status(pending) == expected);
	return pg_pending_result(pending);
}

static const struct pg_evidence *complete_input(struct pg_synthesis *synthesis,
	struct pg_synthesis_input input, enum pg_synthesis_status expected)
{
	if (!input.checked) return complete_pending(synthesis, input.pending, expected);
	assert(!input.pending && expected == PG_SYNTHESIS_DONE);
	return input.checked;
}

static const struct pg_evidence *normalize(struct pg_synthesis *synthesis,
	const struct pg_evidence *context, const struct pg_evidence *input)
{
	return complete(synthesis, pg_synthesis_normalize(synthesis, context, input), PG_SYNTHESIS_DONE);
}

static void pending_index_transport(void)
{
	const char *source =
		"Nat := @{zero:*; succ:*->*;}; Bool := @{true:*; false:*;};"
		"pick := \\b:Bool => b @true => (\\n:Nat => n) @false => (\\n:Nat => Nat.zero);"
		"Box := @\\n:Nat => {mk:(k:Nat)->* k;};"
		"Trace := \\f:Bool->Nat->Nat => \\b:Bool => \\n:Nat => @\\result:Nat => {done:* (f b n);};"
		"value := \\b:Bool => \\n:Nat => Box.mk (pick b n);"
		"consume := \\p:Box Nat.zero => Nat.zero;"
		"good := \\b:Bool => \\n:Nat => \\trace:Trace (&pick) b n Nat.zero => trace @done => consume (value b n);"
		"good :: (b:Bool)->(n:Nat)->Trace (&pick) b n Nat.zero->Nat;";
	for (unsigned cancel = 0; cancel <= 1; ++cancel) {
		struct pg_graph graph;
		struct pg_typing typing;
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
		assert(!pg_whnf_work_init(&work, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
		const struct pg_term *unit = pg_universe(&graph, 0);
		struct pg_synthesis_job *comparison = pg_synthesis_compare_terms(&synthesis, unit, unit);
		struct pg_synthesis_job *root = program(&synthesis, pg_synthesis_root(&synthesis), source);
		unsigned waits = 0;
		while (pg_synthesis_status(root) == PG_SYNTHESIS_PENDING) {
			assert(synthesis.ready && synthesis.steps < 100000);
			struct pg_synthesis_job *current = synthesis.ready;
			pg_synthesis_advance(&synthesis, 1);
			struct pg_synthesis_input target = pg_synthesis_index_transport_target(current);
			if (!target.checked && !target.pending) continue;
			assert(pg_synthesis_work_role(current)->size == 2 * sizeof(void *));
			const struct pg_synthesis_job *dependency = pg_synthesis_dependency(current);
			if (!dependency || pg_synthesis_work_role(dependency) != pg_synthesis_work_role(comparison)) continue;
			assert(current->status == PG_SYNTHESIS_PENDING);
			assert(dependency->status == PG_SYNTHESIS_PENDING);
			/* Reenter while conversion is pending: the candidate's fresh binder,
			 * Context and endpoint maps must remain the same checked objects.
			 * Only the abandoned run is probed: synthetic extra subscriptions
			 * must not be delivered by the normal exactly-once scheduler. */
			size_t contexts = typing.contexts.count, proofs = typing.proofs.count;
			size_t terms = graph.terms.count, jobs = synthesis.jobs.count;
			for (unsigned retry = 0; cancel && retry < 3; ++retry) {
				pg_synthesis_work_role(current)->advance(&synthesis, current);
				assert(pg_synthesis_dependency(current) == dependency);
				assert(typing.contexts.count == contexts && typing.proofs.count == proofs);
				assert(graph.terms.count == terms && synthesis.jobs.count == jobs);
			}
			++waits;
			assert(pg_synthesis_index_transport(&synthesis, pg_synthesis_work_dependency(current, 0),
				pg_synthesis_work_dependency(current, 2), pg_synthesis_work_dependency(current, 4)) == current);
			if (cancel) break;
		}
		assert(waits);
		assert(pg_synthesis_status(root) == (cancel ? PG_SYNTHESIS_PENDING : PG_SYNTHESIS_DONE));
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
		pg_typing_destroy(&typing);
		pg_graph_destroy(&graph);
	}
	puts("index transport: retained candidate scope/maps, shared comparison wait, reuse and cancellation passed");
}

static void pending_index_inputs(struct pg_typing *typing)
{
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *universe = pg_prove_universe(typing, empty, 0);
	const struct pg_effect_row *row = pg_effect_row(typing->graph, 0, NULL);
	const struct pg_evidence *domain = pg_prove_thunk_type(typing,
		pg_prove_computation_type(typing, PG_TOTALITY_UNSPECIFIED, row, universe));
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder, domain);
	const struct pg_evidence *value = pg_prove_variable(typing, context, binder);
	for (unsigned pending = 1; pending <= 3; ++pending) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		struct pg_effect_inference effects;
		assert(!pg_whnf_work_init(&work, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_effect_inference_init(&effects, typing->graph));
		struct pg_derivation_input formation = {.rule = PG_RETURN_TYPE_FORM, .count = 1};
		struct pg_synthesis_job *carrier = pg_synthesis_rule_inputs(&synthesis, &formation,
			&(struct pg_synthesis_input){.checked = universe}, &effects, pg_effect_equation(&effects, row));
		struct pg_synthesis_job *type = pg_synthesis_plain_rule_inputs(&synthesis, PG_THUNK_TYPE_FORM, NULL, 1,
			&(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier)});
		struct pg_synthesis_job *fields = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, binder, 2,
			(struct pg_synthesis_input[]){checked_input(empty), pending_input(type)});
		struct pg_synthesis_input c = pending & 1 ? pending_input(fields) : checked_input(context);
		struct pg_synthesis_input target = pending & 2 ? pending_input(fields) : checked_input(empty);
		struct pg_synthesis_job *result = pg_synthesis_index_result(&synthesis, c, checked_input(value), target);
		assert(result && pg_synthesis_index_result(&synthesis, c, checked_input(value), target) == result);
		assert(!pg_synthesis_result(fields));
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && !pg_synthesis_result(result));
		unsigned waits = 0;
		while (pg_synthesis_status(result) == PG_SYNTHESIS_PENDING) {
			assert(synthesis.ready && synthesis.steps < 1000);
			pg_synthesis_advance(&synthesis, 1);
			if (pg_synthesis_dependency(result) == fields) {
				++waits;
				pg_effect_inference_seal(&effects);
			}
		}
		assert(waits && pg_synthesis_status(result) == PG_SYNTHESIS_DONE);
		same_judgement(pg_synthesis_result(result), value);
		assert(pg_synthesis_index_result(&synthesis, c, checked_input(value), target) == result);
		pg_synthesis_destroy(&synthesis);
		pg_effect_inference_destroy(&effects);
		pg_whnf_work_destroy(&work);
	}
	puts("index result: pending source/destination Contexts, stable request and zero-fuel inactivity passed");
}

static void accepted_structures(struct pg_typing *typing)
{
	const char *sources[] = {
		"v := @;", "v := @ -> @;", "v := \\x : @ => x;",
		"v := &(\\x : @ => x);", "v := (\\x : @ => x) (@{ unit : *; });",
		"v := { x := @; x; };"
	};
	struct pg_whnf_work normalization;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&normalization, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		struct pg_synthesis_job *producer = request(&synthesis, pg_synthesis_root(&synthesis), sources[i]);
		const struct pg_evidence *proof = complete(&synthesis, producer, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_definition(producer, (struct pg_token){.text = "v", .length = 1}));
		while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
		const struct pg_occurrence *subject = pg_evidence_subject(proof);
		enum pg_evidence_judgement kind = pg_evidence_judgement(proof);
		int is_type = kind == PG_JUDGEMENT_VALUE_TYPE || kind == PG_JUDGEMENT_COMPUTATION_TYPE;
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
		size_t occurrences = typing->occurrences.count, terms = typing->graph->terms.count;
		size_t whnf = normalization.jobs.count, nf = normalization.normal_forms.count;
		uint64_t steps = synthesis.steps;
		struct pg_synthesis_structure term = pg_synthesis_term_structure(&synthesis, producer);
		struct pg_synthesis_structure classifier = pg_synthesis_classifier_structure(&synthesis, producer);
		struct pg_synthesis_structure type = pg_synthesis_type_structure(&synthesis, producer);
		pg_synthesis_advance(&synthesis, 3);
		assert(pg_synthesis_structure_status(term) == PG_SYNTHESIS_DONE);
		assert(pg_synthesis_structure_status(classifier) == PG_SYNTHESIS_DONE);
		assert(pg_synthesis_structure_status(type) == (is_type ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_UNSUPPORTED));
		assert(pg_synthesis_type_structure_result(term) == subject->core);
		assert(pg_synthesis_type_structure_result(classifier) == subject->classifier);
		assert(pg_synthesis_type_structure_result(type) == (is_type ? subject->core : NULL));
		assert(!term.pending && !classifier.pending && !type.pending);
		assert(structure_same(pg_synthesis_term_structure_input(&synthesis, checked_input(proof)), term));
		assert(structure_same(pg_synthesis_classifier_structure_input(&synthesis, checked_input(proof)), classifier));
		assert(structure_same(pg_synthesis_type_structure_input(&synthesis, checked_input(proof)), type));
		assert(structure_same(pg_synthesis_term_structure(&synthesis, producer), term));
		assert(structure_same(pg_synthesis_classifier_structure(&synthesis, producer), classifier));
		assert(structure_same(pg_synthesis_type_structure(&synthesis, producer), type));
		assert(synthesis.steps == steps && synthesis.jobs.count == jobs && !synthesis.ready);
		assert(typing->proofs.count == proofs && typing->occurrences.count == occurrences);
		assert(typing->graph->terms.count == terms);
		assert(normalization.jobs.count == whnf && normalization.normal_forms.count == nf);
	}
	/* A pending family application becomes a type value in a lambda body,
	 * unlike an ordinary computation application. */
	const struct pg_evidence *family_body = complete(&synthesis, program(&synthesis,
		pg_synthesis_root(&synthesis), "{{ N := @{zero:*;}; F := @\\n:N=>{atZero:* N.zero;};"
		"f := &(\\n:N=>F n); }}.f;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(family_body) == PG_JUDGEMENT_VALUE);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&normalization);
	puts("accepted structure: exact typed projections without premise reconstruction or evaluation");
}

static void direct_body_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *type = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *value = pg_prove_type_value(typing, type);
	const struct pg_evidence *computation = pg_prove_return_contract(typing, PG_TOTALITY_TOTAL, value);
	const struct pg_evidence *inputs[] = {type, value, computation};
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder, type);
	assert(context);
	struct pg_synthesis_job *producer = request(&synthesis, pg_synthesis_root(&synthesis), "p:=@;");
	struct pg_synthesis_job *foreign = request(&other, pg_synthesis_root(&other), "p:=@;");
	for (size_t i = 0; i < 3; ++i) {
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
		uint64_t steps = synthesis.steps;
		struct pg_synthesis_input body = pg_synthesis_body(&synthesis, checked_input(inputs[i]), checked_input(empty));
		assert(pg_synthesis_input_owned(&synthesis, body));
		assert(synthesis.jobs.count == jobs + (i == 0 ? 2 : i == 1 ? 1 : 0));
		assert(typing->proofs.count == proofs);
		assert(input_same(pg_synthesis_body(&synthesis, checked_input(inputs[i]), checked_input(empty)), body));
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps);
		if (body.pending) {
			struct pg_synthesis_job *rule = pg_pending_job(body.pending);
			assert(rule && pg_synthesis_plain_derivation(rule)->rule == PG_RETURN_INTRO);
			assert(!pg_synthesis_body_input(rule).checked && !pg_synthesis_body_input(rule).pending);
			struct pg_synthesis_job *consumer = pg_synthesis_plain_rule_inputs(&synthesis,
				PG_THUNK_INTRO, NULL, 1, &body);
			assert(consumer && pg_synthesis_await_input(&synthesis, consumer, body));
			assert(consumer->dependency->child == rule);
			assert(!consumer->result);
			assert(pg_evidence_rule(complete(&synthesis, consumer, PG_SYNTHESIS_DONE)) == PG_THUNK_INTRO);
		} else assert(body.checked == computation);
		assert(complete_input(&synthesis, body, PG_SYNTHESIS_DONE) == computation);
		assert(input_same(pg_synthesis_body(&synthesis, checked_input(inputs[i]), checked_input(empty)), body));
		complete(&synthesis, pg_pending_job(pg_synthesis_body(&synthesis, checked_input(inputs[i]), checked_input(context)).pending), PG_SYNTHESIS_REJECTED);
	}
	/* No checked leaf becomes a completed scheduler node. */
	size_t jobs = synthesis.jobs.count;
	assert(!pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){type, pg_synthesis_pending(producer)}, checked_input(empty)).pending));
	assert(!pg_pending_job(pg_synthesis_body(&synthesis, pending_input(foreign), checked_input(empty)).pending));
	assert(!pg_pending_job(pg_synthesis_body(&synthesis, checked_input(type), pending_input(foreign)).pending));
	assert(synthesis.jobs.count == jobs);
	complete(&synthesis, pg_pending_job(pg_synthesis_body(&synthesis, checked_input(value), checked_input(type)).pending), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_pending_job(pg_synthesis_body(&synthesis, checked_input(empty), checked_input(empty)).pending), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *invalid = request(&synthesis, pg_synthesis_root(&synthesis), "v:=&(@); ");
	struct pg_synthesis_input unchecked_body = pg_synthesis_body(&synthesis, pending_input(invalid), (struct pg_synthesis_input){0});
	assert(!pg_synthesis_input_result(unchecked_body));
	complete_input(&synthesis, unchecked_body, PG_SYNTHESIS_REJECTED);
	assert(!pg_synthesis_input_result(unchecked_body));
	const struct pg_evidence *variable = pg_prove_variable(typing, context, binder);
	jobs = synthesis.jobs.count;
	struct pg_synthesis_input unchanged = pg_synthesis_abstract(&synthesis, empty, empty, checked_input(computation));
	assert(unchanged.checked == computation && !unchanged.pending && synthesis.jobs.count == jobs);
	assert(input_same(pg_synthesis_body(&synthesis, unchanged, (struct pg_synthesis_input){0}), unchanged));
	/* A ready computation retains its actual pending identity, without discovery. */
	struct pg_synthesis_job *completed = pg_synthesis_plain_rule_inputs(&synthesis,
		PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){checked_input(empty), unchanged});
	assert(complete(&synthesis, completed, PG_SYNTHESIS_DONE) == computation);
	jobs = synthesis.jobs.count;
	struct pg_synthesis_input discovered = pg_synthesis_body(&synthesis, pending_input(completed), checked_input(empty));
	assert(input_same(discovered, pending_input(completed)) && synthesis.jobs.count == jobs);
	assert(input_same(pg_synthesis_abstract(&synthesis, empty, empty, pending_input(completed)), discovered));
	assert(complete_input(&synthesis, discovered, PG_SYNTHESIS_DONE) == computation);
	assert(input_same(pg_synthesis_body(&synthesis, pending_input(completed), checked_input(empty)), discovered));
	const struct pg_evidence *inner_type = pg_prove_universe(typing, context, 0);
	struct pg_synthesis_job *inner = pg_pending_job(pg_synthesis_body(&synthesis, checked_input(inner_type), checked_input(context)).pending);
	const struct pg_evidence *inner_result = complete(&synthesis, inner, PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(inner_result)->core == pg_evidence_subject(computation)->core);
	assert(inner != pg_pending_job(pg_synthesis_body(&synthesis, checked_input(type), checked_input(empty)).pending));
	assert(pg_evidence_context(inner_result) != pg_evidence_context(computation));
	struct pg_synthesis_job *lambda = pg_pending_job(pg_synthesis_abstract(&synthesis, empty, context, checked_input(variable)).pending);
	assert(lambda && pg_pending_job(pg_synthesis_abstract(&synthesis, empty, context, checked_input(variable)).pending) == lambda);
	const struct pg_evidence *abstracted = complete(&synthesis, lambda, PG_SYNTHESIS_DONE);
	const struct pg_term *returned = pg_application(typing->graph,
		pg_reference(typing->graph, &pg_return_operation), pg_evidence_subject(variable)->core);
	assert(pg_evidence_subject(abstracted)->core == pg_lambda(typing->graph, binder, returned));
	assert(!pg_pending_job(pg_synthesis_abstract(&synthesis, context, empty, checked_input(variable)).pending));
	struct pg_graph graph;
	struct pg_typing typing_other;
	assert(!pg_graph_init(&graph) && !pg_typing_init(&typing_other, &graph));
	const struct pg_evidence *wrong = pg_prove_universe(&typing_other, pg_prove_empty_context(&typing_other), 0);
	jobs = synthesis.jobs.count;
	assert(!pg_pending_job(pg_synthesis_body(&synthesis, checked_input(wrong), checked_input(empty)).pending));
	assert(synthesis.jobs.count == jobs);
	pg_typing_destroy(&typing_other); pg_graph_destroy(&graph);
	pg_synthesis_destroy(&other); pg_synthesis_destroy(&synthesis); pg_whnf_work_destroy(&work);
	puts("direct bodies: known inputs/rules borrowed without preparation jobs; pending contexts still checked");
}

static void direct_name_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *type = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *value = pg_prove_type_value(typing, type);
	const struct pg_evidence *returned = pg_prove_return_contract(typing, PG_TOTALITY_TOTAL, value);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *functions[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *domain = pg_prove_universe(typing, empty, i);
		const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder, domain);
		functions[i] = pg_prove_lambda(typing,
			pg_prove_pi(typing, context, pg_prove_return_type(typing, pg_prove_projection(typing, context, domain))),
			pg_prove_return(typing, pg_prove_variable(typing, context, binder)));
		assert(functions[i]);
	}
	assert(pg_evidence_subject(functions[0])->core == pg_evidence_subject(functions[1])->core);
	assert(pg_evidence_subject(functions[0]) != pg_evidence_subject(functions[1]));
	const struct pg_evidence *inputs[] = {type, value, returned, functions[0], functions[1]};
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis), *scopes[5];
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "f", .length = 1};
	size_t jobs = synthesis.jobs.count, terms = typing->graph->terms.count;
	size_t proofs = typing->proofs.count, occurrences = typing->occurrences.count;
	for (size_t i = 0; i < 5; ++i) {
		scopes[i] = pg_synthesis_name(&synthesis, root, name, checked_input(inputs[i]));
		assert(scopes[i]);
		struct pg_source_environment environment;
		assert(!pg_synthesis_environment_input(&synthesis, scopes[i], &environment));
		assert(environment.parent == root && environment.value.checked == inputs[i]);
		assert(!environment.value.pending);
		for (size_t repeat = 0; repeat < 10; ++repeat) {
			assert(pg_synthesis_name(&synthesis, root, name, checked_input(inputs[i])) == scopes[i]);
			struct pg_synthesis_input named = pg_synthesis_named_input(&synthesis, scopes[i], name);
			assert(named.checked == inputs[i] && !named.pending);
			pg_synthesis_advance(&synthesis, 0);
		}
	}
	assert(scopes[3] != scopes[4]);
	assert(synthesis.jobs.count == jobs && !synthesis.steps && !synthesis.ready);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	assert(typing->occurrences.count == occurrences && !work.jobs.count);
	for (size_t i = 0; i < 5; ++i) {
		struct pg_synthesis_job *reference = request(&synthesis, scopes[i], "main:=f;");
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps && !pg_synthesis_result(reference));
		assert(complete(&synthesis, reference, PG_SYNTHESIS_DONE) == inputs[i]);
	}
	struct pg_synthesis_job *pending = request(&synthesis, root, "p:=@;");
	const struct pg_source_scope *reserved = pg_synthesis_name(&synthesis, root, name, pending_input(pending));
	assert(reserved && !reserved->value.checked && reserved->value.pending == pg_synthesis_pending(pending));
	assert(complete(&synthesis, pending, PG_SYNTHESIS_DONE) == type);
	assert(pg_synthesis_name(&synthesis, root, name, pending_input(pending)) == reserved);
	assert(reserved != scopes[0]);
	struct pg_synthesis_job *foreign = request(&other, pg_synthesis_root(&other), "p:=@;");
	struct pg_typing foreign_typing;
	assert(!pg_typing_init(&foreign_typing, typing->graph));
	const struct pg_evidence *foreign_type = pg_prove_universe(&foreign_typing,
		pg_prove_empty_context(&foreign_typing), 0);
	jobs = synthesis.jobs.count;
	size_t count = synthesis.scopes.count;
	assert(!pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){type, pg_synthesis_pending(pending)}));
	assert(!pg_synthesis_name(&synthesis, root, name, checked_input(empty)));
	assert(!pg_synthesis_name(&synthesis, root, name, checked_input(foreign_type)));
	assert(!pg_synthesis_name(&synthesis, root, name, pending_input(foreign)));
	assert(!pg_synthesis_name(&synthesis, pg_synthesis_root(&other), name, checked_input(type)));
	assert(synthesis.jobs.count == jobs && synthesis.scopes.count == count);
	pg_typing_destroy(&foreign_typing);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("direct names: allocation-free checked leaves, typed keys, stable pending identity and ownership guards passed");
}

static void source_body_kinds(struct pg_typing *typing)
{
	const char *sources[] = {"v := @;", "v := \\x : @ => x;",
		"v := &(\\x : @ => x);", "v := { x := @; x; };",
		"v := #1;", "v := #\"body\";", "v := { x := @; missing; }.x;"};
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		struct pg_synthesis_job *producer = request(&synthesis, pg_synthesis_root(&synthesis), sources[i]);
		const struct pg_evidence *empty = pg_prove_empty_context(typing);
		size_t jobs = synthesis.jobs.count;
		struct pg_synthesis_job *body_job = pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, checked_input(empty)).pending);
		assert(synthesis.jobs.count == jobs + 1);
		struct pg_synthesis_input context = checked_input(empty);
		assert(body_job && pg_synthesis_work_role(body_job)->size == sizeof(struct pg_synthesis_input));
		assert(pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, context).pending) == body_job);
		assert(!pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, (struct pg_synthesis_input){empty, pg_synthesis_pending(producer)}).pending));
		assert(pg_synthesis_body_input(body_job).pending == pg_synthesis_pending(producer) && !pg_synthesis_body_input(body_job).checked);
		assert(!pg_synthesis_body_input(producer).checked && !pg_synthesis_body_input(producer).pending);
		struct pg_synthesis_projection projection = pg_synthesis_work_project(body_job);
		assert(!projection.rule && projection.preparing && projection.value_kind == 0);
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps && !pg_synthesis_result(body_job));
		const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, pg_synthesis_root(&synthesis),
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "selected", .length = 8}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)});
		struct pg_synthesis_job *pending = request(&synthesis, scope, "f := \\unused : @ => selected;");
		const struct pg_evidence *before = complete(&synthesis, pending, PG_SYNTHESIS_DONE);
		const struct pg_evidence *proof = pg_synthesis_result(producer);
		assert(proof);
		const struct pg_evidence *after = complete(&synthesis,
			request(&synthesis, scope, "f := \\unused : @ => selected;"), PG_SYNTHESIS_DONE);
		same_judgement(before, after);
		const struct pg_term *body = pg_evidence_subject(proof)->core;
		if (pg_evidence_judgement(proof) != PG_JUDGEMENT_COMPUTATION)
			body = pg_application(typing->graph, pg_reference(typing->graph, &pg_return_operation), body);
		const struct pg_term *lambda = pg_evidence_subject(after)->core;
		assert(lambda->kind == PG_LAMBDA && pg_alpha_equal(lambda->as.lambda.body, body) == 1);
		const struct pg_evidence *adapted = complete(&synthesis, body_job, PG_SYNTHESIS_DONE);
		assert(!body_job->result && pg_synthesis_input_result(forwarded_output(body_job)) == adapted);
		assert(pg_evidence_judgement(adapted) == PG_JUDGEMENT_COMPUTATION);
		assert(pg_evidence_subject(adapted)->core == body);
		assert(pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, context).pending) == body_job);
		projection = pg_synthesis_work_project(body_job);
		assert(projection.rule && !projection.preparing && pg_synthesis_result(projection.rule) == adapted);
		struct pg_synthesis_job *pending_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL);
		struct pg_synthesis_job *pending_body = pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, pending_input(pending_context)).pending);
		assert(complete(&synthesis, pending_body, PG_SYNTHESIS_DONE) == adapted);
		assert(pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, pending_input(pending_context)).pending) == pending_body);
		const struct pg_evidence *extended = pg_prove_context_extension(typing, empty,
			pg_binder(typing->graph), pg_prove_universe(typing, empty, 0));
		complete(&synthesis, pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, checked_input(extended)).pending), PG_SYNTHESIS_REJECTED);
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("source body kinds: pending and accepted types, values, raw functions and blocks agree");
}

static void source_preparation_subscription(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
	struct pg_synthesis_job *producer = request(&synthesis, scope, "v := (\\x : @ => x) (@{unit:*;});");
	struct pg_synthesis_structure structure = pg_synthesis_term_structure(&synthesis, producer);
	/* The producer starts preparation; its consumer runs before the newly
	 * enqueued children. Wait on the producer, not its moving prerequisite. */
	pg_synthesis_advance(&synthesis, 2);
	assert(pg_synthesis_status(producer) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_dependency(structure.pending) == producer);
	complete_structure(&synthesis, structure, PG_SYNTHESIS_DONE);
	const struct pg_term *core = pg_synthesis_type_structure_result(structure);
	const struct pg_evidence *proof = complete(&synthesis, producer, PG_SYNTHESIS_DONE);
	assert(pg_alpha_equal(core, pg_evidence_subject(proof)->core) == 1);
	while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps && !pg_synthesis_dependency(structure.pending));
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void sequence_structure_choice(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const char *continuations[] = {"v := \\T : @ => \\x : @ => x;", "v := \\T : @ => \\x : T => x;",
		"v := \\f : (Unit -> Unit) => f;"};
	for (size_t i = 0; i < 3; ++i) {
		const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
		if (i == 2) scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Unit", .length = 4},
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(request(&synthesis, scope, "v := @{unit:*;};"))});
		struct pg_synthesis_job *input = request(&synthesis, scope, i == 2
			? "v := (\\z : Unit => &(\\x : Unit => x)) Unit.unit;" : "v := (\\x : @ => x) (@{unit:*;});");
		struct pg_synthesis_job *continuation = request(&synthesis, scope, continuations[i]);
		struct pg_synthesis_input context = checked_input(pg_prove_empty_context(typing));
		struct pg_synthesis_job *sequence = pg_synthesis_sequence(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(input)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(continuation)});
		assert(sequence && pg_synthesis_work_role(sequence)->size < pg_synthesis_work_role(input)->size);
		assert(pg_synthesis_sequence(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(input)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(continuation)}) == sequence);
		struct pg_synthesis_projection projection = pg_synthesis_work_project(sequence);
		assert(!projection.rule && projection.preparing && projection.value_kind == 0);
		struct pg_synthesis_structure term = pg_synthesis_term_structure(&synthesis, sequence);
		struct pg_synthesis_structure type = pg_synthesis_classifier_structure(&synthesis, sequence);
		complete_structure(&synthesis, term, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, type, PG_SYNTHESIS_DONE);
		const struct pg_evidence *proof = complete(&synthesis, sequence, PG_SYNTHESIS_DONE);
		assert(pg_evidence_rule(proof) == (i == 1 ? PG_APP_ELIM : PG_FOLD_ELIM));
		assert(pg_alpha_equal(pg_synthesis_type_structure_result(term), pg_evidence_subject(proof)->core) == 1);
		assert(pg_alpha_equal(pg_synthesis_type_structure_result(type), pg_evidence_classifier(proof)) == 1);
		while (synthesis.ready) pg_synthesis_advance(&synthesis, 64);
		size_t jobs = synthesis.jobs.count;
		uint64_t steps = synthesis.steps;
		assert(pg_synthesis_sequence(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(input)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(continuation)}) == sequence);
		pg_synthesis_advance(&synthesis, 64);
		assert(synthesis.jobs.count == jobs && synthesis.steps == steps);
		projection = pg_synthesis_work_project(sequence);
		assert(projection.rule && !projection.preparing && pg_synthesis_result(projection.rule) == proof);
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

struct effect_copy {
	const struct pg_effect_inference *source;
	struct pg_effect_inference *destination;
	size_t equations, edges;
};

static int copy_effect_equation(void *context, const struct pg_effect_equation *equation, const struct pg_effect_row *seed)
{
	struct effect_copy *copy = context;
	++copy->equations;
	return !pg_effect_equation_at(copy->destination, pg_effect_equation_parameter(copy->source, equation), seed);
}

static int copy_effect_edge(void *context, const struct pg_effect_equation *source,
	const struct pg_effect_row *mask, const struct pg_effect_equation *target)
{
	struct effect_copy *copy = context;
	++copy->edges;
	return pg_effect_dependency(copy->destination,
		pg_effect_equation_at(copy->destination, pg_effect_equation_parameter(copy->source, source), pg_effect_equation_seed(copy->source, source)),
		mask, pg_effect_equation_at(copy->destination, pg_effect_equation_parameter(copy->source, target), pg_effect_equation_seed(copy->source, target)));
}

static void effect_definition_restore(struct pg_graph *graph, const struct pg_effect_row *empty, const struct pg_effect_row *seed)
{
	struct pg_effect_inference source, restored;
	assert(!pg_effect_inference_init(&source, graph) && !pg_effect_inference_init(&restored, graph));
	struct pg_effect_equation *a = pg_effect_equation(&source, seed), *b = pg_effect_equation(&source, empty);
	const struct pg_object *pa = pg_effect_equation_parameter(&source, a), *pb = pg_effect_equation_parameter(&source, b);
	assert(!pg_effect_dependency(&source, a, empty, b));
	assert(!pg_effect_dependency(&source, b, empty, a));
	assert(!pg_effect_contribution(&source, pg_effect_reference(graph, seed), seed, b));
	pg_effect_inference_seal(&source);
	assert(!pg_effect_inference_advance(&source, 1));
	assert(!pg_effect_inference_result(&source, b) && pg_effect_equation_seed(&source, b) == empty);
	struct effect_copy copy = {&source, &restored, 0, 0};
	assert(!pg_effect_inference_visit(&source, &copy, copy_effect_equation, copy_effect_edge));
	assert(copy.equations == 3 && copy.edges == 3);
	struct pg_effect_equation *ra = pg_effect_equation_at(&restored, pa, seed), *rb = pg_effect_equation_at(&restored, pb, empty);
	assert(ra && rb && pg_effect_equation_seed(&restored, rb) == empty);
	assert(!pg_effect_equation_at(&restored, pb, seed));
	assert(!pg_effect_equation_seed(&restored, b));
	pg_effect_inference_destroy(&source);
	assert(!pg_effect_inference_result(&restored, rb));
	pg_effect_inference_seal(&restored);
	assert(pg_effect_equation_at(&restored, pa, seed) == ra);
	assert(!pg_effect_equation_at(&restored, pg_binder(graph), empty));
	unsigned steps = 0;
	while (!pg_effect_inference_advance(&restored, 1)) assert(++steps < 20);
	assert(pg_effect_inference_result(&restored, ra) == seed && pg_effect_inference_result(&restored, rb) == seed);
	assert(pg_effect_equation_seed(&restored, rb) == empty);
	pg_effect_inference_destroy(&restored);
}

static struct pg_derivation_input *stored_rule(struct pg_graph *graph, enum pg_evidence_rule rule,
	size_t count, const struct pg_derivation_input *const *premises)
{
	struct pg_derivation_input *input = pg_alloc(graph, sizeof(*input) + count * sizeof(*premises));
	assert(input);
	input->rule = rule;
	input->count = count;
	for (size_t i = 0; i < count; ++i) input->premises[i] = premises[i];
	return input;
}

static void stored_effect_derivation(struct pg_typing *typing,
	const struct pg_effect_row *empty, const struct pg_effect_row *seed, uint64_t budget)
{
	struct pg_graph *graph = typing->graph;
	struct pg_effect_inference source, restored;
	assert(!pg_effect_inference_init(&source, graph) && !pg_effect_inference_init(&restored, graph));
	struct pg_effect_equation *target = pg_effect_equation(&source, empty);
	const struct pg_object *parameter = pg_effect_equation_parameter(&source, target), *binder = pg_binder(graph);
	assert(!pg_effect_dependency(&source, pg_effect_equation(&source, seed), empty, target));
	size_t equations, count;
	const struct pg_term *const *roots;
	assert(!pg_effect_inference_pack(&source, graph, &equations, &count, &roots));
	assert(!pg_effect_inference_unpack(&restored, equations, count, roots));
	pg_effect_inference_destroy(&source);
	struct pg_derivation_input *context = stored_rule(graph, PG_CONTEXT_EMPTY, 0, NULL);
	struct pg_derivation_input *u = stored_rule(graph, PG_UNIVERSE_FORM, 1, (const struct pg_derivation_input *[]){context});
	struct pg_derivation_input *f = stored_rule(graph, PG_RETURN_TYPE_FORM, 1, (const struct pg_derivation_input *[]){u});
	f->effect_parameter = parameter;
	struct pg_derivation_input *thunk = stored_rule(graph, PG_THUNK_TYPE_FORM, 1, (const struct pg_derivation_input *[]){f});
	struct pg_derivation_input *extended = stored_rule(graph, PG_CONTEXT_EXTEND, 2, (const struct pg_derivation_input *[]){context, thunk});
	extended->parameters.binder = binder;
	struct pg_derivation_input *inner_u = stored_rule(graph, PG_UNIVERSE_FORM, 1, (const struct pg_derivation_input *[]){extended});
	struct pg_derivation_input *inner_f = stored_rule(graph, PG_RETURN_TYPE_FORM, 1, (const struct pg_derivation_input *[]){inner_u});
	inner_f->effect_parameter = parameter;
	struct pg_derivation_input *pi = stored_rule(graph, PG_PI_FORM, 2, (const struct pg_derivation_input *[]){extended, inner_f});
	struct pg_derivation_input *variable = stored_rule(graph, PG_VARIABLE, 1, (const struct pg_derivation_input *[]){extended});
	variable->parameters.binder = binder;
	struct pg_whnf_work normalization;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&normalization, graph));
	assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
	size_t proofs = typing->proofs.count;
	struct pg_synthesis_job *job = pg_synthesis_derivation_inference(&synthesis, pi, &restored);
	assert(job == pg_synthesis_derivation_inference(&synthesis, pi, &restored));
	assert(synthesis.jobs.count == 8);
	assert(pg_synthesis_work_role(job)->size <= sizeof(size_t) + sizeof(void *));
	assert(pg_synthesis_plain_derivation(job) && !pg_synthesis_work_project(job).preparing);
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && typing->proofs.count == proofs);
	struct pg_synthesis_structure structure = pg_synthesis_type_structure(&synthesis, job);
	struct pg_synthesis_structure variable_type = pg_synthesis_classifier_structure(&synthesis,
		pg_synthesis_derivation_inference(&synthesis, variable, &restored));
	struct pg_synthesis_job *missing = pg_synthesis_derivation(&synthesis, f);
	struct pg_derivation_input *conflict = stored_rule(graph, PG_RETURN_TYPE_FORM, 1, (const struct pg_derivation_input *[]){u});
	conflict->effect_parameter = parameter;
	conflict->parameters.effects = empty;
	struct pg_synthesis_job *conflicting = pg_synthesis_derivation_inference(&synthesis, conflict, &restored);
	assert(!missing && !conflicting);
	assert(typing->proofs.count == proofs);
	unsigned steps = 0;
	while (synthesis.ready) { assert(++steps < 2000); pg_synthesis_advance(&synthesis, budget); }
	const struct pg_term *pending = pg_effect_type_spine(typing->graph, pg_reference(graph, parameter), pg_universe(typing->graph, 0));
	assert(pg_synthesis_type_structure_result(structure) == pg_pi(graph, pg_thunk_type(typing->graph, pending), binder, pending));
	assert(pg_synthesis_type_structure_result(variable_type) == pg_thunk_type(typing->graph, pending));
	assert(!pg_synthesis_result(job) && !synthesis.ready);
	assert(!pg_synthesis_work_project(job).preparing);
	size_t jobs = synthesis.jobs.count;
	struct pg_synthesis_job *direct_context = pg_synthesis_rule_inputs(&synthesis, context, NULL, NULL, NULL);
	struct pg_synthesis_job *direct_u = pg_synthesis_rule_inputs(&synthesis, u, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(direct_context)}, NULL, NULL);
	struct pg_derivation_input header = *f;
	header.effect_parameter = NULL;
	struct pg_synthesis_job *direct_f = pg_synthesis_rule_inputs(&synthesis, &header, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(direct_u)}, &restored,
		pg_effect_equation_find(&restored, parameter));
	assert(direct_f && synthesis.jobs.count == jobs && !pg_synthesis_result(direct_f));
	pg_effect_inference_seal(&restored);
	while (synthesis.ready) { assert(++steps < 2000); pg_synthesis_advance(&synthesis, budget); }
	assert(pg_synthesis_status(job) == PG_SYNTHESIS_DONE);
	const struct pg_term *closed = pg_effect_type(typing->graph, seed, pg_universe(typing->graph, 0));
	assert(pg_evidence_subject(pg_synthesis_result(job))->core == pg_pi(graph, pg_thunk_type(typing->graph, closed), binder, closed));
	assert(pg_synthesis_type_structure_result(structure) == pg_pi(graph, pg_thunk_type(typing->graph, pending), binder, pending));
	/* A deep stored DAG uses ordinary checking dependencies, no preparation
	 * Jobs, repeated ancestor polling or recursive C calls. */
	const struct pg_derivation_input *deep = u;
	for (unsigned i = 0; i < 2048; ++i)
		deep = stored_rule(graph, PG_CONTEXT_PROJECTION, 2, (const struct pg_derivation_input *[]){context, deep});
	uint64_t before = synthesis.steps;
	struct pg_synthesis_job *deep_job = pg_synthesis_derivation_inference(&synthesis, deep, &restored);
	while (synthesis.ready) {
		assert(synthesis.steps - before < 24 * 2048);
		pg_synthesis_advance(&synthesis, budget);
	}
	assert(pg_synthesis_status(deep_job) == PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(pg_synthesis_result(deep_job))->core == pg_universe(typing->graph, 0));
	/* Shared Core conclusions must not replace distinct typed input graphs. */
	struct pg_derivation_input *projected_u = stored_rule(graph, PG_CONTEXT_PROJECTION, 2,
		(const struct pg_derivation_input *[]){extended, u});
	struct pg_synthesis_job *local_u = pg_synthesis_derivation_inference(&synthesis, inner_u, &restored);
	struct pg_synthesis_job *weakened_u = pg_synthesis_derivation_inference(&synthesis, projected_u, &restored);
	struct pg_derivation_input returned = {.rule = PG_RETURN_TYPE_FORM,
		.count = 1, .parameters.effects = empty};
	struct pg_synthesis_job *direct = pg_synthesis_rule_inputs(&synthesis, &returned, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(local_u)}, NULL, NULL);
	size_t headers = synthesis.rule_inputs.count;
	struct pg_synthesis_job *projected = pg_synthesis_rule_inputs(&synthesis, &returned, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(weakened_u)}, NULL, NULL);
	assert(direct && projected && direct != projected);
	assert(synthesis.rule_inputs.count == headers);
	const struct pg_evidence *direct_proof = complete(&synthesis, direct, PG_SYNTHESIS_DONE);
	const struct pg_evidence *projected_proof = complete(&synthesis, projected, PG_SYNTHESIS_DONE);
	same_judgement(direct_proof, projected_proof);
	assert(direct_proof != projected_proof);
	assert(pg_evidence_subject(direct_proof)->operands[0] == pg_evidence_subject(pg_synthesis_result(local_u)));
	assert(pg_evidence_subject(projected_proof)->operands[0] == pg_evidence_subject(pg_synthesis_result(weakened_u)));
	/* Completed exports preserve distinct typed input graphs without equations. */
	struct pg_effect_inference exported_effects;
	assert(!pg_effect_inference_init(&exported_effects, graph));
	const void *export_keys[] = {direct_proof, projected_proof, NULL};
	assert(!pg_synthesis_export_rules(&synthesis, 2, (struct pg_synthesis_input[]){
		{.pending = pg_synthesis_pending(direct)},
		{.pending = pg_synthesis_pending(projected)}
		}, graph,
		&exported_effects, 1, export_keys, inspect_root_keys));
	assert(!exported_effects.row_sources.count);
	/* These unchecked fixtures still depend on their original equation owner. */
	const struct pg_derivation_input *exported[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_derivation_input *operand = i ? projected_u : inner_u;
		struct pg_derivation_input *input = stored_rule(graph, PG_RETURN_TYPE_FORM, 1, &operand);
		input->parameters.effects = empty;
		exported[i] = input;
	}
	for (size_t i = 0; i < 2; ++i) {
		struct pg_synthesis_job *restored_job = pg_synthesis_derivation_inference(&synthesis,
			exported[i], &restored);
		assert(complete(&synthesis, restored_job, PG_SYNTHESIS_DONE)
			== (i ? projected_proof : direct_proof));
	}
	struct pg_synthesis_job *imported[2];
	assert(!pg_synthesis_import_rules(&synthesis, 2, exported, &restored, imported));
	for (size_t i = 0; i < 2; ++i)
		assert(complete(&synthesis, imported[i], PG_SYNTHESIS_DONE) == (i ? projected_proof : direct_proof));
	jobs = synthesis.jobs.count;
	assert(!pg_synthesis_import_rules(&synthesis, 2, exported, &restored, imported));
	assert(synthesis.jobs.count == jobs);
	pg_synthesis_destroy(&synthesis);
	pg_effect_inference_destroy(&exported_effects);
	pg_whnf_work_destroy(&normalization);
	pg_effect_inference_destroy(&restored);
}

static void effect_equations(struct pg_typing *typing)
{
	static const struct pg_object_class label_class = {"effect-equation-test"};
	static const struct pg_object labels[] = {
		{PG_SEMANTIC_OBJECT, &label_class}, {PG_SEMANTIC_OBJECT, &label_class},
		{PG_SEMANTIC_OBJECT, &label_class}};
	const struct pg_effect_row *rows[8];
	for (unsigned bits = 0; bits < 8; ++bits) {
		const struct pg_object *members[3];
		size_t count = 0;
		for (unsigned i = 0; i < 3; ++i) if (bits & (1u << i)) members[count++] = &labels[i];
		rows[bits] = pg_effect_row(typing->graph, count, members);
		assert(rows[bits]);
	}
	effect_definition_restore(typing->graph, rows[0], rows[1]);
	stored_effect_derivation(typing, rows[0], rows[1], 1);
	stored_effect_derivation(typing, rows[0], rows[1], 64);
	struct pg_whnf_work normalization;
	assert(!pg_whnf_work_init(&normalization, typing->graph));
	for (unsigned reverse = 0; reverse < 2; ++reverse)
	for (unsigned seed = 0; seed < 8; ++seed)
	for (unsigned mask = 0; mask < 8; ++mask) {
		struct pg_effect_inference work, foreign;
		struct pg_synthesis synthesis;
		assert(!pg_effect_inference_init(&work, typing->graph));
		assert(!pg_effect_inference_init(&foreign, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_effect_equation *a = pg_effect_equation(&work, rows[seed]);
		struct pg_effect_equation *b = pg_effect_equation(&work, rows[2]);
		struct pg_effect_equation *c = pg_effect_equation(&work, rows[0]);
		struct pg_effect_equation *other = pg_effect_equation(&foreign, rows[0]);
		assert(a && b && c && other);
		const struct pg_object *parameter = pg_effect_equation_parameter(&work, a);
		assert(parameter && parameter->kind == PG_BINDER);
		assert(parameter == pg_effect_equation_parameter(&work, a));
		assert(pg_effect_equation_at(&work, parameter, rows[seed]) == a);
		assert(!pg_effect_equation_at(&work, parameter, rows[seed ^ 1]));
		assert(!pg_effect_equation_at(&work, &labels[0], rows[0]));
		assert(parameter != pg_effect_equation_parameter(&work, b));
		assert(!pg_effect_equation_parameter(&work, other));
		const struct pg_term *row_term = pg_reference(typing->graph, parameter);
		const struct pg_term *value_type = pg_universe(typing->graph, 0);
		const struct pg_term *pending_type = pg_effect_type_spine(typing->graph, row_term, value_type);
		const struct pg_effect_row *closed_row;
		const struct pg_term *result_type;
		assert(!pg_effect_type_view(pending_type, &closed_row, &result_type));
		assert(!pg_effect_inference_result(&work, a));
		assert(pg_effect_dependency(&work, other, rows[0], a) == -1);
		assert(pg_effect_handler_dependencies(&work, c, a, rows[0], b, 1, &other) == -1);
		assert(pg_effect_contribution(&work, pg_reference(typing->graph,
			pg_effect_equation_parameter(&foreign, other)), rows[0], a) == -1);
		assert(pg_effect_contribution(&work, value_type, rows[0], a) == -1);
		assert(pg_effect_contribution(&work, row_term, rows[0], other) == -1);
		assert(work.dependencies.count == 0);
		struct pg_effect_equation *sources[] = {a, b, b, b};
		struct pg_effect_equation *targets[] = {b, a, b, c};
		const struct pg_effect_row *masks[] = {rows[mask], rows[0], rows[0], rows[1]};
		for (unsigned i = 0; i < 4; ++i) {
			unsigned edge = reverse ? 3 - i : i;
			const struct pg_term *source_row = pg_reference(typing->graph,
				pg_effect_equation_parameter(&work, sources[edge]));
			const struct pg_term *latent = pg_thunk_type(typing->graph,
				pg_effect_type_spine(typing->graph, source_row, value_type));
			const struct pg_term *computation_type, *observed_row, *observed_value;
			assert(pg_thunk_type_view(latent, &computation_type));
			assert(pg_effect_type_spine_view(computation_type, &observed_row, &observed_value));
			assert(observed_value == value_type);
			assert(!pg_effect_contribution(&work, observed_row, masks[edge], targets[edge]));
			assert(!pg_effect_dependency(&work, sources[edge], masks[edge], targets[edge]));
		}
		assert(work.dependencies.count == 4);
		/* A fully masked closed contribution adds no result labels. Its source
		 * and edge are still shared rather than recreated on repeated requests. */
		const struct pg_term *constant_row = pg_effect_reference(typing->graph, rows[7]);
		assert(!pg_effect_contribution(&work, constant_row, rows[7], c));
		size_t source_count = work.row_sources.count;
		assert(!pg_effect_contribution(&work, constant_row, rows[7], c));
		assert(work.row_sources.count == source_count && work.dependencies.count == 5);
		assert(pg_effect_inference_advance(&work, 100) == 0);
		assert(!pg_effect_inference_result(&work, a));
		const struct pg_effect_equation *selected[] = {a};
		struct pg_synthesis_job *materialized = pg_synthesis_effect_substitution(&synthesis, pending_type, &work, 1, selected);
		assert(materialized && !pg_synthesis_effect_substitution_result(materialized));
		size_t requests = synthesis.jobs.count;
		assert(materialized == pg_synthesis_effect_substitution(&synthesis, pending_type, &work, 1, selected));
		assert(synthesis.jobs.count == requests);
		selected[0] = other;
		assert(pg_synthesis_work_input(materialized, 2) == a);
		selected[0] = a;
		struct pg_synthesis_job *unchanged = pg_synthesis_effect_substitution(&synthesis, value_type, &work, 0, NULL);
		assert(unchanged && unchanged != materialized);
		const struct pg_effect_equation *foreign_selected[] = {other};
		assert(!pg_synthesis_effect_substitution(&synthesis, pending_type, &work, 1, foreign_selected));
		struct pg_derivation_input universe_input = {.rule = PG_UNIVERSE_FORM, .count = 1};
		struct pg_synthesis_input context_job = checked_input(pg_prove_empty_context(typing));
		struct pg_synthesis_job *universe_job = pg_synthesis_rule_inputs(&synthesis, &universe_input, &context_job, NULL, NULL);
		struct pg_derivation_input type_input = {.rule = PG_RETURN_TYPE_FORM, .count = 1};
		struct pg_synthesis_job *type_job = pg_synthesis_rule_inputs(&synthesis, &type_input, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe_job)}, &work, a);
		assert(type_job && !pg_synthesis_result(type_job));
		assert(type_job == pg_synthesis_rule_inputs(&synthesis, &type_input, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe_job)}, &work, a));
		struct pg_derivation_input copied_input = type_input;
		size_t headers = synthesis.rule_inputs.count;
		assert(type_job == pg_synthesis_rule_inputs(&synthesis, &copied_input, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe_job)}, &work, a));
		assert(type_job != pg_synthesis_rule_inputs(&synthesis, &copied_input, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe_job)}, &work, b));
		assert(synthesis.rule_inputs.count == headers);
		/* Caller-owned headers may be reused immediately; producer keys and
		 * eventual acceptance retain the fields captured at registration. */
		copied_input = universe_input;
		copied_input.parameters.level = 1;
		struct pg_synthesis_job *higher_universe = pg_synthesis_rule_inputs(&synthesis, &copied_input, &context_job, NULL, NULL);
		assert(higher_universe && higher_universe != universe_job);
		assert(synthesis.rule_inputs.count == headers + 1);
		copied_input.parameters.level = 2;
		const struct pg_derivation_input *retained_header = pg_synthesis_plain_derivation(higher_universe);
		assert(retained_header && retained_header->parameters.level == 1);
		assert(retained_header->rule == PG_UNIVERSE_FORM && retained_header->count == 1);
		assert(!pg_synthesis_rule_inputs(&synthesis, &type_input, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe_job)}, &work, other));
		assert(!pg_synthesis_rule_inputs(&synthesis, &universe_input, &context_job, &work, a));
		struct pg_derivation_input conflicting = {.rule = PG_RETURN_TYPE_FORM,
			.parameters.effects = rows[0], .count = 1};
		assert(!pg_synthesis_rule_inputs(&synthesis, &conflicting, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe_job)}, &work, a));
		pg_synthesis_advance(&synthesis, 100);
		assert(!synthesis.ready);
		assert(pg_synthesis_status(materialized) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(type_job));
		assert(!pg_synthesis_effect_substitution_result(materialized));
		assert(!synthesis.ready);
		requests = synthesis.jobs.count;
		assert(unchanged == pg_synthesis_effect_substitution(&synthesis, value_type, &work, 0, NULL));
		assert(synthesis.jobs.count == requests && !synthesis.ready);
		/* Graph construction can continue after all consumers have parked. */
		assert(!pg_effect_contribution(&work, constant_row, rows[7], a));
		pg_effect_inference_seal(&work);
		assert(!pg_effect_equation(&work, rows[0]));
		assert(pg_effect_dependency(&work, a, rows[0], c) == -1);
		assert(pg_effect_contribution(&work, row_term, rows[0], c) == -1);
		unsigned steps = 0;
		while (!pg_effect_inference_advance(&work, 0)) {
			assert(++steps < 100);
			assert(!pg_effect_inference_result(&work, a));
			pg_synthesis_advance(&synthesis, reverse ? 1 : 64);
		}
		assert(!work.waiters);
		assert(pg_effect_inference_result(&work, a) == rows[seed | 2]);
		assert(pg_effect_inference_result(&work, b) == rows[2 | (seed & ~mask)]);
		assert(pg_effect_inference_result(&work, c) == rows[(2 | (seed & ~mask)) & ~1u]);
		assert(!pg_effect_inference_result(&work, other));
		assert(pg_effect_inference_advance(&work, 0) == 1);
		const struct pg_evidence *type_proof = complete(&synthesis, type_job, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(complete(&synthesis, higher_universe, PG_SYNTHESIS_DONE))->core
			== pg_universe(typing->graph, 1));
		assert(pg_evidence_subject(type_proof)->core == pg_effect_type(typing->graph, rows[seed | 2], value_type));
		assert(!type_input.parameters.effects);
		struct pg_binding_value binding = {parameter,
			pg_effect_reference(typing->graph, pg_effect_inference_result(&work, a))};
		const struct pg_term *resolved_type = pg_term_substitute(typing->graph, pending_type, 1, &binding);
		assert(resolved_type == pg_effect_type(typing->graph, rows[seed | 2], value_type));
		assert(!complete(&synthesis, materialized, PG_SYNTHESIS_DONE));
		assert(pg_synthesis_effect_substitution_result(materialized) == resolved_type);
		assert(!complete(&synthesis, unchanged, PG_SYNTHESIS_DONE));
		assert(pg_synthesis_effect_substitution_result(unchanged) == value_type);
		assert(!pg_synthesis_effect_substitution_result(type_job));
		requests = synthesis.jobs.count;
		uint64_t steps_before = synthesis.steps;
		assert(materialized == pg_synthesis_effect_substitution(&synthesis, pending_type, &work, 1, selected));
		pg_synthesis_advance(&synthesis, 64);
		assert(synthesis.jobs.count == requests && synthesis.steps == steps_before);
		assert(!pg_effect_type_view(pending_type, &closed_row, &result_type));
		const struct pg_term *large_pending = pending_type;
		for (size_t i = 0; i < 64; ++i) large_pending = pg_application(typing->graph, value_type, large_pending);
		struct pg_synthesis_job *cancelled = pg_synthesis_effect_substitution(&synthesis, large_pending, &work, 1, selected);
		assert(cancelled);
		pg_synthesis_advance(&synthesis, reverse ? 1 : 4);
		assert(pg_synthesis_status(cancelled) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_effect_substitution_result(cancelled));
		pg_synthesis_destroy(&synthesis);
		pg_effect_inference_destroy(&foreign);
		pg_effect_inference_destroy(&work);
		assert(pg_synthesis_effect_substitution_result(materialized) == resolved_type);
		/* Core retains graph-owned parameters, never a freed equation pointer. */
		assert(pg_reference(typing->graph, parameter) == row_term);
		assert(parameter->kind == PG_BINDER);
		assert(pg_term_substitute(typing->graph, pending_type, 1, &binding) == resolved_type);
	}
	pg_whnf_work_destroy(&normalization);
	puts("effect equations: least closure, masks, cycles, shared edges, sealed results and split Solve passed");
}

static void accepted_context_structure(struct pg_typing *typing)
{
	struct pg_whnf_work normalization;
	struct pg_effect_inference effects;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&normalization, typing->graph));
	assert(!pg_effect_inference_init(&effects, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
	struct pg_synthesis_job *empty = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL);
	struct pg_synthesis_job *universe = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)});
	struct pg_synthesis_job *parent = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, pg_binder(typing->graph), 2, (struct pg_synthesis_input[]){
		{.pending = pg_synthesis_pending(empty)},
		{.pending = pg_synthesis_pending(universe)}
	});
	struct pg_synthesis_job *annotation = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
		{.pending = pg_synthesis_pending(parent)},
		{.pending = pg_synthesis_pending(universe)}
	});
	const struct pg_object *binder = pg_binder(typing->graph);
	struct pg_synthesis_job *context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, binder, 2, (struct pg_synthesis_input[]){
		{.pending = pg_synthesis_pending(parent)},
		{.pending = pg_synthesis_pending(annotation)}
	});
	complete(&synthesis, context, PG_SYNTHESIS_DONE);
	struct pg_synthesis_job *value_type = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)});
	struct pg_effect_equation *equation = pg_effect_equation(&effects, pg_effect_row(typing->graph, 0, NULL));
	struct pg_derivation_input formation = {.rule = PG_RETURN_TYPE_FORM, .count = 1};
	struct pg_synthesis_job *carrier = pg_synthesis_rule_inputs(&synthesis, &formation, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(value_type)}, &effects, equation);
	struct pg_synthesis_job *pi = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_FORM, NULL, 2, (struct pg_synthesis_input[]){
		{.pending = pg_synthesis_pending(context)},
		{.pending = pg_synthesis_pending(carrier)}
	});
	struct pg_synthesis_structure shape = pg_synthesis_type_structure(&synthesis, pi);
	complete_structure(&synthesis, shape, PG_SYNTHESIS_DONE);
	const struct pg_term *domain, *codomain;
	const struct pg_object *actual_binder;
	assert(pg_pi_view(pg_synthesis_type_structure_result(shape), &domain, &actual_binder, &codomain));
	assert(domain == pg_evidence_subject(pg_synthesis_result(annotation))->core && actual_binder == binder);
	assert(!pg_synthesis_result(pi));
	/* No replay of the accepted annotation was needed for declared-type lookup. */
	size_t requests = synthesis.jobs.count;
	struct pg_synthesis_structure unused = pg_synthesis_type_structure(&synthesis, annotation);
	assert(synthesis.jobs.count == requests && !unused.pending && unused.term == domain);
	complete_structure(&synthesis, unused, PG_SYNTHESIS_DONE);
	const struct pg_object *outer_binder = pg_evidence_context(pg_synthesis_result(parent))->binder;
	const struct pg_object *missing = pg_binder(typing->graph);
	struct pg_typing foreign;
	assert(!pg_typing_init(&foreign, typing->graph));
	const struct pg_evidence *foreign_context = pg_prove_context_extension(&foreign,
		pg_prove_empty_context(&foreign), binder,
		pg_prove_universe(&foreign, pg_prove_empty_context(&foreign), 0));
	assert(foreign_context);
	const struct pg_evidence *checked_context = pg_synthesis_result(context);
	size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
	size_t occurrences = typing->occurrences.count;
	uint64_t steps = synthesis.steps;
	for (size_t i = 0; i < 16; ++i) {
		struct pg_synthesis_structure direct = pg_synthesis_declared_type(&synthesis, checked_input(checked_context), binder);
		assert(direct.term == domain && !direct.pending);
		assert(structure_same(direct, pg_synthesis_declared_type(&synthesis, pending_input(context), binder)));
		direct = pg_synthesis_declared_type(&synthesis, checked_input(checked_context), outer_binder);
		assert(direct.term == pg_evidence_context(pg_synthesis_result(parent))->declared_type && !direct.pending);
		assert(!pg_synthesis_structure_valid(pg_synthesis_declared_type(&synthesis, checked_input(checked_context), missing)));
		assert(!pg_synthesis_structure_valid(pg_synthesis_declared_type(&synthesis, checked_input(pg_synthesis_result(annotation)), binder)));
		assert(!pg_synthesis_structure_valid(pg_synthesis_declared_type(&synthesis, checked_input(foreign_context), binder)));
		assert(!pg_synthesis_structure_valid(pg_synthesis_declared_type(&synthesis,
			(struct pg_synthesis_input){checked_context, pg_synthesis_pending(context)}, binder)));
	}
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.jobs.count == requests && synthesis.steps == steps);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	assert(typing->occurrences.count == occurrences);
	pg_typing_destroy(&foreign);
	struct pg_synthesis_job *tail = context;
	for (size_t i = 0; i < 128; ++i)
		tail = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, pg_binder(typing->graph), 2,
			(struct pg_synthesis_input[]){pending_input(tail), checked_input(pg_synthesis_result(universe))});
	requests = synthesis.jobs.count; steps = synthesis.steps;
	terms = typing->graph->terms.count; proofs = typing->proofs.count;
	struct pg_synthesis_structure deep = pg_synthesis_declared_type(&synthesis, pending_input(tail), binder);
	assert(deep.term == domain && !deep.pending);
	assert(!pg_synthesis_structure_valid(pg_synthesis_declared_type(&synthesis, pending_input(tail), missing)));
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.jobs.count == requests && synthesis.steps == steps);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	/* The borrowed shape does not accept these wrong-scope type inputs. */
	complete(&synthesis, tail, PG_SYNTHESIS_REJECTED);
	pg_effect_inference_seal(&effects);
	complete(&synthesis, pi, PG_SYNTHESIS_DONE);
	pg_synthesis_destroy(&synthesis);
	pg_effect_inference_destroy(&effects);
	pg_whnf_work_destroy(&normalization);
}

static void application_substitution_sharing(struct pg_typing *typing)
{
	for (unsigned prime = 0; prime < 2; ++prime) {
		struct pg_whnf_work normalization;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&normalization, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
		const struct pg_evidence *function = complete(&synthesis,
			request(&synthesis, root, "f := \\A:@ => \\x:A => x;"), PG_SYNTHESIS_DONE);
		const struct pg_evidence *type = complete(&synthesis,
			request(&synthesis, root, "D := @{ c:*; };"), PG_SYNTHESIS_DONE);
		const struct pg_evidence *argument = pg_prove_type_value(typing, type);
		assert(argument);
		const struct pg_term *domain, *codomain;
		const struct pg_object *binder;
		assert(pg_pi_view(pg_evidence_classifier(function), &domain, &binder, &codomain));
		struct pg_binding_value image = {binder, pg_evidence_subject(argument)->core};
		struct pg_substitution *substitution = pg_substitution_request(&typing->substitutions, codomain, 1, (struct pg_binding_inputs){.owner = &image});
		assert(substitution && pg_substitution_status(substitution) == PG_SUBSTITUTION_PENDING);
		if (prime) assert(pg_substitution_advance(substitution, 1) == PG_SUBSTITUTION_PENDING);
		struct pg_synthesis_input premises[] = {{.checked = function}, {.checked = argument}};
		struct pg_synthesis_job *application = pg_synthesis_plain_rule_inputs(&synthesis, PG_APP_ELIM, NULL, 2, premises);
		struct pg_synthesis_structure shape = pg_synthesis_classifier_structure(&synthesis, application);
		const struct pg_evidence *proof = complete(&synthesis, application, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, shape, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(shape) == pg_evidence_classifier(proof));
		assert(pg_substitution_result(substitution) == pg_evidence_classifier(proof));
		uint64_t steps = pg_substitution_steps(substitution);
		assert(pg_substitution_compute(&typing->substitutions, codomain, 1, (struct pg_binding_inputs){.owner = &image}) == pg_evidence_classifier(proof));
		assert(pg_substitution_steps(substitution) == steps);
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&normalization);
	}
	puts("application substitution: provisional shape and checked classifier share exact pending work and binders");
}

static void pending_pi_scan(struct pg_typing *typing)
{
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_effect_row *row = pg_effect_row(typing->graph, 0, NULL);
	const struct pg_evidence *large = pg_prove_universe(typing, empty, 0);
	for (size_t i = 0; i < 128; ++i)
		large = pg_prove_thunk_type(typing, pg_prove_computation_type(typing, PG_TOTALITY_TOTAL, row, large));
	assert(large);
	/* A checked Fold already decides the choice, even for a large carrier. */
	{
		struct pg_whnf_work normalization;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&normalization, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_object *x = pg_binder(typing->graph), *y = pg_binder(typing->graph);
		const struct pg_evidence *scope = pg_prove_context_extension(typing, empty, x, large);
		const struct pg_evidence *extended = pg_prove_context_extension(typing, scope, y,
			pg_prove_projection(typing, scope, large));
		const struct pg_evidence *body = pg_prove_return(typing, pg_prove_variable(typing, extended, y));
		const struct pg_evidence *function = pg_prove_lambda(typing,
			pg_prove_pi(typing, extended, pg_prove_classifier(typing, extended, body)), body);
		struct pg_synthesis_input context = checked_input(scope);
		struct pg_synthesis_input input = checked_input(pg_prove_return(typing, pg_prove_variable(typing, scope, x)));
		struct pg_synthesis_input continuation = checked_input(function);
		struct pg_synthesis_input normalized = pg_synthesis_normalize_classifier(&synthesis, context, input);
		struct pg_synthesis_job *fold = pg_synthesis_plain_rule_inputs(&synthesis, PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			normalized,
			continuation
		});
		assert(fold);
		const struct pg_evidence *expected = complete(&synthesis, fold, PG_SYNTHESIS_DONE);
		while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count, occurrences = typing->occurrences.count;
		struct pg_synthesis_job *sequence = pg_synthesis_sequence(&synthesis, context, input, continuation);
		pg_synthesis_advance(&synthesis, 1);
		assert(pg_synthesis_result(sequence) == expected);
		assert(synthesis.jobs.count == jobs + 1 && typing->proofs.count == proofs && typing->occurrences.count == occurrences);
		complete(&synthesis, pg_synthesis_sequence(&synthesis,
			(struct pg_synthesis_input){.checked = empty}, input, continuation), PG_SYNTHESIS_REJECTED);
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&normalization);
	}
	for (unsigned chunk = 0; chunk <= 64; chunk = chunk ? 64 * chunk : 1) {
		struct pg_whnf_work normalization;
		struct pg_effect_inference effects;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&normalization, typing->graph));
		assert(!pg_effect_inference_init(&effects, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_effect_equation *equation = pg_effect_equation(&effects, row);
		struct pg_synthesis_input root = checked_input(empty);
		struct pg_synthesis_job *universe = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &root);
		const struct pg_object *binder = pg_binder(typing->graph);
		struct pg_synthesis_job *context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, binder, 2, (struct pg_synthesis_input[]){
			root,
			{.pending = pg_synthesis_pending(universe)}
		});
		struct pg_synthesis_input large_job = checked_input(large);
		struct pg_derivation_input formation = {.rule = PG_RETURN_TYPE_FORM, .count = 1};
		struct pg_synthesis_job *carrier = pg_synthesis_rule_inputs(&synthesis, &formation, &large_job, &effects, equation);
		struct pg_synthesis_job *codomain = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(carrier)}
		});
		struct pg_synthesis_job *pi = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_FORM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(codomain)}
		});
		struct pg_synthesis_structure pi_shape = pg_synthesis_type_structure(&synthesis, pi);
		complete_structure(&synthesis, pi_shape, PG_SYNTHESIS_DONE);
		while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
		/* Provisional shapes do not accept the invalid raw Lambda body. */
		struct pg_synthesis_job *variable = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, binder, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)});
		struct pg_synthesis_job *lambda = pg_synthesis_plain_rule_inputs(&synthesis, PG_LAMBDA_INTRO, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(pi)},
			{.pending = pg_synthesis_pending(variable)}
		});
		struct pg_synthesis_job *application = pg_synthesis_plain_rule_inputs(&synthesis, PG_APP_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(lambda)},
			{.pending = pg_synthesis_pending(variable)}
		});
		struct pg_synthesis_job *constant = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_CONSTANT_CODOMAIN, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(pi)});
		struct pg_synthesis_job *returned = pg_synthesis_plain_rule_inputs(&synthesis, PG_RETURN_INTRO, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(variable)});
		struct pg_synthesis_job *fold = pg_synthesis_plain_rule_inputs(&synthesis, PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(returned)},
			{.pending = pg_synthesis_pending(lambda)}
		});
		struct pg_synthesis_job *sequence = pg_synthesis_sequence(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(lambda)});
		struct pg_synthesis_structure sequence_term = pg_synthesis_term_structure(&synthesis, sequence);
		const struct pg_evidence *signature = pg_prove_universe(typing, empty, 0);
		const struct pg_operation_declaration *operation = pg_operation_declaration(typing, signature, signature);
		struct pg_synthesis_input signature_job = checked_input(signature);
		struct pg_derivation_input requested = {.rule = PG_REQUEST_INTRO, .count = 4,
			.parameters.operation_label = pg_operation_label(operation)};
		struct pg_synthesis_job *request = pg_synthesis_rule_inputs(&synthesis, &requested, (struct pg_synthesis_input[]){
			signature_job,
			signature_job,
			{.pending = pg_synthesis_pending(variable)},
			{.pending = pg_synthesis_pending(lambda)}
		}, NULL, NULL);
		const struct pg_operation_declaration *other = pg_operation_declaration(typing, signature, signature);
		const struct pg_object *handler_labels[] = {pg_operation_label(other), pg_operation_label(operation)};
		struct pg_derivation_input handled = {.rule = PG_HANDLER_ELIM, .count = 9,
			.parameters.handler = pg_handler_signature(typing->graph, 2, handler_labels)};
		struct pg_synthesis_input handler_inputs[] = {
			pending_input(returned), pending_input(lambda), pending_input(carrier),
			signature_job, signature_job, pending_input(lambda),
			signature_job, signature_job, pending_input(lambda)};
		struct pg_synthesis_job *handler = pg_synthesis_rule_inputs(&synthesis, &handled, handler_inputs, NULL, NULL);
		struct pg_synthesis_structure handler_term = pg_synthesis_term_structure(&synthesis, handler);
		size_t handler_requests = synthesis.jobs.count;
		assert(structure_same(handler_term, pg_synthesis_term_structure(&synthesis, handler)));
		assert(synthesis.jobs.count == handler_requests);
		struct pg_synthesis_job *dependent = pg_synthesis_plain_rule_inputs(&synthesis, PG_TYPE_FROM_VALUE, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(variable)});
		dependent = pg_synthesis_rule_inputs(&synthesis, &formation, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(dependent)}, &effects, equation);
		struct pg_synthesis_job *dependent_pi = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_FORM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(dependent)}
		});
		struct pg_synthesis_job *dependent_lambda = pg_synthesis_plain_rule_inputs(&synthesis, PG_LAMBDA_INTRO, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(dependent_pi)},
			{.pending = pg_synthesis_pending(variable)}
		});
		struct pg_synthesis_job *blocked[] = {
			pg_synthesis_plain_rule_inputs(&synthesis, PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){{.pending = pg_synthesis_pending(returned)}, {.pending = pg_synthesis_pending(dependent_lambda)}}),
			pg_synthesis_rule_inputs(&synthesis, &requested, (struct pg_synthesis_input[]){
				signature_job,
				signature_job,
				{.pending = pg_synthesis_pending(variable)},
				{.pending = pg_synthesis_pending(dependent_lambda)}
			}, NULL, NULL)};
		struct pg_synthesis_structure blocked_shapes[] = {pg_synthesis_classifier_structure(&synthesis, blocked[0]),
			pg_synthesis_classifier_structure(&synthesis, blocked[1])};
		struct pg_synthesis_structure shapes[] = {pg_synthesis_classifier_structure(&synthesis, application),
			pg_synthesis_type_structure(&synthesis, constant), pg_synthesis_classifier_structure(&synthesis, fold),
			pg_synthesis_classifier_structure(&synthesis, request)};
		struct pg_synthesis_job *function_rules[] = {pi, constant, lambda, application,
			pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_DOMAIN, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(pi)}),
			pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_CODOMAIN, NULL, 2, (struct pg_synthesis_input[]){{.pending = pg_synthesis_pending(pi)}, {.pending = pg_synthesis_pending(variable)}})};
		struct pg_synthesis_structure function_shapes[6];
		for (size_t i = 0; i < 6; ++i) {
			function_shapes[i] = pg_synthesis_term_structure(&synthesis, function_rules[i]);
			assert(function_shapes[i].pending && pg_synthesis_work_role(function_shapes[i].pending)->size <= 7 * sizeof(void *) + sizeof(struct pg_comparison));
			assert(pg_synthesis_work_dependency(function_shapes[i].pending, 0).pending == pg_synthesis_pending(function_rules[i]));
			size_t requests = synthesis.jobs.count;
			assert(structure_same(pg_synthesis_term_structure(&synthesis, function_rules[i]), function_shapes[i]));
			if (i != 2 && i != 3) assert(structure_same(pg_synthesis_type_structure(&synthesis, function_rules[i]), function_shapes[i]));
			assert(synthesis.jobs.count == requests);
		}
		size_t lambda_requests = synthesis.jobs.count;
		struct pg_synthesis_structure lambda_shape = pg_synthesis_classifier_structure(&synthesis, lambda);
		assert(structure_same(lambda_shape, pi_shape));
		assert(synthesis.jobs.count == lambda_requests);
		uint64_t before = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == before && pg_synthesis_type_structure_result(lambda_shape) == pg_synthesis_type_structure_result(pi_shape));
		assert(!pg_synthesis_type_structure_result(handler_term) && !pg_synthesis_result(handler));
		pg_synthesis_advance(&synthesis, 256);
		for (size_t i = 0; i < 4; ++i) assert(pg_synthesis_structure_status(shapes[i]) == PG_SYNTHESIS_PENDING);
		assert(pg_synthesis_structure_status(sequence_term) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(pi) && !pg_synthesis_result(application));
		if (chunk) {
			for (size_t steps = 0; synthesis.ready; ++steps) {
				assert(steps < 10000);
				pg_synthesis_advance(&synthesis, chunk);
			}
			const struct pg_term *domain, *expected;
			const struct pg_object *actual_binder;
			assert(pg_pi_view(pg_synthesis_type_structure_result(pi_shape), &domain, &actual_binder, &expected));
			for (size_t i = 0; i < 2; ++i) assert(pg_synthesis_type_structure_result(shapes[i]) == expected);
			for (size_t i = 0; i < 6; ++i) {
				assert(pg_synthesis_structure_status(function_shapes[i]) == PG_SYNTHESIS_DONE);
				assert(!pg_synthesis_result(function_shapes[i].pending));
			}
			assert(pg_synthesis_type_structure_result(lambda_shape) == pg_synthesis_type_structure_result(pi_shape));
			assert(pg_synthesis_type_structure_result(function_shapes[4]) == domain);
			assert(pg_synthesis_type_structure_result(function_shapes[5]) == expected);
			/* A source view borrows published Core from both rule and source owners. */
			static const struct pg_synthesis_work_class prepared = {
				.pending = PG_PENDING_SYNTHESIS, .advance = owner_test_step,
				.project = prepared_rule};
			struct pg_synthesis_job *producers[] = {application, sequence};
			struct pg_synthesis_structure snapshots[] = {function_shapes[3], sequence_term};
			for (size_t i = 0; i < 2; ++i) {
				struct pg_synthesis_job *source = pg_synthesis_work_request(&synthesis,
					&prepared, 1, (const void *[]){producers[i]});
				assert(source && !pg_synthesis_result(source) && !pg_synthesis_result(producers[i]));
				size_t source_jobs = synthesis.jobs.count, source_proofs = typing->proofs.count;
				uint64_t source_steps = synthesis.steps;
				struct pg_synthesis_structure published = pg_synthesis_term_structure(&synthesis, source);
				assert(published.term && !published.pending);
				assert(published.term == pg_synthesis_type_structure_result(snapshots[i]));
				assert(synthesis.jobs.count == source_jobs && typing->proofs.count == source_proofs && synthesis.steps == source_steps);
				complete(&synthesis, source, PG_SYNTHESIS_DONE);
			}
			size_t requests = synthesis.jobs.count;
			before = synthesis.steps;
			assert(structure_same(pg_synthesis_classifier_structure(&synthesis, lambda), lambda_shape));
			assert(structure_same(pg_synthesis_classifier_structure(&synthesis, application), shapes[0]));
			pg_synthesis_advance(&synthesis, 1000);
			assert(synthesis.steps == before && synthesis.jobs.count == requests);
			const struct pg_term *parameter = pg_reference(typing->graph, pg_effect_equation_parameter(&effects, equation));
			for (size_t i = 2; i < 4; ++i) {
				const struct pg_effect_row *seed = i == 2 ? row : pg_effect_row(typing->graph, 1,
					&requested.parameters.operation_label);
				const struct pg_term *joined = pg_effect_join_term(typing->graph,
					pg_effect_reference(typing->graph, seed), parameter);
				assert(pg_synthesis_type_structure_result(shapes[i]) == pg_effect_type_spine(typing->graph,
					joined, pg_evidence_subject(large)->core));
			}
			assert(!pg_synthesis_result(pi) && !pg_synthesis_result(application));
			assert(pg_synthesis_structure_status(sequence_term) == PG_SYNTHESIS_DONE);
			assert(pg_synthesis_structure_status(handler_term) == PG_SYNTHESIS_DONE);
			assert(!pg_synthesis_result(handler) && !pg_synthesis_result(handler_term.pending));
			const struct pg_operation_clause raw_clauses[] = {
				{handler_labels[0], pg_synthesis_type_structure_result(function_shapes[2])},
				{handler_labels[1], pg_synthesis_type_structure_result(function_shapes[2])}};
			const struct pg_term *expected_handler = pg_computation_fold(typing->graph,
				pg_synthesis_type_structure_result(pg_synthesis_term_structure(&synthesis, returned)),
				pg_synthesis_type_structure_result(function_shapes[2]), 2, raw_clauses);
			assert(expected_handler == pg_synthesis_type_structure_result(handler_term));
			assert(synthesis.jobs.count == requests && synthesis.steps == before);
			assert(!pg_synthesis_result(sequence));
			for (size_t i = 0; i < 2; ++i) {
				assert(pg_synthesis_structure_status(blocked_shapes[i]) == PG_SYNTHESIS_PENDING);
				assert(!pg_synthesis_type_structure_result(blocked_shapes[i]));
			}
			pg_effect_inference_seal(&effects);
			complete(&synthesis, constant, PG_SYNTHESIS_DONE);
			complete(&synthesis, application, PG_SYNTHESIS_REJECTED);
			complete(&synthesis, fold, PG_SYNTHESIS_REJECTED);
			complete(&synthesis, request, PG_SYNTHESIS_REJECTED);
			complete(&synthesis, handler, PG_SYNTHESIS_REJECTED);
			complete(&synthesis, sequence, PG_SYNTHESIS_REJECTED);
			for (size_t i = 0; i < 2; ++i) complete_structure(&synthesis, blocked_shapes[i], PG_SYNTHESIS_REJECTED);
		}
		pg_synthesis_destroy(&synthesis);
		pg_effect_inference_destroy(&effects);
		pg_whnf_work_destroy(&normalization);
	}
	puts("pending Pi: dependency scans yield, cancel and preserve provisional versus accepted structure");
}

static void pending_effect_contexts(struct pg_typing *typing)
{
	static const struct pg_object_class label_class = {"pending-context-effect"};
	static const struct pg_object label = {PG_SEMANTIC_OBJECT, &label_class};
	static const struct pg_object other_label = {PG_SEMANTIC_OBJECT, &label_class};
	const struct pg_object *labels[] = {&label};
	const struct pg_effect_row *row = pg_effect_row(typing->graph, 1, labels);
	for (unsigned chunk = 1; chunk <= 64; chunk *= 64) {
		struct pg_whnf_work normalization;
		struct pg_effect_inference effects;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&normalization, typing->graph));
		assert(!pg_effect_inference_init(&effects, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_effect_equation *equation = pg_effect_equation(&effects, row);
		const struct pg_effect_row *no_effects = pg_effect_row(typing->graph, 0, NULL);
		struct pg_effect_equation *tail = equation;
		for (size_t i = 0; i < 64; ++i) {
			struct pg_effect_equation *next = pg_effect_equation(&effects, no_effects);
			assert(!pg_effect_dependency(&effects, tail, no_effects, next));
			tail = next;
		}
		const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
		size_t proofs = typing->proofs.count;
		struct pg_synthesis_job *empty = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL);
		struct pg_synthesis_job *universe = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)});
		struct pg_derivation_input formation = {.rule = PG_RETURN_TYPE_FORM, .count = 1};
		struct pg_synthesis_job *carrier = pg_synthesis_rule_inputs(&synthesis, &formation, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe)}, &effects, equation);
		struct pg_synthesis_job *thunk = pg_synthesis_plain_rule_inputs(&synthesis, PG_THUNK_TYPE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier)});
		const struct pg_object *k = pg_binder(typing->graph);
		struct pg_synthesis_job *context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, k, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(empty)},
			{.pending = pg_synthesis_pending(thunk)}
		});
		struct pg_synthesis_job *variable = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, k, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)});
		struct pg_synthesis_structure declaration_shape = pg_synthesis_declared_type(&synthesis, pending_input(context), k);
		size_t variable_queries = synthesis.jobs.count;
		struct pg_synthesis_structure variable_shape = pg_synthesis_classifier_structure(&synthesis, variable);
		assert(structure_same(variable_shape, declaration_shape) && !variable_shape.term);
		assert(structure_same(variable_shape, pg_synthesis_classifier_structure(&synthesis, variable)));
		assert(synthesis.jobs.count == variable_queries && typing->proofs.count == proofs);
		struct pg_synthesis_job *body = pg_synthesis_plain_rule_inputs(&synthesis, PG_FORCE_ELIM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(variable)});
		struct pg_synthesis_job *codomain = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(carrier)}
		});
		struct pg_synthesis_job *pi = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_FORM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(codomain)}
		});
		struct pg_synthesis_job *lambda = pg_synthesis_plain_rule_inputs(&synthesis, PG_LAMBDA_INTRO, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(pi)},
			{.pending = pg_synthesis_pending(body)}
		});
		struct pg_synthesis_structure structure = pg_synthesis_type_structure(&synthesis, pi);
		assert(pg_synthesis_structure_valid(structure) && structure_same(structure, pg_synthesis_type_structure(&synthesis, pi)));
		/* A type is also a Term: both views share the same pending construction,
		 * not merely two equal hash-interned results. */
		struct pg_synthesis_job *formations[] = {universe, carrier, thunk, pi};
		for (size_t i = 0; i < 4; ++i) {
			struct pg_synthesis_structure shape = chunk == 1
				? pg_synthesis_type_structure(&synthesis, formations[i])
				: pg_synthesis_term_structure(&synthesis, formations[i]);
			size_t requests = synthesis.jobs.count;
			assert(structure_same(pg_synthesis_type_structure(&synthesis, formations[i]), shape));
			assert(structure_same(pg_synthesis_term_structure(&synthesis, formations[i]), shape));
			assert(synthesis.jobs.count == requests);
		}
		struct pg_token name = {.kind=PG_TOKEN_IDENT, .text="k", .length=1};
		const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis, root, name, k, pending_input(context));
		assert(scope && scope == pg_synthesis_bind(&synthesis, root, name, k, pending_input(context)));
		struct pg_synthesis_job *source_variable = request(&synthesis, scope, "v := k;");
		const char *source = "v := \\x : @ => k;";
		struct pg_parser parser;
		struct pg_definition definition;
		pg_parser_init(&parser, typing->graph, source, strlen(source));
		assert(pg_parser_next(&parser, &definition) == 1);
		struct pg_synthesis_job *source_lambda = pg_synthesis_request(&synthesis, scope, definition.expression);
		struct pg_synthesis_job *source_quote = request(&synthesis, scope, "v := &(\\x : @ => k);");
		assert(lambda && !pg_synthesis_result(context) && !pg_synthesis_result(lambda));
		assert(typing->proofs.count == proofs);
		for (unsigned steps = 0; !pg_synthesis_dependency(source_variable) || !pg_synthesis_dependency(source_lambda)
			|| !pg_synthesis_dependency(source_quote); ++steps) {
			assert(steps < 100);
			pg_synthesis_advance(&synthesis, 1);
		}
		assert(pg_synthesis_status(context) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(source_variable));
		assert(!pg_synthesis_result(source_quote));
		assert(pg_synthesis_dependency(source_quote) != pg_synthesis_dependency(source_lambda));
		/* Both source nodes depend on their distinct ordinary rule producers. */
		assert(pg_synthesis_dependency(source_variable) != pg_synthesis_dependency(source_lambda));
		size_t prepared_jobs = synthesis.jobs.count;
		struct pg_synthesis_job *source_binding = pg_synthesis_binding(&synthesis, scope, definition.expression);
		assert(pg_synthesis_request(&synthesis, pg_synthesis_binding_scope(source_binding), definition.expression->right));
		struct pg_synthesis_job *source_domain = pg_synthesis_request(&synthesis, scope, definition.expression->left);
		assert(synthesis.jobs.count == prepared_jobs);
		assert(!pg_synthesis_result(source_binding));
		struct pg_synthesis_structure domain_structure = pg_synthesis_type_structure(&synthesis, source_domain);
		complete_structure(&synthesis, domain_structure, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(domain_structure) == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(source_domain));
		struct pg_synthesis_job *bound_x = request(&synthesis, pg_synthesis_binding_scope(source_binding), "v := x;");
		struct pg_synthesis_structure bound_x_type = pg_synthesis_classifier_structure(&synthesis, bound_x);
		complete_structure(&synthesis, bound_x_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(bound_x_type) == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(bound_x) && !pg_synthesis_result(source_binding));
		struct pg_synthesis_structure declaration = pg_synthesis_declared_type(&synthesis,
			pending_input(source_binding), pg_synthesis_binding_binder(source_binding));
		assert(declaration.pending && pg_synthesis_work_role(declaration.pending)->size == sizeof(struct pg_synthesis_structure) + sizeof(void *));
		assert(pg_synthesis_structure_status(declaration) == PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(declaration) == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(declaration.pending));
		size_t queries = synthesis.jobs.count;
		assert(structure_same(pg_synthesis_declared_type(&synthesis, pending_input(source_binding),
			pg_synthesis_binding_binder(source_binding)), declaration));
		assert(synthesis.jobs.count == queries);
		const char *dependent_source = "v := \\y : x => y;";
		struct pg_definition dependent_definition;
		pg_parser_init(&parser, typing->graph, dependent_source, strlen(dependent_source));
		assert(pg_parser_next(&parser, &dependent_definition) == 1);
		struct pg_synthesis_job *dependent_binding = pg_synthesis_binding(&synthesis,
			pg_synthesis_binding_scope(source_binding), dependent_definition.expression);
		struct pg_synthesis_job *bound_y = request(&synthesis, pg_synthesis_binding_scope(dependent_binding), "v := y;");
		struct pg_synthesis_structure bound_y_type = pg_synthesis_classifier_structure(&synthesis, bound_y);
		complete_structure(&synthesis, bound_y_type, PG_SYNTHESIS_DONE);
		const struct pg_term *x_term = pg_reference(typing->graph, pg_synthesis_binding_binder(source_binding));
		assert(pg_synthesis_type_structure_result(bound_y_type) == x_term);
		assert(!pg_synthesis_result(dependent_binding));
		struct pg_synthesis_structure source_lambda_type = pg_synthesis_classifier_structure(&synthesis, source_lambda);
		complete_structure(&synthesis, source_lambda_type, PG_SYNTHESIS_DONE);
		const struct pg_term *source_carrier = pg_effect_type_spine(typing->graph,
			pg_reference(typing->graph, pg_effect_equation_parameter(&effects, equation)), pg_universe(typing->graph, 0));
		const struct pg_term *expected_source_pi = pg_pi(typing->graph, pg_universe(typing->graph, 0),
			pg_synthesis_binding_binder(source_binding), pg_computation_type(typing->graph, PG_TOTALITY_TOTAL,
				pg_effect_row(typing->graph, 0, NULL), pg_thunk_type(typing->graph, source_carrier)));
		assert(pg_synthesis_type_structure_result(source_lambda_type) == expected_source_pi);
		struct pg_synthesis_structure source_quote_type = pg_synthesis_classifier_structure(&synthesis, source_quote);
		complete_structure(&synthesis, source_quote_type, PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_synthesis_type_structure_result(source_quote_type),
			pg_thunk_type(typing->graph, expected_source_pi)) == 1);
		assert(!pg_synthesis_result(source_lambda) && !pg_synthesis_result(source_quote));
		struct pg_synthesis_job *nested_source = request(&synthesis, scope, "v := \\A : @ => \\a : A => a;");
		struct pg_synthesis_structure nested_type = pg_synthesis_classifier_structure(&synthesis, nested_source);
		complete_structure(&synthesis, nested_type, PG_SYNTHESIS_DONE);
		const struct pg_term *outer_domain, *inner_pi, *inner_domain, *inner_result;
		const struct pg_object *type_binder, *value_binder;
		assert(pg_pi_view(pg_synthesis_type_structure_result(nested_type), &outer_domain, &type_binder, &inner_pi));
		assert(outer_domain == pg_universe(typing->graph, 0));
		assert(pg_pi_view(inner_pi, &inner_domain, &value_binder, &inner_result));
		assert(inner_domain == pg_reference(typing->graph, type_binder));
		assert(inner_result == total_return_type(typing->graph, inner_domain));
		struct pg_synthesis_structure nested_term = pg_synthesis_term_structure(&synthesis, nested_source);
		complete_structure(&synthesis, nested_term, PG_SYNTHESIS_DONE);
		const struct pg_term *expected_nested = pg_lambda(typing->graph, type_binder,
			pg_lambda(typing->graph, value_binder, pg_application(typing->graph,
				pg_reference(typing->graph, &pg_return_operation), pg_reference(typing->graph, value_binder))));
		assert(pg_synthesis_type_structure_result(nested_term) == expected_nested);
		assert(!pg_synthesis_result(nested_source));
		complete_structure(&synthesis, structure, PG_SYNTHESIS_DONE);
		const struct pg_term *symbolic_pi = pg_synthesis_type_structure_result(structure);
		const struct pg_term *symbolic_f = pg_effect_type_spine(typing->graph,
			pg_reference(typing->graph, pg_effect_equation_parameter(&effects, equation)),
			pg_universe(typing->graph, 0));
		assert(symbolic_pi == pg_pi(typing->graph, pg_thunk_type(typing->graph, symbolic_f), k, symbolic_f));
		/* Core Lambda construction needs its binding and body, not a completed
		 * codomain normalization or a successful typing derivation. */
		struct pg_synthesis_job *opaque_codomain = pg_synthesis_reduction_request(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(codomain)}, PG_REDUCTION_WHNF, 0);
		struct pg_synthesis_job *opaque_pi = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_FORM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(opaque_codomain)}
		});
		struct pg_synthesis_job *opaque_lambdas[2];
		struct pg_synthesis_structure opaque_shapes[2];
		const struct pg_term *opaque_cores[2];
		for (size_t i = 0; i < 2; ++i) {
			opaque_lambdas[i] = pg_synthesis_plain_rule_inputs(&synthesis, PG_LAMBDA_INTRO, NULL, 2, (struct pg_synthesis_input[]){
				{.pending = pg_synthesis_pending(opaque_pi)},
				{.pending = pg_synthesis_pending(i ? variable : body)}
			});
			opaque_shapes[i] = pg_synthesis_term_structure(&synthesis, opaque_lambdas[i]);
			complete_structure(&synthesis, opaque_shapes[i], PG_SYNTHESIS_DONE);
			opaque_cores[i] = pg_synthesis_type_structure_result(opaque_shapes[i]);
			const struct pg_term *argument = pg_reference(typing->graph, k);
			assert(opaque_cores[i] == pg_lambda(typing->graph, k, i ? argument :
				pg_application(typing->graph, pg_reference(typing->graph, &pg_force_operation), argument)));
			assert(!pg_synthesis_result(opaque_lambdas[i]) && !pg_synthesis_result(opaque_pi));
		}
		size_t before_opaque_type = synthesis.jobs.count;
		struct pg_synthesis_structure opaque_type = pg_synthesis_type_structure(&synthesis, opaque_pi);
		assert(pg_synthesis_structure_valid(opaque_type) && synthesis.jobs.count == before_opaque_type + 1);
		struct pg_synthesis_job *projected_value = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(variable)}
		});
		struct pg_synthesis_structure projected_term = pg_synthesis_term_structure(&synthesis, projected_value);
		struct pg_synthesis_structure not_a_type = pg_synthesis_type_structure(&synthesis, projected_value);
		complete_structure(&synthesis, projected_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(projected_term) == pg_reference(typing->graph, k));
		assert(pg_synthesis_structure_status(not_a_type) == PG_SYNTHESIS_PENDING);
		struct pg_synthesis_job *derived_carrier = pg_synthesis_handler_carrier(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(lambda)}, &effects, equation);
		struct pg_synthesis_structure derived_structure = pg_synthesis_type_structure(&synthesis, derived_carrier);
		complete_structure(&synthesis, derived_structure, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(derived_structure) == symbolic_f);
		assert(!pg_synthesis_result(derived_carrier) && !pg_synthesis_result(lambda));
		struct pg_synthesis_job *single_block = request(&synthesis, scope, "v := { k; };");
		struct pg_synthesis_structure single_block_type = pg_synthesis_classifier_structure(&synthesis, single_block);
		struct pg_synthesis_structure single_block_term = pg_synthesis_term_structure(&synthesis, single_block);
		complete_structure(&synthesis, single_block_type, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, single_block_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(single_block_type)
			== total_return_type(typing->graph, pg_thunk_type(typing->graph, symbolic_f)));
		assert(!pg_synthesis_result(single_block));
		struct pg_synthesis_job *pending_block = request(&synthesis, scope, "v := { a := k; b := a; b; };");
		struct pg_synthesis_structure pending_block_type = pg_synthesis_classifier_structure(&synthesis, pending_block);
		struct pg_synthesis_structure pending_block_term = pg_synthesis_term_structure(&synthesis, pending_block);
		complete_structure(&synthesis, pending_block_type, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, pending_block_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(pending_block_type) == pg_synthesis_type_structure_result(single_block_type));
		assert(!pg_synthesis_result(pending_block));
		struct pg_effect_equation *collected = pg_effect_equation(&effects, no_effects);
		struct pg_effect_equation *masked = pg_effect_equation(&effects, no_effects);
		struct pg_synthesis_job *contribution = pg_synthesis_effect_contribution(&synthesis,
			&effects, collected, no_effects, pg_synthesis_pending(derived_carrier));
		assert(contribution == pg_synthesis_effect_contribution(&synthesis,
			&effects, collected, no_effects, pg_synthesis_pending(derived_carrier)));
		assert(!complete(&synthesis, contribution, PG_SYNTHESIS_DONE));
		assert(!complete(&synthesis, pg_synthesis_effect_contribution(&synthesis,
			&effects, masked, row, pg_synthesis_pending(derived_carrier)), PG_SYNTHESIS_DONE));
		size_t invalid_jobs = synthesis.jobs.count, invalid_proofs = typing->proofs.count;
		uint64_t invalid_steps = synthesis.steps;
		const struct pg_evidence *universe_result = pg_synthesis_result(universe);
		assert(!pg_synthesis_effect_contribution(&synthesis,
			&effects, collected, no_effects, pg_synthesis_pending(universe)));
		assert(synthesis.jobs.count == invalid_jobs && synthesis.steps == invalid_steps);
		assert(typing->proofs.count == invalid_proofs && pg_synthesis_result(universe) == universe_result);
		assert(!pg_effect_inference_result(&effects, collected));
		assert(!pg_synthesis_result(derived_carrier));
		const struct pg_effect_row *other_row = pg_effect_row(typing->graph, 1,
			(const struct pg_object *[]){&other_label});
		const struct pg_term *row_parameter = pg_reference(typing->graph,
			pg_effect_equation_parameter(&effects, equation));
		const struct pg_term *joined = pg_effect_join_term(typing->graph, row_parameter,
			pg_effect_reference(typing->graph, other_row));
		assert(joined == pg_effect_join_term(typing->graph, row_parameter, pg_effect_reference(typing->graph, other_row)));
		assert(!pg_effect_row_view(joined));
		const struct pg_term *closed_join = pg_effect_join_term(typing->graph,
			pg_effect_reference(typing->graph, row), pg_effect_reference(typing->graph, other_row));
		assert(!pg_effect_row_view(closed_join));
		assert(closed_join != pg_effect_reference(typing->graph, pg_effect_union(typing->graph, row, other_row)));
		for (size_t i = 0; i < 64; ++i) joined = pg_effect_join_term(typing->graph, joined, joined);
		struct pg_effect_equation *joined_target = pg_effect_equation(&effects, no_effects);
		struct pg_synthesis_job *joined_job = pg_synthesis_row_contribution(&synthesis, &effects, joined_target, row, joined);
		assert(!complete_with_budget(&synthesis, joined_job, PG_SYNTHESIS_DONE, 512));
		assert(joined_job == pg_synthesis_row_contribution(&synthesis, &effects, joined_target, row, joined));
		complete(&synthesis, pg_synthesis_row_contribution(&synthesis, &effects, joined_target, row,
			pg_reference(typing->graph, pg_binder(typing->graph))), PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_result(pi) && !pg_synthesis_result(context));
		struct pg_synthesis_structure body_type = pg_synthesis_classifier_structure(&synthesis, body);
		assert(structure_same(body_type, pg_synthesis_classifier_structure(&synthesis, body)));
		complete_structure(&synthesis, body_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(body_type) == symbolic_f);
		struct pg_synthesis_structure lambda_classifier = pg_synthesis_classifier_structure(&synthesis, lambda);
		complete_structure(&synthesis, lambda_classifier, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(lambda_classifier) == symbolic_pi);
		struct pg_pending *callable_formation = pg_synthesis_classifier_in(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(lambda)});
		assert(callable_formation && pg_synthesis_work_role(pg_pending_job(callable_formation))->size == sizeof(void *));
		assert(pg_synthesis_classifier_formation_input(&synthesis, callable_formation).pending == pg_synthesis_pending(lambda));
		assert(!pg_synthesis_input_owned(&synthesis, pg_synthesis_classifier_formation_input(&synthesis, pg_synthesis_pending(lambda))));
		size_t formation_queries = synthesis.jobs.count;
		struct pg_synthesis_structure formation_shape = pg_synthesis_type_structure_input(&synthesis, (struct pg_synthesis_input){.pending = callable_formation});
		assert(structure_same(formation_shape, lambda_classifier));
		assert(synthesis.jobs.count == formation_queries);
		complete_structure(&synthesis, formation_shape, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(formation_shape) == symbolic_pi);
		assert(!pg_pending_result(callable_formation));
		struct pg_synthesis_job *continuation = pg_synthesis_lambda_body(&synthesis, pending_input(context), (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)});
		assert(continuation == pg_synthesis_lambda_body(&synthesis, pending_input(context), (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}));
		struct pg_synthesis_structure continuation_type = pg_synthesis_classifier_structure(&synthesis, continuation);
		complete_structure(&synthesis, continuation_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(continuation_type) == symbolic_pi);
		assert(!pg_synthesis_result(continuation));
		const struct pg_evidence *request_signature = pg_prove_universe(typing,
			pg_prove_empty_context(typing), 1);
		const struct pg_operation_declaration *request_op = pg_operation_declaration(typing, request_signature, request_signature);
		struct pg_synthesis_input signature_job = checked_input(request_signature);
		struct pg_synthesis_job *request_domain = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			signature_job
		});
		struct pg_synthesis_job *request_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, pg_binder(typing->graph), 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(request_domain)}
		});
		struct pg_synthesis_job *request_body = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(request_context)},
			{.pending = pg_synthesis_pending(body)}
		});
		struct pg_synthesis_job *request_continuation = pg_synthesis_lambda_body(&synthesis, pending_input(request_context), (struct pg_synthesis_input){.pending = pg_synthesis_pending(request_body)});
		struct pg_synthesis_job *payload_value = pg_synthesis_plain_rule_inputs(&synthesis, PG_VALUE_FROM_TYPE, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe)});
		struct pg_synthesis_job *request_payload = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(payload_value)}
		});
		struct pg_derivation_input request_input = {.rule = PG_REQUEST_INTRO, .count = 4,
			.parameters.operation_label = pg_operation_label(request_op)};
		struct pg_synthesis_job *request_job = pg_synthesis_rule_inputs(&synthesis, &request_input, (struct pg_synthesis_input[]){
			signature_job,
			signature_job,
			{.pending = pg_synthesis_pending(request_payload)},
			{.pending = pg_synthesis_pending(request_continuation)}
		}, NULL, NULL);
		struct pg_synthesis_structure request_type = pg_synthesis_classifier_structure(&synthesis, request_job);
		complete_structure(&synthesis, request_type, PG_SYNTHESIS_DONE);
		const struct pg_object *request_label = pg_operation_label(request_op);
		const struct pg_effect_row *request_row = pg_effect_row(typing->graph, 1, &request_label);
		const struct pg_term *request_effect, *request_result;
		assert(pg_effect_type_spine_view(pg_synthesis_type_structure_result(request_type), &request_effect, &request_result));
		assert(request_result == pg_universe(typing->graph, 0));
		assert(request_effect == pg_effect_join_term(typing->graph,
			pg_effect_reference(typing->graph, request_row), row_parameter));
		assert(!pg_synthesis_result(request_job) && !pg_synthesis_result(request_continuation));
		struct pg_synthesis_structure request_term = pg_synthesis_term_structure(&synthesis, request_job);
		complete_structure(&synthesis, request_term, PG_SYNTHESIS_DONE);
		const struct pg_term *request_core = pg_synthesis_type_structure_result(request_term);
		const struct pg_object *core_label;
		const struct pg_term *core_payload, *core_continuation;
		assert(pg_computation_request_view(request_core, &core_label, &core_payload, &core_continuation));
		assert(core_label == request_label && core_payload == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(request_job));
		struct pg_synthesis_job *request_lambda = pg_synthesis_lambda_body(&synthesis, pending_input(context), (struct pg_synthesis_input){.pending = pg_synthesis_pending(request_job)});
		struct pg_synthesis_structure request_lambda_term = pg_synthesis_term_structure(&synthesis, request_lambda);
		struct pg_synthesis_structure request_lambda_type = pg_synthesis_classifier_structure(&synthesis, request_lambda);
		complete_structure(&synthesis, request_lambda_term, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, request_lambda_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(request_lambda_term) == pg_lambda(typing->graph, k, request_core));
		assert(pg_synthesis_type_structure_result(request_lambda_type) == pg_pi(typing->graph,
			pg_thunk_type(typing->graph, symbolic_f), k, pg_synthesis_type_structure_result(request_type)));
		assert(!pg_synthesis_result(request_lambda));
		struct pg_synthesis_job *invalid_request = pg_synthesis_rule_inputs(&synthesis, &request_input, (struct pg_synthesis_input[]){
			signature_job,
			signature_job,
			{.pending = pg_synthesis_pending(request_domain)},
			{.pending = pg_synthesis_pending(request_continuation)}
		}, NULL, NULL);
		struct pg_synthesis_structure invalid_request_type = pg_synthesis_classifier_structure(&synthesis, invalid_request);
		complete_structure(&synthesis, invalid_request_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(invalid_request_type) == pg_synthesis_type_structure_result(request_type));
		assert(!pg_synthesis_result(invalid_request));
		struct pg_effect_equation *request_target = pg_effect_equation(&effects, no_effects);
		assert(!complete(&synthesis, pg_synthesis_row_contribution(&synthesis, &effects,
			request_target, no_effects, request_effect), PG_SYNTHESIS_DONE));
		assert(!pg_effect_inference_result(&effects, request_target));
		const struct pg_object *result_binder = pg_binder(typing->graph);
		struct pg_synthesis_job *result_context = pg_synthesis_result_context(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}, result_binder);
		assert(result_context == pg_synthesis_result_context(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}, result_binder));
		struct pg_token result_name = {.kind = PG_TOKEN_IDENT, .text = "result", .length = 6};
		const struct pg_source_scope *result_scope = pg_synthesis_bind(&synthesis, scope,
			result_name, result_binder, pending_input(result_context));
		assert(result_scope);
		struct pg_synthesis_job *result_variable = request(&synthesis, result_scope, "v := result;");
		struct pg_synthesis_structure result_classifier = pg_synthesis_classifier_structure(&synthesis, result_variable);
		complete_structure(&synthesis, result_classifier, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(result_classifier) == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(result_context) && !pg_synthesis_result(result_variable));
		struct pg_synthesis_input pending_images[] = {pending_input(source_variable)};
		struct pg_synthesis_job *pending_map = pg_synthesis_substitution(&synthesis, pending_input(context), pending_input(context), 1, pending_images);
		struct pg_synthesis_job *wrong_arity_map = pg_synthesis_substitution(&synthesis, pending_input(context), pending_input(context), 0, NULL);
		assert(pending_map == pg_synthesis_substitution(&synthesis, pending_input(context), pending_input(context), 1, pending_images));
		pg_synthesis_advance(&synthesis, 100);
		assert(pg_synthesis_status(pending_map) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(pending_map));
		assert(pg_synthesis_status(wrong_arity_map) == PG_SYNTHESIS_PENDING);
		struct pg_synthesis_job *computed_argument = request(&synthesis, result_scope,
			"v := (\\x : @ => x) ((\\x : @ => x) result);");
		struct pg_synthesis_structure computed_argument_type = pg_synthesis_classifier_structure(&synthesis, computed_argument);
		complete_structure(&synthesis, computed_argument_type, PG_SYNTHESIS_DONE);
		const struct pg_term *computed_row, *computed_value;
		enum pg_totality computed_totality;
		assert(pg_computation_type_spine_view(pg_synthesis_type_structure_result(computed_argument_type), &computed_totality, &computed_row, &computed_value));
		assert(computed_totality == PG_TOTALITY_TOTAL);
		assert(computed_value == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(computed_argument) && !pg_synthesis_result(context));
		struct pg_synthesis_job *computed_function = request(&synthesis, result_scope,
			"v := (\\a : @ => \\b : a => b) ((\\a : @ => a) result);");
		struct pg_synthesis_structure computed_function_core = pg_synthesis_term_structure(&synthesis, computed_function);
		pg_synthesis_advance(&synthesis, 1000);
		assert(pg_synthesis_structure_status(computed_function_core) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_type_structure_result(computed_function_core));
		assert(!pg_synthesis_result(computed_function));
		struct pg_synthesis_job *result_function = pg_synthesis_lambda_body(&synthesis, pending_input(result_context), (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_variable)});
		struct pg_synthesis_job *sequence = pg_synthesis_plain_rule_inputs(&synthesis, PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(body)},
			{.pending = pg_synthesis_pending(result_function)}
		});
		struct pg_synthesis_job *source_sequence = pg_synthesis_sequence(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_function)});
		assert(source_sequence == pg_synthesis_sequence(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_function)}));
		assert(!pg_synthesis_result(source_sequence));
		struct pg_synthesis_job *wrong_sequence_context = pg_synthesis_sequence(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_function)});
		struct pg_synthesis_structure sequence_term = pg_synthesis_term_structure(&synthesis, sequence);
		complete_structure(&synthesis, sequence_term, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(sequence) && !pg_synthesis_result(result_function));
		struct pg_synthesis_structure sequence_type = pg_synthesis_classifier_structure(&synthesis, sequence);
		complete_structure(&synthesis, sequence_type, PG_SYNTHESIS_DONE);
		const struct pg_term *sequence_row, *sequence_result, *input_row, *following_row;
		assert(pg_effect_type_spine_view(pg_synthesis_type_structure_result(sequence_type), &sequence_row, &sequence_result));
		assert(pg_effect_join_view(sequence_row, &input_row, &following_row));
		assert(input_row == row_parameter);
		assert(pg_effect_row_view(following_row) == no_effects);
		assert(sequence_result == pg_universe(typing->graph, 0));
		struct pg_synthesis_structure source_sequence_type = pg_synthesis_classifier_structure(&synthesis, source_sequence);
		complete_structure(&synthesis, source_sequence_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(source_sequence_type) == pg_synthesis_type_structure_result(sequence_type));
		struct pg_synthesis_structure source_sequence_term = pg_synthesis_term_structure(&synthesis, source_sequence);
		complete_structure(&synthesis, source_sequence_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(source_sequence_term) == pg_synthesis_type_structure_result(sequence_term));
		assert(!pg_synthesis_result(source_sequence));
		struct pg_effect_equation *sequence_effects = pg_effect_equation(&effects, no_effects);
		assert(!complete(&synthesis, pg_synthesis_row_contribution(&synthesis,
			&effects, sequence_effects, no_effects, sequence_row), PG_SYNTHESIS_DONE));
		assert(!pg_synthesis_result(sequence));
		struct pg_synthesis_job *wrong_fold_domain = pg_synthesis_plain_rule_inputs(&synthesis, PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(body)},
			{.pending = pg_synthesis_pending(continuation)}
		});
		struct pg_synthesis_structure wrong_fold_type = pg_synthesis_classifier_structure(&synthesis, wrong_fold_domain);
		complete_structure(&synthesis, wrong_fold_type, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(wrong_fold_domain));
		struct pg_synthesis_job *invalid_sequence = pg_synthesis_plain_rule_inputs(&synthesis, PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(result_variable)},
			{.pending = pg_synthesis_pending(result_function)}
		});
		struct pg_synthesis_structure invalid_sequence_term = pg_synthesis_term_structure(&synthesis, invalid_sequence);
		complete_structure(&synthesis, invalid_sequence_term, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(invalid_sequence));
		const char *return_source = "h := M @#return r => r;";
		struct pg_parser return_parser;
		struct pg_definition return_definition;
		pg_parser_init(&return_parser, typing->graph, return_source, strlen(return_source));
		assert(pg_parser_next(&return_parser, &return_definition) == 1);
		struct pg_synthesis_job *return_clause_job = pg_synthesis_handler_return(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)},
			return_definition.expression->items[0].expression);
		struct pg_synthesis_projection return_view = pg_synthesis_work_project(return_clause_job);
		assert(return_view.preparing && !return_view.rule && return_view.value_kind == -1);
		struct pg_synthesis_structure return_clause_type = pg_synthesis_classifier_structure(&synthesis, return_clause_job);
		complete_structure(&synthesis, return_clause_type, PG_SYNTHESIS_DONE);
		return_view = pg_synthesis_work_project(return_clause_job);
		assert(!return_view.preparing && return_view.rule && !pg_synthesis_result(return_clause_job));
		const struct pg_term *return_domain, *return_codomain;
		const struct pg_object *return_binder;
		assert(pg_pi_view(pg_synthesis_type_structure_result(return_clause_type),
			&return_domain, &return_binder, &return_codomain));
		assert(return_domain == pg_universe(typing->graph, 0));
		assert(return_codomain == total_return_type(typing->graph, return_domain));
		assert(!pg_synthesis_result(return_clause_job));
		struct pg_synthesis_job *source_return_handler = request(&synthesis, scope,
			"h := k @#return r => r;");
		struct pg_synthesis_structure source_return_type = pg_synthesis_classifier_structure(&synthesis, source_return_handler);
		complete_structure(&synthesis, source_return_type, PG_SYNTHESIS_DONE);
		const struct pg_term *return_row, *return_value;
		assert(pg_computation_type_spine_view(pg_synthesis_type_structure_result(source_return_type), &computed_totality, &return_row, &return_value));
		assert(computed_totality == PG_TOTALITY_TOTAL);
		assert(return_value == pg_thunk_type(typing->graph, symbolic_f));
		assert(!pg_synthesis_result(context) && !pg_synthesis_result(source_return_handler));
		struct pg_synthesis_job *open_carrier = pg_synthesis_handler_carrier(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(return_clause_job)}, &effects, equation);
		assert(open_carrier == pg_synthesis_handler_carrier(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(return_clause_job)}, &effects, equation));
		struct pg_synthesis_structure open_carrier_structure = pg_synthesis_type_structure(&synthesis, open_carrier);
		complete_structure(&synthesis, open_carrier_structure, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(open_carrier_structure) == symbolic_f);
		assert(!pg_synthesis_result(context) && !pg_synthesis_result(open_carrier));
		const struct pg_evidence *signature = complete(&synthesis, universe, PG_SYNTHESIS_DONE);
		const struct pg_object *context_payload = pg_binder(typing->graph);
		const struct pg_object *context_resume = pg_binder(typing->graph);
		const struct pg_object *context_response = pg_binder(typing->graph);
		uint64_t context_steps = synthesis.steps;
		struct pg_synthesis_job *handler_context = pg_synthesis_handler_context(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, pending_input(universe), pending_input(universe), context_payload, context_resume, context_response);
		assert(handler_context && handler_context == pg_synthesis_handler_context(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, pending_input(universe), pending_input(universe), context_payload, context_resume, context_response));
		assert(context_steps == synthesis.steps && !pg_synthesis_result(handler_context));
		assert(!pg_synthesis_handler_context(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, pending_input(universe), pending_input(universe),
			context_payload, NULL, context_response));
		assert(!pg_synthesis_handler_context(&synthesis, (struct pg_synthesis_input){.pending = NULL}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, pending_input(universe), pending_input(universe),
			context_payload, context_resume, context_response));
		struct pg_synthesis foreign;
		assert(!pg_synthesis_init(&foreign, typing, synthesis.normalization, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_synthesis_handler_context(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)},
			pending_input(pg_synthesis_plain_rule_inputs(&foreign, PG_CONTEXT_PROJECTION, NULL, 2,
				(struct pg_synthesis_input[]){checked_input(pg_prove_empty_context(typing)), checked_input(signature)})), pending_input(universe), context_payload, context_resume, context_response));
		pg_synthesis_destroy(&foreign);
		struct pg_synthesis_job *invalid_handler_context = pg_synthesis_handler_context(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(universe)}, pending_input(universe), pending_input(universe), context_payload, context_resume, context_response);
		assert(invalid_handler_context && !pg_synthesis_result(invalid_handler_context));
		struct pg_synthesis_job *resume_value = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, context_resume, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(handler_context)});
		struct pg_synthesis_structure resume_structure = pg_synthesis_classifier_structure(&synthesis, resume_value);
		complete_structure(&synthesis, resume_structure, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(resume_structure) == pg_thunk_type(typing->graph,
			pg_pi(typing->graph, pg_evidence_subject(signature)->core, context_response, symbolic_f)));
		assert(!pg_synthesis_result(handler_context) && !pg_synthesis_result(resume_value));
		const struct pg_operation_declaration *pending_op = pg_operation_declaration(typing, signature, signature);
		struct pg_token op_name = {.kind = PG_TOKEN_IDENT, .text = "Op", .length = 2};
		const struct pg_source_scope *op_scope = pg_synthesis_name(&synthesis, root, op_name,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_operation(&synthesis, pending_op))});
		const struct pg_source_scope *pending_op_scope = pg_synthesis_name(&synthesis, scope, op_name,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_operation(&synthesis, pending_op))});
		struct pg_synthesis_job *pending_op_name = request(&synthesis, pending_op_scope, "v := Op;");
		assert(pg_synthesis_operation_declaration(pending_op_name) == pending_op);
		assert(pg_synthesis_status(pending_op_name) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(context) && !pg_synthesis_result(pending_op_name));
		const char *op_source = "h := M @Op req resume => resume req;";
		struct pg_parser op_parser;
		struct pg_definition op_definition;
		pg_parser_init(&op_parser, typing->graph, op_source, strlen(op_source));
		assert(pg_parser_next(&op_parser, &op_definition) == 1);
		struct pg_synthesis_job *op_clause = pg_synthesis_handler_clause(&synthesis, op_scope,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier)}, op_definition.expression->items[0].expression);
		assert(pg_synthesis_work_role(op_clause) != pg_synthesis_work_role(return_clause_job));
		assert(pg_synthesis_work_project(op_clause).preparing);
		/* Request structure immediately, before operation-name preparation. */
		struct pg_synthesis_structure op_type = pg_synthesis_classifier_structure(&synthesis, op_clause);
		struct pg_synthesis_structure op_term = pg_synthesis_term_structure(&synthesis, op_clause);
		complete_structure(&synthesis, op_type, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, op_term, PG_SYNTHESIS_DONE);
		struct pg_synthesis_projection clause_view = pg_synthesis_work_project(op_clause);
		uint64_t projected_steps = synthesis.steps;
		size_t projected_jobs = synthesis.jobs.count;
		assert(clause_view.rule && !clause_view.preparing && !pg_synthesis_result(op_clause));
		assert(pg_synthesis_work_project(op_clause).rule == clause_view.rule);
		assert(synthesis.steps == projected_steps && synthesis.jobs.count == projected_jobs);
		struct pg_synthesis_job *open_clause = pg_synthesis_handler_clause(&synthesis, pending_op_scope,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, op_definition.expression->items[0].expression);
		struct pg_synthesis_structure open_clause_type = pg_synthesis_classifier_structure(&synthesis, open_clause);
		complete_structure(&synthesis, open_clause_type, PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_synthesis_type_structure_result(open_clause_type), pg_synthesis_type_structure_result(op_type)) == 1);
		assert(!pg_synthesis_result(open_clause) && !pg_synthesis_result(context));
		const struct pg_source_scope *explicit_scope = pg_synthesis_name(&synthesis, pending_op_scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "M", .length = 1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)});
		const char *explicit_source = "h := M @Op req resume => resume req @#return x => x;";
		struct pg_parser explicit_parser;
		struct pg_definition explicit_definition;
		pg_parser_init(&explicit_parser, typing->graph, explicit_source, strlen(explicit_source));
		assert(pg_parser_next(&explicit_parser, &explicit_definition) == 1);
		struct pg_synthesis_job *explicit_handler = pg_synthesis_handler(&synthesis, explicit_scope,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, explicit_definition.expression);
		assert(pg_synthesis_work_role(explicit_handler) != pg_synthesis_work_role(op_clause));
		struct pg_synthesis_projection handler_view = pg_synthesis_work_project(explicit_handler);
		assert(!handler_view.rule && handler_view.preparing && handler_view.value_kind == 0);
		struct pg_synthesis_structure explicit_term = pg_synthesis_term_structure(&synthesis, explicit_handler);
		complete_structure(&synthesis, explicit_term, PG_SYNTHESIS_DONE);
		handler_view = pg_synthesis_work_project(explicit_handler);
		assert(handler_view.rule && !handler_view.preparing && !pg_synthesis_result(explicit_handler));
		const struct pg_source_scope *handler_alias_scope = pg_synthesis_name(&synthesis, explicit_scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Handled", .length = 7}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(explicit_handler)});
		struct pg_synthesis_job *handler_alias = request(&synthesis, handler_alias_scope, "h := Handled;");
		struct pg_synthesis_structure handler_alias_term = pg_synthesis_term_structure(&synthesis, handler_alias);
		complete_structure(&synthesis, handler_alias_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(handler_alias_term) == pg_synthesis_type_structure_result(explicit_term));
		assert(!pg_synthesis_result(handler_alias));
		assert(!pg_synthesis_result(explicit_handler) && !pg_synthesis_result(open_carrier));
		struct pg_synthesis_job *raw_return_domain = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(universe)}
		});
		const struct pg_object *returned_binder = pg_binder(typing->graph);
		struct pg_synthesis_job *return_scope = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, returned_binder, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(raw_return_domain)}
		});
		struct pg_synthesis_job *returned_variable = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, returned_binder, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(return_scope)});
		struct pg_synthesis_job *raw_return = pg_synthesis_lambda_body(&synthesis, pending_input(return_scope), (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned_variable)});
		struct pg_derivation_input raw_handler_input = {.rule = PG_HANDLER_ELIM, .count = 6,
			.parameters.handler = pg_handler_signature(typing->graph, 1,
				(const struct pg_object *[]){pg_operation_label(pending_op)})};
		struct pg_synthesis_job *raw_handler = pg_synthesis_rule_inputs(&synthesis, &raw_handler_input, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(body)},
			{.pending = pg_synthesis_pending(raw_return)},
			{.pending = pg_synthesis_pending(open_carrier)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(open_clause)}
		}, NULL, NULL);
		struct pg_synthesis_structure raw_handler_type = pg_synthesis_classifier_structure(&synthesis, raw_handler);
		assert(structure_same(raw_handler_type, pg_synthesis_type_structure(&synthesis, open_carrier)));
		complete_structure(&synthesis, raw_handler_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(raw_handler_type) == symbolic_f);
		assert(!pg_synthesis_result(raw_handler));
		struct pg_synthesis_structure raw_handler_term = pg_synthesis_term_structure(&synthesis, raw_handler);
		complete_structure(&synthesis, raw_handler_term, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(raw_handler));
		const struct pg_operation_declaration *second_pending_op = pg_operation_declaration(typing, signature, signature);
		struct pg_derivation_input multiple_input = {.rule = PG_HANDLER_ELIM, .count = 9,
			.parameters.handler = pg_handler_signature(typing->graph, 2,
				(const struct pg_object *[]){pg_operation_label(pending_op), pg_operation_label(second_pending_op)})};
		struct pg_synthesis_job *multiple_handler = pg_synthesis_rule_inputs(&synthesis, &multiple_input, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(body)},
			{.pending = pg_synthesis_pending(raw_return)},
			{.pending = pg_synthesis_pending(open_carrier)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(open_clause)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(open_clause)}
		}, NULL, NULL);
		struct pg_synthesis_structure multiple_term = pg_synthesis_term_structure(&synthesis, multiple_handler);
		complete_structure(&synthesis, multiple_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(multiple_term) != pg_synthesis_type_structure_result(raw_handler_term));
		assert(!pg_synthesis_result(multiple_handler));
		size_t fold_requests = synthesis.jobs.count;
		const struct pg_term *fold_source = pg_synthesis_type_structure_result(pg_synthesis_term_structure(&synthesis, body));
		const struct pg_term *fold_return = pg_synthesis_type_structure_result(pg_synthesis_term_structure(&synthesis, raw_return));
		const struct pg_term *fold_clause = pg_synthesis_type_structure_result(pg_synthesis_term_structure(&synthesis, open_clause));
		const struct pg_term *sequence_return = pg_synthesis_type_structure_result(pg_synthesis_term_structure(&synthesis, result_function));
		assert(synthesis.jobs.count == fold_requests);
		struct pg_operation_clause fold_clauses[] = {
			{pg_operation_label(pending_op), fold_clause}, {pg_operation_label(second_pending_op), fold_clause}};
		assert(pg_synthesis_type_structure_result(sequence_term) == pg_computation_fold(typing->graph, fold_source, sequence_return, 0, NULL));
		assert(pg_synthesis_type_structure_result(raw_handler_term) == pg_computation_fold(typing->graph, fold_source, fold_return, 1, fold_clauses));
		assert(pg_synthesis_type_structure_result(multiple_term) == pg_computation_fold(typing->graph, fold_source, fold_return, 2, fold_clauses));
		struct pg_synthesis_job *invalid_handler = pg_synthesis_rule_inputs(&synthesis, &raw_handler_input, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(body)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(open_carrier)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(universe)},
			{.pending = pg_synthesis_pending(open_clause)}
		}, NULL, NULL);
		struct pg_synthesis_structure invalid_handler_type = pg_synthesis_classifier_structure(&synthesis, invalid_handler);
		complete_structure(&synthesis, invalid_handler_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(invalid_handler_type) == symbolic_f);
		assert(!pg_synthesis_result(invalid_handler));
		struct pg_synthesis_job *raw_widening = pg_synthesis_plain_rule_inputs(&synthesis, PG_EFFECT_SUBSUMPTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(body)},
			{.pending = pg_synthesis_pending(open_carrier)}
		});
		struct pg_synthesis_structure raw_widening_type = pg_synthesis_classifier_structure(&synthesis, raw_widening);
		complete_structure(&synthesis, raw_widening_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(raw_widening_type) == symbolic_f);
		assert(!pg_synthesis_result(raw_widening));
		struct pg_synthesis_structure raw_widening_term = pg_synthesis_term_structure(&synthesis, raw_widening);
		assert(structure_same(raw_widening_term, pg_synthesis_term_structure(&synthesis, body)));
		assert(structure_same(raw_widening_type, raw_handler_type));
		size_t projected_requests = synthesis.jobs.count, projected_proofs = typing->proofs.count;
		uint64_t alias_steps = synthesis.steps;
		for (size_t i = 0; i < 32; ++i) {
			assert(structure_same(pg_synthesis_classifier_structure(&synthesis, raw_handler), raw_handler_type));
			assert(structure_same(pg_synthesis_classifier_structure(&synthesis, invalid_handler), raw_handler_type));
			assert(structure_same(pg_synthesis_classifier_structure(&synthesis, raw_widening), raw_widening_type));
			assert(structure_same(pg_synthesis_term_structure(&synthesis, raw_widening), raw_widening_term));
			pg_synthesis_advance(&synthesis, 0);
		}
		assert(synthesis.jobs.count == projected_requests && typing->proofs.count == projected_proofs);
		assert(synthesis.steps == alias_steps && !pg_synthesis_result(invalid_handler));
		complete_structure(&synthesis, raw_widening_term, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(raw_widening));
		struct pg_synthesis_job *cbpv_rules[] = {carrier, thunk,
			pg_synthesis_plain_rule_inputs(&synthesis, PG_RETURN_CONTENT, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier)}),
			pg_synthesis_plain_rule_inputs(&synthesis, PG_RETURN_INTRO, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(variable)}),
			pg_synthesis_plain_rule_inputs(&synthesis, PG_THUNK_INTRO, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}),
			body, sequence, request_job, raw_handler, multiple_handler, raw_widening};
		for (size_t i = 0; i < sizeof(cbpv_rules) / sizeof(*cbpv_rules); ++i) {
			struct pg_synthesis_structure term = pg_synthesis_term_structure(&synthesis, cbpv_rules[i]);
			struct pg_synthesis_structure type = i < 3 ? pg_synthesis_type_structure(&synthesis, cbpv_rules[i])
				: pg_synthesis_classifier_structure(&synthesis, cbpv_rules[i]);
			assert(term.pending && type.pending && pg_synthesis_work_role(term.pending) == pg_synthesis_work_role(raw_handler_term.pending));
			assert(pg_synthesis_work_role(term.pending)->size <= 8 * sizeof(void *) + sizeof(struct pg_comparison));
			assert(pg_synthesis_work_role(type.pending)->size <= 8 * sizeof(void *) + sizeof(struct pg_comparison));
			if (i < 3) assert(structure_same(type, term));
			else if (i >= 8) assert(structure_same(type, raw_handler_type));
			uint64_t steps = synthesis.steps;
			size_t requests = synthesis.jobs.count;
			pg_synthesis_advance(&synthesis, 0);
			assert(structure_same(pg_synthesis_term_structure(&synthesis, cbpv_rules[i]), term));
			assert(structure_same(i < 3 ? pg_synthesis_type_structure(&synthesis, cbpv_rules[i])
				: pg_synthesis_classifier_structure(&synthesis, cbpv_rules[i]), type));
			assert(synthesis.jobs.count == requests && synthesis.steps == steps);
			complete_structure(&synthesis, term, PG_SYNTHESIS_DONE);
			complete_structure(&synthesis, type, PG_SYNTHESIS_DONE);
			assert(!pg_synthesis_result(term.pending) && !pg_synthesis_result(type.pending));
			assert(!pg_synthesis_result(cbpv_rules[i]));
		}
		struct pg_synthesis_job *carrier_bodies[] = {raw_handler, raw_widening};
		struct pg_synthesis_job *carrier_lambdas[2];
		for (size_t i = 0; i < 2; ++i) {
			carrier_lambdas[i] = pg_synthesis_lambda_body(&synthesis, pending_input(context), (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_bodies[i])});
			struct pg_synthesis_structure shape = pg_synthesis_classifier_structure(&synthesis, carrier_lambdas[i]);
			complete_structure(&synthesis, shape, PG_SYNTHESIS_DONE);
			assert(pg_synthesis_type_structure_result(shape) == symbolic_pi);
			assert(!pg_synthesis_result(carrier_lambdas[i]));
		}
		struct pg_synthesis_job *open_handler = request(&synthesis, pending_op_scope,
			"h := (@) @Op req resume => resume req @#return x => x;");
		struct pg_synthesis_structure open_handler_type = pg_synthesis_classifier_structure(&synthesis, open_handler);
		complete_structure(&synthesis, open_handler_type, PG_SYNTHESIS_DONE);
		struct pg_synthesis_structure open_handler_term = pg_synthesis_term_structure(&synthesis, open_handler);
		complete_structure(&synthesis, open_handler_term, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(open_handler));
		const struct pg_source_scope *multiple_scope = pg_synthesis_name(&synthesis, pending_op_scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Op2", .length = 3},
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_operation(&synthesis, second_pending_op))});
		struct pg_synthesis_job *multiple_source = request(&synthesis, multiple_scope,
			"h := (@) @Op req resume => resume req @Op2 req resume => resume req @#return x => x;");
		struct pg_synthesis_structure multiple_source_term = pg_synthesis_term_structure(&synthesis, multiple_source);
		complete_structure(&synthesis, multiple_source_term, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_result(multiple_source));
		const struct pg_term *handler_row, *handler_value;
		assert(pg_effect_type_spine_view(pg_synthesis_type_structure_result(open_handler_type), &handler_row, &handler_value));
		assert(handler_value == pg_universe(typing->graph, 1));
		assert(!pg_synthesis_result(context) && !pg_synthesis_result(open_handler));
		const struct pg_term *payload_domain, *resume_pi, *resume_domain, *clause_result;
		const struct pg_object *payload_binder, *resume_binder;
		assert(pg_pi_view(pg_synthesis_type_structure_result(op_type), &payload_domain, &payload_binder, &resume_pi));
		assert(pg_pi_view(resume_pi, &resume_domain, &resume_binder, &clause_result));
		assert(payload_domain == pg_universe(typing->graph, 0));
		assert(clause_result == symbolic_f);
		const struct pg_term *resume_function, *response_domain, *response_result;
		const struct pg_object *response_binder;
		assert(pg_thunk_type_view(resume_domain, &resume_function));
		assert(pg_pi_view(resume_function, &response_domain, &response_binder, &response_result));
		assert(response_domain == payload_domain && response_result == symbolic_f);
		assert(!pg_synthesis_result(op_clause) && !pg_synthesis_result(carrier));
		const char *block_clause_source = "h := M @Op req resume => { x := resume req; x; };";
		struct pg_parser block_clause_parser;
		struct pg_definition block_clause_definition;
		pg_parser_init(&block_clause_parser, typing->graph, block_clause_source, strlen(block_clause_source));
		assert(pg_parser_next(&block_clause_parser, &block_clause_definition) == 1);
		struct pg_synthesis_job *block_clause = pg_synthesis_handler_clause(&synthesis, op_scope,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier)}, block_clause_definition.expression->items[0].expression);
		struct pg_synthesis_structure block_clause_type = pg_synthesis_classifier_structure(&synthesis, block_clause);
		complete_structure(&synthesis, block_clause_type, PG_SYNTHESIS_DONE);
		const struct pg_term *block_domain, *block_resume, *block_result, *block_row, *block_value;
		const struct pg_object *block_binder;
		assert(pg_pi_view(pg_synthesis_type_structure_result(block_clause_type), &block_domain, &block_binder, &block_resume));
		assert(pg_pi_view(block_resume, &block_domain, &block_binder, &block_result));
		assert(pg_effect_type_spine_view(block_result, &block_row, &block_value));
		assert(block_row == sequence_row && block_value == sequence_result);
		assert(!pg_synthesis_result(block_clause));
		struct pg_pending *block_carrier = pg_synthesis_constant_result(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(block_clause)}, 2);
		assert(block_carrier == pg_synthesis_constant_result(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(block_clause)}, 2));
		struct pg_effect_equation *clause_effects = pg_effect_equation(&effects, no_effects);
		assert(!complete_pending(&synthesis, pg_synthesis_pending(pg_synthesis_effect_contribution(&synthesis, &effects,
			clause_effects, no_effects, block_carrier)), PG_SYNTHESIS_DONE));
		assert(!pg_pending_result(block_carrier) && !pg_effect_inference_result(&effects, clause_effects));
		struct pg_pending *returned_carrier = pg_synthesis_constant_result(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(return_clause_job)}, 1);
		assert(!complete_pending(&synthesis, pg_synthesis_pending(pg_synthesis_effect_contribution(&synthesis, &effects,
			clause_effects, no_effects, returned_carrier)), PG_SYNTHESIS_DONE));
		complete(&synthesis, pg_synthesis_effect_contribution(&synthesis, &effects,
			clause_effects, no_effects, pg_synthesis_constant_result(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(block_clause)}, 1)),
			PG_SYNTHESIS_REJECTED);
		struct pg_synthesis_structure source_type = pg_synthesis_classifier_structure(&synthesis, source_variable);
		struct pg_synthesis_structure source_term = pg_synthesis_term_structure(&synthesis, source_variable);
		complete_structure(&synthesis, source_type, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, source_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(source_type) == pg_thunk_type(typing->graph, symbolic_f));
		assert(pg_synthesis_type_structure_result(source_term) == pg_reference(typing->graph, k));
		assert(!pg_synthesis_result(source_variable));
		struct pg_synthesis_job *preserved_quote = request(&synthesis, scope, "v := &k;");
		struct pg_synthesis_structure quote_type = pg_synthesis_classifier_structure(&synthesis, preserved_quote);
		complete_structure(&synthesis, quote_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(quote_type)
			== pg_thunk_type(typing->graph, symbolic_f));
		struct pg_synthesis_job *quoted_lambda = pg_synthesis_plain_rule_inputs(&synthesis, PG_THUNK_INTRO, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(lambda)});
		struct pg_synthesis_structure quoted_type = pg_synthesis_classifier_structure(&synthesis, quoted_lambda);
		complete_structure(&synthesis, quoted_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(quoted_type) == pg_thunk_type(typing->graph, symbolic_pi));
		assert(!pg_synthesis_result(body) && !pg_synthesis_result(quoted_lambda));
		/* Body adaptation publishes its ordinary rule before effect closure;
		 * term/type projection and acceptance must share that exact rule. */
		const struct pg_evidence *empty_proof = pg_prove_empty_context(typing);
		struct pg_synthesis_job *adapted = pg_pending_job(pg_synthesis_abstract(&synthesis, empty_proof, empty_proof, (struct pg_synthesis_input){.pending = pg_synthesis_pending(quoted_lambda)}).pending);
		struct pg_synthesis_structure adapted_type = pg_synthesis_classifier_structure(&synthesis, adapted);
		struct pg_synthesis_structure adapted_term = pg_synthesis_term_structure(&synthesis, adapted);
		complete_structure(&synthesis, adapted_term, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, adapted_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(adapted_type) ==
			total_return_type(typing->graph, pg_thunk_type(typing->graph, symbolic_pi)));
		assert(!pg_synthesis_result(adapted) && !pg_effect_inference_result(&effects, equation));
		struct pg_derivation_input adapted_rule = {.rule = PG_RETURN_INTRO,
			.parameters.totality = PG_TOTALITY_TOTAL, .count = 1};
		size_t adapted_jobs = synthesis.jobs.count;
		struct pg_synthesis_job *ordinary_return = pg_synthesis_rule_inputs(&synthesis, &adapted_rule, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(quoted_lambda)}, NULL, NULL);
		assert(ordinary_return && synthesis.jobs.count == adapted_jobs);
		struct pg_synthesis_job *unchanged_body = pg_pending_job(pg_synthesis_abstract(&synthesis, empty_proof, empty_proof, (struct pg_synthesis_input){.pending = pg_synthesis_pending(lambda)}).pending);
		struct pg_synthesis_job *wrong_body_scope = pg_pending_job(pg_synthesis_abstract(&synthesis, empty_proof, empty_proof, (struct pg_synthesis_input){.pending = pg_synthesis_pending(body)}).pending);
		struct pg_synthesis_job *projected_thunk = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(thunk)}
		});
		struct pg_synthesis_job *extended = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, pg_binder(typing->graph), 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(context)},
			{.pending = pg_synthesis_pending(projected_thunk)}
		});
		struct pg_synthesis_job *outer_variable = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, k, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(extended)});
		struct pg_synthesis_structure outer_type = pg_synthesis_classifier_structure(&synthesis, outer_variable);
		complete_structure(&synthesis, outer_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(outer_type) == pg_thunk_type(typing->graph, symbolic_f));
		const struct pg_object *a = pg_binder(typing->graph), *f = pg_binder(typing->graph), *b = pg_binder(typing->graph);
		struct pg_synthesis_job *a_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, a, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(empty)},
			{.pending = pg_synthesis_pending(universe)}
		});
		struct pg_synthesis_job *a_value = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, a, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(a_context)});
		struct pg_synthesis_job *a_type = pg_synthesis_plain_rule_inputs(&synthesis, PG_TYPE_FROM_VALUE, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(a_value)});
		struct pg_synthesis_job *dependent_f = pg_synthesis_rule_inputs(&synthesis, &formation, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(a_type)}, &effects, equation);
		struct pg_synthesis_job *dependent_pi = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_FORM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(a_context)},
			{.pending = pg_synthesis_pending(dependent_f)}
		});
		struct pg_synthesis_job *function_type = pg_synthesis_plain_rule_inputs(&synthesis, PG_THUNK_TYPE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(dependent_pi)});
		struct pg_synthesis_job *f_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, f, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(empty)},
			{.pending = pg_synthesis_pending(function_type)}
		});
		struct pg_synthesis_job *argument_type = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(f_context)},
			{.pending = pg_synthesis_pending(universe)}
		});
		struct pg_synthesis_job *b_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND, b, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(f_context)},
			{.pending = pg_synthesis_pending(argument_type)}
		});
		struct pg_synthesis_job *f_value = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, f, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(b_context)});
		struct pg_synthesis_job *function = pg_synthesis_plain_rule_inputs(&synthesis, PG_FORCE_ELIM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(f_value)});
		struct pg_synthesis_job *argument = pg_synthesis_plain_rule_inputs(&synthesis, PG_VARIABLE, b, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(b_context)});
		struct pg_synthesis_job *application = pg_synthesis_plain_rule_inputs(&synthesis, PG_APP_ELIM, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(function)},
			{.pending = pg_synthesis_pending(argument)}
		});
		struct pg_synthesis_structure application_type = pg_synthesis_classifier_structure(&synthesis, application);
		struct pg_synthesis_job *normalized_application = pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, pending_input(b_context), pending_input(application)).pending);
		struct pg_synthesis_structure normalized_type = pg_synthesis_classifier_structure(&synthesis, normalized_application);
		complete_structure(&synthesis, application_type, PG_SYNTHESIS_DONE);
		const struct pg_term *symbolic_result = pg_effect_type_spine(typing->graph,
			pg_reference(typing->graph, pg_effect_equation_parameter(&effects, equation)), pg_reference(typing->graph, b));
		assert(pg_synthesis_type_structure_result(application_type) == symbolic_result);
		complete_structure(&synthesis, normalized_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(normalized_type) == symbolic_result);
		assert(!pg_synthesis_result(normalized_application));
		struct pg_synthesis_structure application_term = pg_synthesis_term_structure(&synthesis, application);
		complete_structure(&synthesis, application_term, PG_SYNTHESIS_DONE);
		const struct pg_term *expected_application = pg_application(typing->graph,
			pg_application(typing->graph, pg_reference(typing->graph, &pg_force_operation),
				pg_reference(typing->graph, f)), pg_reference(typing->graph, b));
		assert(pg_synthesis_type_structure_result(application_term) == expected_application);
		struct pg_synthesis_job *checked_application = pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(b_context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(argument)});
		assert(checked_application == pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(b_context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(argument)}));
		struct pg_synthesis_structure checked_term = pg_synthesis_term_structure(&synthesis, checked_application);
		complete_structure(&synthesis, checked_term, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(checked_term) == expected_application);
		struct pg_synthesis_structure checked_type = pg_synthesis_classifier_structure(&synthesis, checked_application);
		complete_structure(&synthesis, checked_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(checked_type) == symbolic_result);
		assert(!pg_synthesis_result(checked_application));
		struct pg_synthesis_job *pending_domain = pg_synthesis_plain_rule_inputs(&synthesis, PG_PI_DOMAIN, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(dependent_pi)});
		struct pg_synthesis_job *postcheck = pg_synthesis_expect_inputs(&synthesis,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(a_value)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending_domain)});
		struct pg_synthesis_structure postcheck_type = pg_synthesis_classifier_structure(&synthesis, postcheck);
		complete_structure(&synthesis, postcheck_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(postcheck_type) == pg_universe(typing->graph, 0));
		assert(!pg_synthesis_result(postcheck));
		struct pg_synthesis_structure postcheck_term = pg_synthesis_term_structure(&synthesis, postcheck);
		complete_structure(&synthesis, postcheck_term, PG_SYNTHESIS_DONE);
		const struct pg_term *postcheck_core = pg_reference(typing->graph, a);
		assert(pg_synthesis_type_structure_result(postcheck_term) == postcheck_core);
		assert(!pg_synthesis_result(postcheck) && !pg_synthesis_result(postcheck_term.pending));
		assert(!pg_synthesis_result(application) && !pg_synthesis_result(argument));
		struct pg_synthesis_job *late_contribution = pg_synthesis_effect_contribution(&synthesis,
			&effects, masked, no_effects, pg_synthesis_pending(derived_carrier));
		pg_effect_inference_seal(&effects);
		for (unsigned steps = 0; pg_synthesis_status(lambda) == PG_SYNTHESIS_PENDING; ++steps) {
			assert(steps < 1000);
			pg_synthesis_advance(&synthesis, chunk);
		}
		assert(pg_synthesis_status(lambda) == PG_SYNTHESIS_DONE);
		for (size_t i = 0; i < 2; ++i) {
			const struct pg_evidence *proof = complete(&synthesis, opaque_lambdas[i],
				i ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
			if (proof) assert(pg_evidence_subject(proof)->core == opaque_cores[i]);
			assert(pg_synthesis_type_structure_result(opaque_shapes[i]) == opaque_cores[i]);
		}
		complete_structure(&synthesis, opaque_type, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(opaque_type) == pg_evidence_subject(pg_synthesis_result(opaque_pi))->core);
		const struct pg_evidence *adapted_proof = complete(&synthesis, adapted, PG_SYNTHESIS_DONE);
		assert(adapted_proof == complete(&synthesis, ordinary_return, PG_SYNTHESIS_DONE));
		assert(pg_evidence_subject(adapted_proof)->core == pg_synthesis_type_structure_result(adapted_term));
		assert(complete(&synthesis, unchanged_body, PG_SYNTHESIS_DONE) == pg_synthesis_result(lambda));
		complete(&synthesis, wrong_body_scope, PG_SYNTHESIS_REJECTED);
		assert(pg_effect_inference_result(&effects, collected) == row);
		assert(pg_effect_inference_result(&effects, masked) == no_effects);
		assert(pg_effect_inference_result(&effects, joined_target) == other_row);
		const struct pg_effect_row *request_final_row = pg_effect_union(typing->graph, row, request_row);
		assert(pg_effect_inference_result(&effects, request_target) == request_final_row);
		const struct pg_evidence *request_proof = complete(&synthesis, request_job, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(request_proof)->core == request_core);
		const struct pg_evidence *request_lambda_proof = complete(&synthesis, request_lambda, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(request_lambda_proof)->core == pg_synthesis_type_structure_result(request_lambda_term));
		assert(pg_evidence_classifier(request_proof) == pg_effect_type(typing->graph, request_final_row,
			pg_universe(typing->graph, 0)));
		assert(!complete(&synthesis, invalid_request, PG_SYNTHESIS_REJECTED));
		assert(contribution == pg_synthesis_effect_contribution(&synthesis,
			&effects, collected, no_effects, pg_synthesis_pending(derived_carrier)));
		assert(!complete(&synthesis, contribution, PG_SYNTHESIS_DONE));
		complete(&synthesis, late_contribution, PG_SYNTHESIS_REJECTED);
		same_judgement(complete(&synthesis, continuation, PG_SYNTHESIS_DONE), pg_synthesis_result(lambda));
		const struct pg_evidence *expected_context = pg_prove_context_extension(typing,
			pg_synthesis_result(empty), k, pg_synthesis_result(thunk));
		assert(pg_synthesis_result(context) == expected_context);
		const struct pg_evidence *handler_context_proof = complete(&synthesis, handler_context, PG_SYNTHESIS_DONE);
		const struct pg_context *handler_scope = pg_evidence_context(handler_context_proof);
		assert(handler_scope->binder == context_resume && handler_scope->parent->binder == context_payload);
		assert(handler_scope->parent->parent == pg_evidence_context(expected_context));
		assert(handler_scope->parent->declared_type == pg_evidence_subject(signature)->core);
		assert(handler_scope->declared_type == pg_thunk_type(typing->graph,
			pg_pi(typing->graph, pg_evidence_subject(signature)->core, context_response,
				pg_evidence_subject(pg_synthesis_result(open_carrier))->core)));
		assert(handler_context == pg_synthesis_handler_context(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)},
			pending_input(universe), pending_input(universe), context_payload, context_resume, context_response));
		complete(&synthesis, invalid_handler_context, PG_SYNTHESIS_REJECTED);
		const struct pg_evidence *open_handler_proof = complete(&synthesis, open_handler, PG_SYNTHESIS_DONE);
		const struct pg_evidence *explicit_proof = complete(&synthesis, explicit_handler, PG_SYNTHESIS_DONE);
		same_judgement(complete(&synthesis, handler_alias, PG_SYNTHESIS_DONE), explicit_proof);
		assert(pg_evidence_subject(explicit_proof)->core == pg_synthesis_type_structure_result(explicit_term));
		assert(explicit_handler == pg_synthesis_handler(&synthesis, explicit_scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(open_carrier)}, explicit_definition.expression));
		assert(pg_evidence_subject(open_handler_proof)->core == pg_synthesis_type_structure_result(open_handler_term));
		assert(pg_evidence_subject(complete(&synthesis, multiple_source, PG_SYNTHESIS_DONE))->core
			== pg_synthesis_type_structure_result(multiple_source_term));
		const struct pg_evidence *raw_handler_proof = complete(&synthesis, raw_handler, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(raw_handler_proof)->core == pg_synthesis_type_structure_result(raw_handler_term));
		assert(pg_evidence_subject(complete(&synthesis, multiple_handler, PG_SYNTHESIS_DONE))->core
			== pg_synthesis_type_structure_result(multiple_term));
		assert(pg_evidence_subject(complete(&synthesis, raw_widening, PG_SYNTHESIS_DONE))->core
			== pg_synthesis_type_structure_result(raw_widening_term));
		assert(!complete(&synthesis, invalid_handler, PG_SYNTHESIS_REJECTED));
		assert(pg_evidence_classifier(raw_handler_proof) == pg_evidence_subject(pg_synthesis_result(open_carrier))->core);
		assert(pg_evidence_classifier(complete(&synthesis, raw_widening, PG_SYNTHESIS_DONE)) == pg_evidence_classifier(raw_handler_proof));
		for (size_t i = 0; i < 2; ++i) assert(complete(&synthesis, carrier_lambdas[i], PG_SYNTHESIS_DONE));
		assert(pg_evidence_context(open_handler_proof) == pg_evidence_context(expected_context));
		assert(pg_evidence_classifier(open_handler_proof) == pg_effect_type(typing->graph, no_effects, handler_value));
		const struct pg_evidence *return_proof = complete(&synthesis, return_clause_job, PG_SYNTHESIS_DONE);
		const struct pg_evidence *source_return_proof = complete(&synthesis, source_return_handler, PG_SYNTHESIS_DONE);
		assert(pg_evidence_classifier(source_return_proof) == pg_computation_type(typing->graph, PG_TOTALITY_TOTAL, no_effects,
			pg_evidence_subject(pg_synthesis_result(thunk))->core));
		const struct pg_evidence *returned_thunk = pg_prove_return_value(typing,
			normalize(&synthesis, expected_context, source_return_proof));
		assert(returned_thunk && pg_evidence_subject(returned_thunk)->core == pg_reference(typing->graph, k));
		assert(complete(&synthesis, pending_op_name, PG_SYNTHESIS_DONE));
		assert(pg_synthesis_operation_declaration(pending_op_name) == pending_op);
		same_judgement(complete(&synthesis, open_carrier, PG_SYNTHESIS_DONE),
			pg_prove_projection(typing, pg_synthesis_result(context), pg_synthesis_result(carrier)));
		const struct pg_evidence *op_proof = complete(&synthesis, op_clause, PG_SYNTHESIS_DONE);
		same_judgement(complete(&synthesis, open_clause, PG_SYNTHESIS_DONE),
			pg_prove_projection(typing, pg_synthesis_result(context), op_proof));
		const struct pg_evidence *block_clause_proof = complete(&synthesis, block_clause, PG_SYNTHESIS_DONE);
		assert(pg_pi_view(pg_evidence_classifier(block_clause_proof), &block_domain, &block_binder, &block_resume));
		assert(pg_pi_view(block_resume, &block_domain, &block_binder, &block_result));
		assert(block_result == pg_effect_type(typing->graph, row, sequence_result));
		assert(pg_effect_inference_result(&effects, clause_effects) == row);
		assert(pg_evidence_subject(complete_pending(&synthesis, block_carrier, PG_SYNTHESIS_DONE))->core == block_result);
		const struct pg_evidence *block_proof = complete(&synthesis, single_block, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(block_proof)->core == pg_synthesis_type_structure_result(single_block_term));
		const struct pg_evidence *multi_block = complete(&synthesis, pending_block, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(multi_block)->core == pg_synthesis_type_structure_result(pending_block_term));
		same_judgement(complete(&synthesis, pg_synthesis_nf(&synthesis, pg_synthesis_result(context), multi_block), PG_SYNTHESIS_DONE), block_proof);
		const struct pg_evidence *sequence_proof = complete(&synthesis, sequence, PG_SYNTHESIS_DONE);
		assert(pg_effect_inference_result(&effects, sequence_effects) == row);
		assert(complete(&synthesis, source_sequence, PG_SYNTHESIS_DONE) == sequence_proof);
		complete(&synthesis, wrong_sequence_context, PG_SYNTHESIS_REJECTED);
		complete(&synthesis, pg_synthesis_sequence(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_variable)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_function)}), PG_SYNTHESIS_REJECTED);
		complete(&synthesis, pg_synthesis_sequence(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(codomain)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(result_function)}), PG_SYNTHESIS_REJECTED);
		assert(pg_evidence_subject(sequence_proof)->core == pg_synthesis_type_structure_result(sequence_term));
		assert(pg_evidence_classifier(sequence_proof) == pg_effect_type(typing->graph, row, pg_universe(typing->graph, 0)));
		complete(&synthesis, invalid_sequence, PG_SYNTHESIS_REJECTED);
		complete(&synthesis, wrong_fold_domain, PG_SYNTHESIS_REJECTED);
		same_judgement(complete(&synthesis, derived_carrier, PG_SYNTHESIS_DONE),
			complete(&synthesis, carrier, PG_SYNTHESIS_DONE));
		assert(pg_evidence_subject(op_proof)->core == pg_synthesis_type_structure_result(op_term));
		const struct pg_object *accepted_payload, *accepted_resume;
		assert(pg_pi_view(pg_evidence_classifier(op_proof), &payload_domain, &accepted_payload, &resume_pi));
		assert(pg_pi_view(resume_pi, &resume_domain, &accepted_resume, &clause_result));
		assert(accepted_payload == payload_binder && accepted_resume == resume_binder);
		assert(pg_thunk_type_view(resume_domain, &resume_function));
		assert(pg_pi_view(resume_function, &response_domain, &response_binder, &response_result));
		assert(response_result == pg_effect_type(typing->graph, row, response_domain));
		assert(pg_evidence_classifier(return_proof) == pg_synthesis_type_structure_result(return_clause_type));
		const struct pg_evidence *result_proof = complete(&synthesis, result_variable, PG_SYNTHESIS_DONE);
		const struct pg_evidence *map_proof = complete(&synthesis, pending_map, PG_SYNTHESIS_DONE);
		const struct pg_evidence *map_image = complete(&synthesis, source_variable, PG_SYNTHESIS_DONE);
		assert(pg_evidence_rule(map_proof) == PG_CONTEXT_SUBSTITUTION);
		assert(pg_evidence_premise(map_proof, 0) == expected_context && pg_evidence_premise(map_proof, 1) == expected_context);
		const struct pg_evidence *checked_image = pg_substitution_image_at(typing, map_proof, 0);
		same_judgement(checked_image, map_image);
		assert(map_proof == pg_prove_substitution(typing, expected_context, expected_context, 1, &checked_image));
		assert(map_proof == complete(&synthesis,
			pg_synthesis_substitution(&synthesis, checked_input(expected_context), checked_input(expected_context), 1, pending_images), PG_SYNTHESIS_DONE));
		complete(&synthesis, wrong_arity_map, PG_SYNTHESIS_REJECTED);
		const struct pg_evidence *computed_proof = complete(&synthesis, computed_argument, PG_SYNTHESIS_DONE);
		const struct pg_evidence *function_proof = complete(&synthesis, computed_function, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, computed_function_core, PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(function_proof)->core == pg_synthesis_type_structure_result(computed_function_core));
		assert(pg_evidence_classifier(computed_proof) == total_return_type(typing->graph, computed_value));
		const struct pg_evidence *computed_normal = normalize(&synthesis, pg_synthesis_result(result_context), computed_proof);
		assert(pg_evidence_subject(computed_normal)->core == pg_evidence_subject(pg_prove_return(typing, result_proof))->core);
		assert(pg_evidence_subject(result_proof)->core == pg_reference(typing->graph, result_binder));
		assert(pg_evidence_classifier(result_proof) == pg_universe(typing->graph, 0));
		assert(pg_evidence_rule(result_proof) == PG_VARIABLE);
		assert(pg_evidence_context(pg_synthesis_result(result_context))->parent == pg_evidence_context(expected_context));
		complete(&synthesis, pg_synthesis_result_context(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(context)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(variable)},
			pg_binder(typing->graph)), PG_SYNTHESIS_REJECTED);
		complete(&synthesis, outer_variable, PG_SYNTHESIS_DONE);
		same_judgement(complete(&synthesis, preserved_quote, PG_SYNTHESIS_DONE), map_image);
		const struct pg_evidence *applied = complete(&synthesis, application, PG_SYNTHESIS_DONE);
		/* The candidate classifier does not erase a context mismatch. */
		complete(&synthesis, postcheck, PG_SYNTHESIS_REJECTED);
		assert(structure_same(pg_synthesis_term_structure(&synthesis, postcheck), postcheck_term));
		assert(pg_synthesis_type_structure_result(postcheck_term) == postcheck_core);
		assert(!pg_synthesis_result(postcheck_term.pending));
		assert(pg_evidence_subject(applied)->core == expected_application);
		const struct pg_evidence *checked = complete(&synthesis, checked_application, PG_SYNTHESIS_DONE);
		same_judgement(checked, applied);
		assert(pg_evidence_subject(checked)->core == expected_application);
		assert(pg_evidence_rule(pg_evidence_for_subject(typing,
			pg_evidence_subject(checked)->operands[1], NULL)) == PG_TYPE_CONVERSION);
		assert(pg_evidence_classifier(applied) == pg_effect_type(typing->graph, row, pg_reference(typing->graph, b)));
		assert(complete(&synthesis, source_variable, PG_SYNTHESIS_DONE) == pg_synthesis_result(variable));
		complete(&synthesis, source_lambda, PG_SYNTHESIS_DONE);
		assert(pg_evidence_classifier(complete(&synthesis, nested_source, PG_SYNTHESIS_DONE))
			== pg_synthesis_type_structure_result(nested_type));
		assert(pg_evidence_subject(pg_synthesis_result(nested_source))->core == expected_nested);
		assert(pg_evidence_classifier(complete(&synthesis, bound_x, PG_SYNTHESIS_DONE)) == pg_universe(typing->graph, 0));
		assert(pg_evidence_classifier(complete(&synthesis, bound_y, PG_SYNTHESIS_DONE)) == x_term);
		const struct pg_evidence *quoted = complete(&synthesis, source_quote, PG_SYNTHESIS_DONE);
		assert(pg_evidence_rule(quoted) == PG_THUNK_INTRO);
		assert(pg_evidence_classifier(quoted) == pg_thunk_type(typing->graph,
			pg_evidence_subject(quoted)->operands[0]->classifier));
		same_judgement(complete(&synthesis, request(&synthesis, scope, "v := &k;"), PG_SYNTHESIS_DONE), map_image);
		const struct pg_source_scope *bad_scope = pg_synthesis_bind(&synthesis, root, name,
			pg_binder(typing->graph), pending_input(context));
		complete(&synthesis, request(&synthesis, bad_scope, "v := k;"), PG_SYNTHESIS_REJECTED);
		const struct pg_source_scope *bad_handler_scope = pg_synthesis_name(&synthesis, bad_scope, op_name,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_operation(&synthesis, pending_op))});
		complete(&synthesis, request(&synthesis, bad_handler_scope,
			"h := (@) @Op req resume => resume req @#return x => x;"), PG_SYNTHESIS_REJECTED);
		bad_scope = pg_synthesis_bind(&synthesis, scope, name, k, pending_input(context));
		complete(&synthesis, request(&synthesis, bad_scope, "v := k;"), PG_SYNTHESIS_REJECTED);
		assert(pg_evidence_subject(pg_synthesis_result(variable))->core == pg_reference(typing->graph, k));
		const struct pg_effect_row *actual;
		const struct pg_term *value;
		assert(pg_effect_type_view(pg_evidence_classifier(pg_synthesis_result(body)), &actual, &value));
		assert(actual == row && value == pg_universe(typing->graph, 0));
		assert(pg_synthesis_result(lambda) == pg_prove_lambda(typing, pg_synthesis_result(pi), pg_synthesis_result(body)));
		complete(&synthesis, projected_value, PG_SYNTHESIS_DONE);
		complete_structure(&synthesis, not_a_type, PG_SYNTHESIS_UNSUPPORTED);
		struct pg_binding_value image = {pg_effect_equation_parameter(&effects, equation),
			pg_effect_reference(typing->graph, row)};
		/* Capture-avoiding substitution freshens the Pi binder. */
		assert(pg_alpha_equal(pg_term_substitute(typing->graph, symbolic_pi, 1, &image),
			pg_evidence_subject(pg_synthesis_result(pi))->core) == 1);
		assert(pg_synthesis_type_structure_result(structure) == symbolic_pi);
		/* A fresh query on an accepted producer reads typed data, not the
		 * pre-closure recipe. Existing symbolic snapshots stay immutable. */
		struct pg_synthesis_job *late = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(empty)},
			{.pending = pg_synthesis_pending(pi)}
		});
		const struct pg_evidence *late_proof = complete(&synthesis, late, PG_SYNTHESIS_DONE);
		struct pg_synthesis_structure late_shape = pg_synthesis_type_structure(&synthesis, late);
		complete_structure(&synthesis, late_shape, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(late_shape) == pg_evidence_subject(late_proof)->core);
		assert(pg_alpha_equal(pg_term_substitute(typing->graph, symbolic_pi, 1, &image),
			pg_synthesis_type_structure_result(late_shape)) == 1);
		assert(pg_synthesis_type_structure_result(structure) == symbolic_pi);
		struct pg_synthesis_job *late_lambda = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, (struct pg_synthesis_input[]){
			{.pending = pg_synthesis_pending(empty)},
			{.pending = pg_synthesis_pending(lambda)}
		});
		const struct pg_evidence *projected_lambda = complete(&synthesis, late_lambda, PG_SYNTHESIS_DONE);
		struct pg_synthesis_structure late_classifier = pg_synthesis_classifier_structure(&synthesis, late_lambda);
		complete_structure(&synthesis, late_classifier, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(late_classifier) == pg_evidence_classifier(projected_lambda));
		assert(pg_synthesis_type_structure_result(lambda_classifier) == symbolic_pi);
		assert(pg_synthesis_type_structure_result(late_classifier) != symbolic_pi);
		assert(pg_alpha_equal(pg_term_substitute(typing->graph, symbolic_pi, 1, &image),
			pg_synthesis_type_structure_result(late_classifier)) == 1);
		assert(structure_same(pg_synthesis_classifier_structure(&synthesis, late_lambda), late_classifier));
		const struct pg_evidence *formation_proof = complete_pending(&synthesis, callable_formation, PG_SYNTHESIS_DONE);
		assert(callable_formation == pg_synthesis_classifier_in(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(lambda)}));
		assert(structure_same(pg_synthesis_type_structure_input(&synthesis, (struct pg_synthesis_input){.pending = callable_formation}), formation_shape));
		assert(pg_synthesis_type_structure_result(formation_shape) == symbolic_pi);
		struct pg_pending *late_formation = pg_synthesis_classifier_in(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(empty)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(late_lambda)});
		const struct pg_evidence *late_formation_proof = complete_pending(&synthesis, late_formation, PG_SYNTHESIS_DONE);
		same_judgement(formation_proof, late_formation_proof);
		struct pg_synthesis_structure late_formation_shape = pg_synthesis_type_structure_input(&synthesis, (struct pg_synthesis_input){.pending = late_formation});
		complete_structure(&synthesis, late_formation_shape, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(late_formation_shape) == pg_evidence_subject(late_formation_proof)->core);
		complete(&synthesis, result_context, PG_SYNTHESIS_DONE);
		struct pg_synthesis_job *invalid = pg_synthesis_plain_rule_inputs(&synthesis, PG_THUNK_TYPE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(universe)});
		struct pg_synthesis_structure invalid_structure = pg_synthesis_type_structure(&synthesis, invalid);
		complete_structure(&synthesis, invalid_structure, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(invalid_structure)
			== pg_thunk_type(typing->graph, pg_universe(typing->graph, 0)));
		complete(&synthesis, invalid, PG_SYNTHESIS_REJECTED);
		pg_synthesis_destroy(&synthesis);
		pg_effect_inference_destroy(&effects);
		pg_whnf_work_destroy(&normalization);
	}
	puts("pending contexts: effect-dependent U/F, stable binders and ordinary Lambda derivations passed");
}

static void effect_expectations(struct pg_typing *typing)
{
	static const struct pg_object_class label_class = {"effect-expectation"};
	static const struct pg_object label = {PG_SEMANTIC_OBJECT, &label_class};
	const struct pg_object *labels[] = {&label};
	const struct pg_effect_row *row = pg_effect_row(typing->graph, 1, labels);
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const struct pg_evidence *u0 = pg_prove_universe(typing, context, 0);
	const struct pg_evidence *u1 = pg_prove_universe(typing, context, 1);
	const struct pg_evidence *returned = pg_prove_return(typing, pg_prove_type_value(typing, u0));
	const struct pg_evidence *target = pg_prove_effect_type(typing, row, u1);
	struct pg_synthesis_job *producer = pg_synthesis_normalize(&synthesis, context, returned);
	struct pg_synthesis_input type = checked_input(target);
	struct pg_synthesis_job *check = pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, type);
	assert(check && !pg_synthesis_result(check) && !pg_synthesis_result(producer));
	const struct pg_evidence *result = complete(&synthesis, check, PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(result) == PG_EFFECT_SUBSUMPTION);
	assert(pg_evidence_subject(result)->core == pg_evidence_subject(returned)->core);
	assert(pg_evidence_classifier(result) == pg_evidence_subject(target)->core);
	assert(pg_evidence_classifier(pg_synthesis_result(producer)) == pg_evidence_classifier(returned));
	assert(pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, type) == check);
	struct pg_conversion conversion;
	assert(!pg_conversion_init(&conversion, &work, pg_evidence_classifier(returned), pg_evidence_classifier(result)));
	assert(pg_conversion_advance(&conversion, 1000) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&conversion);
	const struct pg_evidence *pure_type = pg_prove_return_type(typing, u1);
	complete(&synthesis, pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = result}, (struct pg_synthesis_input){.checked = pure_type}), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *wrong = pg_prove_effect_type(typing, row, u0);
	complete(&synthesis, pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)}, (struct pg_synthesis_input){.checked = wrong}), PG_SYNTHESIS_REJECTED);
	const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, pg_synthesis_root(&synthesis),
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="M", .length=1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)});
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="T", .length=1}, type);
	assert(scope);
	const char *assertion_source = "checked := M :: T;";
	struct pg_parser assertion_parser;
	struct pg_definition assertion_definition;
	pg_parser_init(&assertion_parser, typing->graph, assertion_source, strlen(assertion_source));
	assert(pg_parser_next(&assertion_parser, &assertion_definition) == 1);
	struct pg_synthesis_job *assertion = pg_synthesis_request(&synthesis, scope, assertion_definition.expression);
	const struct pg_source_scope *assertion_scope = NULL;
	struct pg_synthesis_input assertion_term, assertion_type;
	assert(assertion && !pg_synthesis_source_expect_input(&synthesis, assertion,
		&assertion_scope, &assertion_term, &assertion_type));
	assert(assertion_scope == scope);
	assert(assertion == pg_synthesis_source_expect(&synthesis, scope, assertion_term, assertion_type));
	size_t requests = synthesis.jobs.count;
	assert(pg_synthesis_request(&synthesis, scope, assertion_definition.expression) == assertion);
	assert(requests == synthesis.jobs.count);
	pg_synthesis_advance(&synthesis, 0);
	assert(!pg_synthesis_result(assertion));
	const struct pg_evidence *surface = complete(&synthesis, assertion, PG_SYNTHESIS_DONE);
	assert(!assertion->result);
	same_judgement(surface, result);
	const struct pg_source_scope *wrong_scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Wrong", .length = 5}, checked_input(wrong));
	assert(wrong_scope);
	complete(&synthesis, request(&synthesis, wrong_scope, "checked := M :: Wrong;"), PG_SYNTHESIS_REJECTED);
	assert(pg_evidence_classifier(pg_synthesis_result(producer)) == pg_evidence_classifier(returned));
	const struct pg_operation_declaration *operation = pg_operation_declaration(typing, u1, u1);
	{
		const struct pg_object *binder = pg_binder(typing->graph);
		const struct pg_evidence *extended = pg_prove_context_extension(typing, context, binder, u1);
		const struct pg_evidence *body = pg_prove_return(typing, pg_prove_variable(typing, extended, binder));
		const struct pg_evidence *continuation = pg_prove_abstract(typing, context, extended, body);
		const struct pg_evidence *payload = pg_prove_type_value(typing, u0);
		struct pg_synthesis_input premises[] = {{.checked = u1}, {.checked = u1},
			{.checked = payload}, {.checked = continuation}};
		struct pg_derivation_input input = {.rule = PG_REQUEST_INTRO, .count = 4, .parameters.operation_label = pg_operation_label(operation)};
		struct pg_synthesis_job *first = pg_synthesis_rule_inputs(&synthesis, &input, premises, NULL, NULL);
		assert(first == pg_synthesis_rule_inputs(&synthesis, &input, premises, NULL, NULL));
		input.parameters.operation_label = pg_operation_label_create(typing->graph,
			pg_evidence_subject(u1)->core, pg_evidence_subject(u1)->core);
		struct pg_synthesis_job *second = pg_synthesis_rule_inputs(&synthesis, &input, premises, NULL, NULL);
		assert(first && second && first != second);
		const struct pg_evidence *first_result = complete(&synthesis, first, PG_SYNTHESIS_DONE);
		const struct pg_evidence *second_result = complete(&synthesis, second, PG_SYNTHESIS_DONE);
		assert(pg_evidence_request_declaration(first_result) == operation);
		assert(pg_operation_label(pg_evidence_request_declaration(second_result)) == input.parameters.operation_label);
		assert(pg_evidence_subject(first_result)->core != pg_evidence_subject(second_result)->core);
	}
	size_t term_count = typing->graph->terms.count, proof_count = typing->proofs.count;
	size_t job_count = synthesis.jobs.count;
	struct pg_synthesis_job *operation_job = pg_synthesis_operation(&synthesis, operation);
	assert(operation_job && !pg_synthesis_result(operation_job));
	assert(synthesis.jobs.count == job_count + 1);
	struct pg_operation_input direct_signature;
	assert(!pg_synthesis_operation_input(&synthesis, operation_job, &direct_signature));
	assert(direct_signature.payload.checked == pg_operation_payload_type(operation) && !direct_signature.payload.pending);
	assert(direct_signature.response.checked == pg_operation_response_type(operation) && !direct_signature.response.pending);
	assert(operation_job == pg_synthesis_operation_request(&synthesis, direct_signature.label,
		direct_signature.payload, direct_signature.response));
	job_count = synthesis.jobs.count;
	struct pg_synthesis_input invalid_signature[] = {{0}, {u1, pg_synthesis_pending(operation_job)}};
	for (size_t i = 0; i < 2; ++i) {
		assert(!pg_synthesis_operation_request(&synthesis, direct_signature.label, invalid_signature[i], direct_signature.response));
		assert(!pg_synthesis_operation_request(&synthesis, direct_signature.label, direct_signature.payload, invalid_signature[i]));
	}
	assert(synthesis.jobs.count == job_count);
	struct pg_synthesis_projection operation_view = pg_synthesis_work_project(operation_job);
	assert(operation_view.preparing && !operation_view.rule);
	borrowed_result(operation_job, NULL);
	uint64_t operation_steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == operation_steps && !pg_synthesis_result(operation_job));
	for (size_t i = 0; i < 16; ++i) {
		assert(pg_synthesis_operation_origin(operation_job) == operation_job);
		assert(pg_synthesis_operation_declaration(operation_job) == operation);
	}
	assert(synthesis.jobs.count == job_count && synthesis.steps == operation_steps);
	assert(pg_synthesis_status(operation_job) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_operation(&synthesis, operation) == operation_job);
	assert(!pg_synthesis_operation(&synthesis, NULL));
	assert(typing->graph->terms.count == term_count && typing->proofs.count == proof_count);
	for (size_t steps = 0; !pg_synthesis_dependency(operation_job); ++steps) {
		assert(steps < 1000);
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(!pg_synthesis_result(operation_job));
	const struct pg_synthesis_job *operation_body = pg_synthesis_dependency(operation_job);
	assert(operation_body && !pg_synthesis_result(operation_body));
	operation_view = pg_synthesis_work_project(operation_job);
	assert(!operation_view.preparing && operation_view.rule == operation_body);
	borrowed_result(operation_job, NULL);
	struct pg_synthesis_structure operation_term = pg_synthesis_term_structure(&synthesis, operation_job);
	struct pg_synthesis_structure operation_type = pg_synthesis_classifier_structure(&synthesis, operation_job);
	assert(pg_synthesis_structure_valid(operation_term) && pg_synthesis_structure_valid(operation_type));
	term_count = typing->graph->terms.count;
	assert(pg_synthesis_operation(&synthesis, operation) == operation_job);
	assert(pg_synthesis_dependency(operation_job) == operation_body);
	assert(typing->graph->terms.count == term_count);
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Op", .length=2}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(operation_job)});
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Alias", .length=5}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(operation_job)});
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Arg", .length=3}, (struct pg_synthesis_input){.checked = pg_prove_type_value(typing, u0)});
	assert(scope);
	const char *calls[] = {"called := Op Arg;", "called := Alias Arg;", "called := {x := Op Arg; x;};",
		"called := (Op Arg) @#return x => x;"};
	for (size_t i = 0; i < sizeof(calls) / sizeof(*calls); ++i) {
		const struct pg_evidence *call = complete(&synthesis, request(&synthesis, scope, calls[i]), PG_SYNTHESIS_DONE);
		const struct pg_effect_row *effects;
		const struct pg_term *response;
		assert(total_effect_type_view(pg_evidence_classifier(call), &effects, &response));
		assert(pg_effect_count(effects) == 1 && pg_effect_contains(effects, pg_operation_label(operation)) == 1);
		const struct pg_evidence *normal = normalize(&synthesis, context, call);
		const struct pg_object *operation_label;
		const struct pg_term *payload, *continuation;
		assert(pg_computation_request_view(pg_evidence_subject(normal)->core, &operation_label, &payload, &continuation));
		assert(operation_label == pg_operation_label(operation));
		assert(payload == pg_evidence_subject(u0)->core);
	}
	assert(pg_synthesis_operation(&synthesis, operation) == operation_job);
	const struct pg_evidence *operation_function = pg_synthesis_result(operation_job);
	assert(operation_function);
	borrowed_result(operation_job, operation_function);
	assert(forwarded_output(operation_job).pending == pg_synthesis_pending(operation_view.rule));
	complete_structure(&synthesis, operation_term, PG_SYNTHESIS_DONE);
	complete_structure(&synthesis, operation_type, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_type_structure_result(operation_term) == pg_evidence_subject(operation_function)->core);
	assert(pg_synthesis_type_structure_result(operation_type) == pg_evidence_classifier(operation_function));
	struct pg_operation_input wrong_owner;
	assert(pg_synthesis_operation_input(&synthesis, operation_term.pending, &wrong_owner));
	assert(pg_synthesis_operation_input(&synthesis, NULL, &wrong_owner));
	const struct pg_evidence *source_alias = complete(&synthesis,
		request(&synthesis, scope, "alias := Op;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(source_alias)->core == pg_evidence_subject(operation_function)->core);
	term_count = typing->graph->terms.count;
	proof_count = typing->proofs.count;
	assert(complete(&synthesis, pg_synthesis_operation(&synthesis, operation), PG_SYNTHESIS_DONE) == operation_function);
	assert(typing->graph->terms.count == term_count && typing->proofs.count == proof_count);
	assert(complete(&synthesis, operation_job, PG_SYNTHESIS_DONE) == operation_function);
	assert(pg_synthesis_operation_declaration(operation_job) == operation);
	struct pg_operation_input allocation;
	assert(!pg_synthesis_operation_input(&synthesis, operation_job, &allocation) && allocation.allocation);
	for (unsigned mode = 0; mode < 3; ++mode) {
		struct pg_synthesis restored;
		assert(!pg_synthesis_init(&restored, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_derivation_input projection = {.rule = PG_CONTEXT_PROJECTION, .count = 2};
		struct pg_synthesis_job *payload = pg_synthesis_rule_inputs(&restored, &projection,
			(struct pg_synthesis_input[]){checked_input(context), checked_input(mode == 2 ? u0 : pg_operation_payload_type(operation))}, NULL, NULL);
		struct pg_synthesis_job *response = pg_synthesis_rule_inputs(&restored, &projection,
			(struct pg_synthesis_input[]){checked_input(context), checked_input(pg_operation_response_type(operation))}, NULL, NULL);
		assert(payload && response && !pg_synthesis_result(payload) && !pg_synthesis_result(response));
		const struct pg_context *end = allocation.allocation;
		if (mode == 1) end = pg_context_bind(typing, end->parent, end->binder, pg_universe(typing->graph, 0), PG_JUDGEMENT_VALUE);
		size_t before_invalid = restored.jobs.count;
		assert(!pg_synthesis_operation_at(&restored, allocation.label, pending_input(payload), pending_input(response), end->parent));
		assert(restored.jobs.count == before_invalid);
		struct pg_synthesis_job *rebuilt = pg_synthesis_operation_at(&restored, allocation.label, pending_input(payload), pending_input(response), end);
		assert(rebuilt && rebuilt == pg_synthesis_operation_request(&restored, allocation.label, pending_input(payload), pending_input(response)));
		assert(rebuilt == pg_synthesis_operation_at(&restored, allocation.label, pending_input(payload), pending_input(response), end));
		struct pg_operation_input signature;
		assert(!pg_synthesis_operation_input(&restored, pg_synthesis_operation_origin(rebuilt), &signature));
		assert(signature.label == allocation.label && signature.payload.pending == pg_synthesis_pending(payload) && signature.response.pending == pg_synthesis_pending(response));
		assert(!signature.payload.checked && !signature.response.checked);
		assert(!restored.steps && !pg_synthesis_operation_declaration(rebuilt));
		assert(!pg_synthesis_input_result(signature.payload) && !pg_synthesis_input_result(signature.response));
		assert(pg_synthesis_operation_input(&synthesis, pg_synthesis_operation_origin(rebuilt), &signature));
		size_t jobs = restored.jobs.count, terms = typing->graph->terms.count, proofs = typing->proofs.count;
		pg_synthesis_advance(&restored, 0);
		assert(!restored.steps && restored.jobs.count == jobs);
		assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
		while (pg_synthesis_status(rebuilt) == PG_SYNTHESIS_PENDING) {
			assert(restored.steps < 10000);
			pg_synthesis_advance(&restored, mode & 1 ? 64 : 1);
		}
		const struct pg_evidence *result = complete(&restored, rebuilt,
			mode == 2 ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
		if (result) assert(pg_evidence_subject(result)->core == pg_evidence_subject(operation_function)->core);
		if (mode == 2) assert(pg_synthesis_operation_input(&restored, pg_synthesis_operation_origin(rebuilt), &signature));
		else {
			assert(!pg_synthesis_operation_input(&restored, pg_synthesis_operation_origin(rebuilt), &signature));
			assert(signature.payload.pending == pg_synthesis_pending(payload) && signature.response.pending == pg_synthesis_pending(response));
			assert(!signature.payload.checked && !signature.response.checked);
			assert(pg_synthesis_result(payload) == pg_operation_payload_type(pg_synthesis_operation_declaration(rebuilt)));
		}
		const struct pg_context *different = pg_context_bind(typing, end->parent, pg_binder(typing->graph), end->declared_type, PG_JUDGEMENT_VALUE);
		assert(!pg_synthesis_operation_at(&restored, allocation.label, pending_input(payload), pending_input(response), different));
		assert(!pg_synthesis_operation_request(&restored, pg_binder(typing->graph), pending_input(payload), pending_input(response)));
		jobs = restored.jobs.count; terms = typing->graph->terms.count; proofs = typing->proofs.count;
		for (size_t i = 0; i < 16; ++i) {
			assert(pg_synthesis_operation_request(&restored, allocation.label, pending_input(payload), pending_input(response)) == rebuilt);
			assert(pg_synthesis_operation_origin(rebuilt) == (mode == 2 ? NULL : rebuilt));
		}
		assert(restored.jobs.count == jobs && typing->graph->terms.count == terms && typing->proofs.count == proofs);
		pg_synthesis_destroy(&restored);
	}
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Signature", .length=9},
		(struct pg_synthesis_input){.checked = pg_prove_classifier(typing, context, operation_function)});
	const char *aliases[] = {"alias := Op;", "alias := &Alias;", "alias := Op :: Signature;"};
	for (size_t i = 0; i < sizeof(aliases) / sizeof(*aliases); ++i) {
		struct pg_synthesis_job *alias = request(&synthesis, scope, aliases[i]);
		assert(alias && pg_synthesis_status(alias) == PG_SYNTHESIS_PENDING);
		const struct pg_operation_declaration *structural = pg_synthesis_operation_declaration(alias);
		assert(!structural || structural == operation);
		assert(complete(&synthesis, alias, PG_SYNTHESIS_DONE));
		job_count = synthesis.jobs.count;
		operation_steps = synthesis.steps;
		for (size_t n = 0; n < 16; ++n) assert(pg_synthesis_operation_declaration(alias) == operation);
		assert(synthesis.jobs.count == job_count && synthesis.steps == operation_steps);
	}
	struct pg_synthesis_job *module_alias = program(&synthesis, scope, "{{copy := &Op;}}.copy;");
	complete(&synthesis, module_alias, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_operation_declaration(module_alias) == operation);
	const char *not_labels[] = {"not_label := Op Arg;", "not_label := & (\\x:@ => x);",
		"not_label := Missing;", "not_label := Op :: Arg;"};
	for (size_t i = 0; i < sizeof(not_labels) / sizeof(*not_labels); ++i) {
		struct pg_synthesis_job *reference = request(&synthesis, scope, not_labels[i]);
		complete(&synthesis, reference, i >= 2 ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_operation_declaration(reference));
		struct pg_operation_input signature;
		assert(pg_synthesis_operation_input(&synthesis, pg_synthesis_operation_origin(reference), &signature));
		const struct pg_source_scope *invalid_scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "not_label", .length = 9}, pending_input(reference));
		complete(&synthesis, request(&synthesis, invalid_scope,
			"h := M @#return x => x @not_label req k => k req;"), PG_SYNTHESIS_REJECTED);
	}
	struct pg_synthesis_job *bare = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){checked_input(context), checked_input(operation_function)});
	complete(&synthesis, bare, PG_SYNTHESIS_DONE);
	assert(!pg_synthesis_operation_origin(bare) && !pg_synthesis_operation_declaration(bare));
	const struct pg_evidence *mapped = complete(&synthesis,
		request(&synthesis, scope, "mapped := M @#return x => x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *mapped_value = pg_prove_return_value(typing, normalize(&synthesis, context, mapped));
	assert(mapped_value && pg_evidence_subject(mapped_value)->core == pg_evidence_subject(u0)->core);
	complete(&synthesis, request(&synthesis, scope, "bad := M @#return => Arg;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope, "bad := M @#return x y => x;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *carrier = pg_prove_return_type(typing, u1);
	const struct pg_object *req = pg_binder(typing->graph), *resume = pg_binder(typing->graph);
	struct pg_parser clause_parser;
	struct pg_definition clause_definition;
	const char *clause_source = "handler := (Op Arg) @Alias req k => k req;";
	pg_parser_init(&clause_parser, typing->graph, clause_source, strlen(clause_source));
	assert(pg_parser_next(&clause_parser, &clause_definition) == 1);
	const struct pg_syntax *operation_clause = clause_definition.expression->items[0].expression;
	struct pg_synthesis_job *carrier_job = pg_synthesis_normalize(&synthesis, context, carrier);
	struct pg_synthesis_job *clause_job = pg_synthesis_handler_clause(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause);
	assert(clause_job && !pg_synthesis_result(clause_job));
	assert(pg_synthesis_handler_clause(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause) == clause_job);
	struct pg_handler_clause_input clause_input = {operation_job, req, resume, pg_binder(typing->graph)};
	uint64_t clause_steps = synthesis.steps;
	proof_count = typing->proofs.count;
	assert(pg_synthesis_handler_clause_at(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause, &clause_input) == clause_job);
	const struct pg_source_scope *clause_scope = pg_synthesis_handler_clause_scope(clause_job);
	assert(clause_scope && !pg_synthesis_result(clause_job));
	borrowed_result(clause_job, NULL);
	assert(pg_synthesis_handler_clause_at(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause, &clause_input) == clause_job);
	assert(pg_synthesis_handler_clause_scope(clause_job) == clause_scope);
	assert(synthesis.steps == clause_steps && typing->proofs.count == proof_count);
	struct pg_handler_clause_input changed_input = clause_input;
	changed_input.response = pg_binder(typing->graph);
	assert(!pg_synthesis_handler_clause_at(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause, &changed_input));
	assert(!pg_synthesis_handler_clause_at(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause, NULL));
	struct pg_handler_clause_input read_input;
	assert(!pg_synthesis_handler_clause_input(&synthesis, clause_job, &read_input));
	assert(read_input.operation == operation_job && read_input.payload == req &&
		read_input.resume == resume && read_input.response == clause_input.response);
	const struct pg_evidence *clause_function = complete(&synthesis, clause_job, PG_SYNTHESIS_DONE);
	assert(clause_function);
	borrowed_result(clause_job, clause_function);
	assert(forwarded_output(clause_job).pending == pg_synthesis_pending(pg_synthesis_work_project(clause_job).rule));
	assert(pg_synthesis_handler_clause_at(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, operation_clause, &clause_input) == clause_job);
	assert(pg_evidence_subject(clause_function)->core->as.lambda.binder == req);
	assert(pg_evidence_subject(clause_function)->operands[0]->core->as.lambda.binder == resume);
	/* Matching signature types do not let an imported allocation choose a
	 * different nominal operation from the one named by source. */
	const struct pg_operation_declaration *other_operation = pg_operation_declaration(typing,
		pg_operation_payload_type(operation), pg_operation_response_type(operation));
	assert(other_operation && other_operation != operation);
	const char *wrong_origin_source = "h := M @Alias a k => k a;";
	pg_parser_init(&clause_parser, typing->graph, wrong_origin_source, strlen(wrong_origin_source));
	assert(pg_parser_next(&clause_parser, &clause_definition) == 1);
	changed_input = clause_input;
	changed_input.operation = pg_synthesis_operation(&synthesis, other_operation);
	struct pg_synthesis_job *wrong_origin = pg_synthesis_handler_clause_at(&synthesis, scope,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, clause_definition.expression->items[0].expression, &changed_input);
	assert(wrong_origin && !pg_synthesis_result(wrong_origin));
	complete(&synthesis, wrong_origin, PG_SYNTHESIS_REJECTED);
	borrowed_result(wrong_origin, NULL);
	same_judgement(complete(&synthesis, pg_synthesis_handler_clause(&synthesis, scope,
		(struct pg_synthesis_input){.checked = pg_synthesis_result(carrier_job)}, operation_clause),
		PG_SYNTHESIS_DONE), clause_function);
	struct pg_synthesis_job *wrong_carrier = pg_synthesis_handler_clause(&synthesis, scope,
		(struct pg_synthesis_input){.checked = u1}, operation_clause);
	complete(&synthesis, wrong_carrier, PG_SYNTHESIS_REJECTED);
	borrowed_result(wrong_carrier, NULL);
	const char *bad_clauses[] = {"handler := M @Alias req => req;",
		"handler := M @Arg req k => k req;"};
	for (size_t i = 0; i < sizeof(bad_clauses) / sizeof(*bad_clauses); ++i) {
		pg_parser_init(&clause_parser, typing->graph, bad_clauses[i], strlen(bad_clauses[i]));
		assert(pg_parser_next(&clause_parser, &clause_definition) == 1);
		complete(&synthesis, pg_synthesis_handler_clause(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)},
			clause_definition.expression->items[0].expression), PG_SYNTHESIS_REJECTED);
	}
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Result", .length=6}, (struct pg_synthesis_input){.checked = u1});
	struct pg_parser handler_parser;
	struct pg_definition handler_definition;
	const char *handler_source = "handler := (Op Arg) @#return x => Result;";
	pg_parser_init(&handler_parser, typing->graph, handler_source, strlen(handler_source));
	assert(pg_parser_next(&handler_parser, &handler_definition) == 1);
	const struct pg_syntax *handler_syntax = handler_definition.expression;
	struct pg_synthesis_job *handler_input = pg_synthesis_request(&synthesis, scope, handler_syntax->left);
	struct pg_synthesis_job *handler_return = pg_synthesis_handler_return(&synthesis, scope,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(handler_input)}, handler_syntax->items[0].expression);
	assert(handler_return && !pg_synthesis_result(handler_return));
	borrowed_result(handler_return, NULL);
	assert(pg_synthesis_handler_return(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(handler_input)},
		handler_syntax->items[0].expression) == handler_return);
	const struct pg_evidence *return_function = complete(&synthesis, handler_return, PG_SYNTHESIS_DONE);
	borrowed_result(handler_return, return_function);
	assert(forwarded_output(handler_return).pending == pg_synthesis_pending(pg_synthesis_work_project(handler_return).rule));
	const struct pg_evidence *return_pi = pg_prove_classifier(typing, context, return_function);
	const struct pg_evidence *return_carrier = pg_prove_pi_constant_codomain(typing, return_pi);
	same_judgement(return_carrier, pg_prove_computation_type(typing, PG_TOTALITY_TOTAL,
		pg_effect_row(typing->graph, 0, NULL),
		pg_prove_universe(typing, context, 2)));
	assert(complete(&synthesis, handler_return, PG_SYNTHESIS_DONE) == return_function);
	complete(&synthesis, request(&synthesis, scope,
		"dependent := M @#return T => \\x:T => x;"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, scope,
		"dependent := (Op Arg) @#return T => \\x:T => x;"), PG_SYNTHESIS_UNSUPPORTED);
	const struct pg_evidence *changed = complete(&synthesis,
		request(&synthesis, scope, "changed := M @#return x => Result;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *changed_value = pg_prove_return_value(typing, normalize(&synthesis, context, changed));
	assert(changed_value && pg_evidence_subject(changed_value)->core == pg_evidence_subject(u1)->core);
	const struct pg_evidence *returned_clause = complete(&synthesis,
		request(&synthesis, scope, "returned := \\x:Result => x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *quoted_function = pg_prove_thunk(typing, returned_clause);
	const struct pg_evidence *function_type = pg_prove_classifier(typing, context, quoted_function);
	const struct pg_operation_declaration *fetch = pg_operation_declaration(typing, u1, function_type);
	assert(fetch);
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Fetch", .length=5},
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_operation(&synthesis, fetch))});
	const struct pg_evidence *fetched_call = complete(&synthesis,
		request(&synthesis, scope, "fetched := (Fetch Arg) Arg;"), PG_SYNTHESIS_DONE);
	const struct pg_effect_row *call_effects;
	const struct pg_term *call_result;
	assert(total_effect_type_view(pg_evidence_classifier(fetched_call), &call_effects, &call_result));
	assert(pg_effect_count(call_effects) == 1);
	assert(pg_effect_contains(call_effects, pg_operation_label(fetch)) == 1);
	assert(call_result == pg_evidence_subject(u1)->core);
	const struct pg_evidence *fetch_context = pg_prove_handler_context(typing,
		fetch, context, carrier, req, resume);
	const struct pg_source_scope *fetch_scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Given", .length=5}, (struct pg_synthesis_input){.checked = quoted_function});
	fetch_scope = pg_synthesis_bind(&synthesis, fetch_scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="req", .length=3}, req, checked_input(pg_context_parent_input(typing, fetch_context)));
	fetch_scope = pg_synthesis_bind(&synthesis, fetch_scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="k", .length=1}, resume, checked_input(fetch_context));
	const struct pg_evidence *fetch_body = complete(&synthesis,
		request(&synthesis, fetch_scope, "body := k Given;"), PG_SYNTHESIS_DONE);
	struct pg_handler_clause fetch_clause = {fetch,
		pg_prove_abstract(typing, context, fetch_context, fetch_body)};
	const struct pg_evidence *fetched_handled = pg_prove_handler(typing,
		fetched_call, returned_clause, carrier, 1, &fetch_clause);
	assert(fetched_handled);
	const struct pg_evidence *fetched_value = pg_prove_return_value(typing,
		normalize(&synthesis, context, fetched_handled));
	assert(fetched_value && pg_evidence_subject(fetched_value)->core == pg_evidence_subject(u0)->core);
	const struct pg_evidence *both = complete(&synthesis,
		request(&synthesis, scope, "both := (Fetch Arg) (Op Arg);"), PG_SYNTHESIS_DONE);
	assert(total_effect_type_view(pg_evidence_classifier(both), &call_effects, &call_result));
	assert(pg_effect_count(call_effects) == 2);
	assert(pg_effect_contains(call_effects, pg_operation_label(fetch)) == 1);
	assert(pg_effect_contains(call_effects, pg_operation_label(operation)) == 1);
	const struct pg_evidence *both_normal = normalize(&synthesis, context, both);
	const struct pg_object *first_label;
	const struct pg_term *first_payload, *first_continuation;
	assert(pg_computation_request_view(pg_evidence_subject(both_normal)->core,
		&first_label, &first_payload, &first_continuation));
	assert(first_label == pg_operation_label(fetch));
	complete(&synthesis, request(&synthesis, scope, "bad := (Op Arg) Arg;"), PG_SYNTHESIS_REJECTED);
	struct pg_handler_clause both_clauses[] = {fetch_clause, {operation, clause_function}};
	const struct pg_evidence *both_handled = pg_prove_handler(typing,
		both, returned_clause, carrier, 2, both_clauses);
	assert(both_handled);
	struct pg_derivation_input handler_rule_input = {.rule = PG_HANDLER_ELIM, .count = 9};
	assert(!pg_derivation_parameters(both_handled, &handler_rule_input.parameters));
	struct pg_synthesis_input handler_premises[9];
	for (size_t i = 0; i < 9; ++i)
		handler_premises[i] = (struct pg_synthesis_input){.checked = pg_evidence_premise(both_handled, i)};
	struct pg_synthesis_job *handler_rule_job = pg_synthesis_rule_inputs(&synthesis, &handler_rule_input, handler_premises, NULL, NULL);
	assert(handler_rule_job == pg_synthesis_rule_inputs(&synthesis, &handler_rule_input, handler_premises, NULL, NULL));
	assert(complete(&synthesis, handler_rule_job, PG_SYNTHESIS_DONE) == both_handled);
	handler_rule_input.parameters.handler = pg_handler_signature(typing->graph, 2,
		(const struct pg_object *[]){pg_operation_label(operation), pg_operation_label(fetch)});
	struct pg_synthesis_job *wrong_handler = pg_synthesis_rule_inputs(&synthesis, &handler_rule_input, handler_premises, NULL, NULL);
	assert(wrong_handler != handler_rule_job);
	assert(!complete(&synthesis, wrong_handler, PG_SYNTHESIS_REJECTED));
	const struct pg_evidence *both_value = pg_prove_return_value(typing,
		normalize(&synthesis, context, both_handled));
	assert(both_value && pg_evidence_subject(both_value)->core == pg_evidence_subject(u0)->core);
	const struct pg_source_scope *handler_scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="Given", .length=5}, (struct pg_synthesis_input){.checked = quoted_function});
	handler_scope = pg_synthesis_name(&synthesis, handler_scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="WrongOp", .length=7},
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(request(&synthesis, scope, "bad := Op :: Result;"))});
	const char *handlers[] = {
		"h := (Fetch Arg) (Op Arg) @Alias req k => k req @#return x => x @Fetch req k => k Given;",
		"h := (Fetch Arg) (Op Arg) @#return x => x @Fetch req k => k Given @Op req k => k req;",
		"h := (Fetch Arg) (Op Arg) @Fetch req k => k Given @Alias req k => k req @#return x => x;",
		"h := (Op Arg) @Op req k => k req @Alias req k => k req @#return x => x;",
		"h := (Op Arg) @Op req k => k req;",
		"h := (Op Arg) @#return x => x @Op req k => k req @#return y => y;",
		"h := (Op Arg) @Op req k => Result @#return x => x;",
		"h := (Op Arg) @WrongOp req k => k req @#return x => x;"
	};
	for (size_t i = 0; i < sizeof(handlers) / sizeof(*handlers); ++i) {
		pg_parser_init(&handler_parser, typing->graph, handlers[i], strlen(handlers[i]));
		assert(pg_parser_next(&handler_parser, &handler_definition) == 1);
		struct pg_synthesis_job *assembled = pg_synthesis_handler(&synthesis, handler_scope,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, handler_definition.expression);
		assert(assembled && !pg_synthesis_result(assembled));
		assert(assembled == pg_synthesis_handler(&synthesis, handler_scope,
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, handler_definition.expression));
		const struct pg_evidence *proof = complete(&synthesis, assembled,
			i < 3 ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_REJECTED);
		struct pg_synthesis_job *inferred_handler = pg_synthesis_handler(&synthesis, handler_scope, (struct pg_synthesis_input){0}, handler_definition.expression);
		if (i != 4) {
			size_t owners = synthesis.jobs.count;
			uint64_t steps = synthesis.steps;
			assert(pg_synthesis_request(&synthesis, handler_scope, handler_definition.expression) == inferred_handler);
			const struct pg_source_scope *source_scope;
			const struct pg_syntax *source_syntax;
			assert(!pg_synthesis_source_input(&synthesis, inferred_handler, &source_scope, &source_syntax));
			assert(source_scope == handler_scope && source_syntax == handler_definition.expression);
			assert(synthesis.jobs.count == owners && synthesis.steps == steps);
			assert(pg_synthesis_source_input(&synthesis, assembled, &source_scope, &source_syntax));
		}
		uint64_t reserved_steps = synthesis.steps;
		struct pg_synthesis_job *reserved = pg_synthesis_source_handler_carrier(&synthesis,
			handler_scope, handler_definition.expression);
		assert(synthesis.steps == reserved_steps && !pg_synthesis_result(inferred_handler));
		assert((reserved == NULL) == (i == 4 || i == 5));
		if (reserved) {
			assert(!pg_synthesis_result(reserved));
			assert(reserved == pg_synthesis_source_handler_carrier(&synthesis,
				handler_scope, handler_definition.expression));
		}
		if (i < 3) {
			struct pg_synthesis_structure handler_type = pg_synthesis_classifier_structure(&synthesis, inferred_handler);
			struct pg_synthesis_job *source_handler = pg_synthesis_request(&synthesis, handler_scope, handler_definition.expression);
			struct pg_synthesis_structure source_handler_type = pg_synthesis_classifier_structure(&synthesis, source_handler);
			complete_structure(&synthesis, handler_type, PG_SYNTHESIS_DONE);
			complete_structure(&synthesis, source_handler_type, PG_SYNTHESIS_DONE);
			assert(pg_synthesis_type_structure_result(source_handler_type) == pg_synthesis_type_structure_result(handler_type));
			const struct pg_term *pending_row, *pending_value;
			assert(pg_effect_type_spine_view(pg_synthesis_type_structure_result(handler_type), &pending_row, &pending_value));
			assert(!pg_effect_row_view(pending_row));
			assert(!pg_synthesis_result(inferred_handler));
			assert(!pg_synthesis_result(source_handler));
		}
		const struct pg_evidence *inferred_proof = complete(&synthesis, inferred_handler,
			i < 3 ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_REJECTED);
		if (i < 3) same_judgement(inferred_proof, proof);
		if (i < 3) assert(complete(&synthesis,
			pg_synthesis_request(&synthesis, handler_scope, handler_definition.expression), PG_SYNTHESIS_DONE) == inferred_proof);
		if (i >= 3) continue;
		assert(assembled == pg_synthesis_handler(&synthesis, handler_scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)}, handler_definition.expression));
		/* A different producer is not a reason to merge freshly bound Core. */
		same_judgement(proof, complete(&synthesis, pg_synthesis_handler(&synthesis, handler_scope,
			(struct pg_synthesis_input){.checked = carrier}, handler_definition.expression), PG_SYNTHESIS_DONE));
		const struct pg_evidence *value = pg_prove_return_value(typing, normalize(&synthesis, context, proof));
		assert(value && pg_evidence_subject(value)->core == pg_evidence_subject(u0)->core);
	}
	const struct {
		const char *source;
		enum pg_synthesis_status status;
		int emits, requests;
	} nested_handlers[] = {
		{"h := (Fetch Arg) (Op Arg) @Fetch req k => ((k Given) @Op q r => r q @#return x => x) @#return x => x @Op req k => {x := Op req; k x;};", PG_SYNTHESIS_DONE, 1, 0},
		{"h := (Fetch Arg) (Op Arg) @Op req k => {x := Op req; k x;} @Fetch req k => ((k Given) @Op q r => r q @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 1, 0},
		{"h := (Op Arg) @Op req k => (&{ &(\\x : Result => x); }) (k req) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => (k req) req @#return x => x;", PG_SYNTHESIS_REJECTED, 0, 0},
		{"h := (Op Arg) @Op req k => (((Fetch req) (k req)) @Fetch q resume => resume Given @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := ((\\x : Result => Op x) (Op Arg)) @Op req k => k req @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => (\\x : Result => x) (k req) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => (&(\\x : Result => x)) (k req) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => (\\x : Result => Op x) (k req) @#return x => x;", PG_SYNTHESIS_DONE, 1, 1},
		{"h := (Op Arg) @Op req k => (\\x : @ => x) (k req) @#return x => x;", PG_SYNTHESIS_REJECTED, 0, 0},
		{"h := (Op Arg) @Op req k => ((k req) @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => ((k req) @#return x => Op x) @#return x => x;", PG_SYNTHESIS_DONE, 1, 1},
		{"h := (Op Arg) @Op req k => ((k req) @Op req resume => resume req @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @#return x => x @Op req k => ((k req) @#return x => x @Alias req resume => resume req);", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => ((k req) @Op req resume => {x := Op req; resume x;} @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 1, 0},
		{"h := (Op Arg) @Op req k => (({x := Op req; k x;}) @Op req resume => {x := Op req; resume x;} @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 1, 1},
		{"h := (Op Arg) @Op req k => ((k req) @Op req resume => ((resume req) @Op req r => r req @#return x => x) @#return x => x) @#return x => x;", PG_SYNTHESIS_DONE, 0, 0},
		{"h := (Op Arg) @Op req k => ((k req) @Op req resume => resume req @Alias req resume => resume req @#return x => x) @#return x => x;", PG_SYNTHESIS_REJECTED, 0, 0},
		{"h := (Op Arg) @Op req k => ((k req) @Op req resume => Result @#return x => x) @#return x => x;", PG_SYNTHESIS_REJECTED, 0, 0}
	};
	for (size_t chunk = 1; chunk <= 64; chunk *= 64)
	for (size_t i = 0; i < sizeof(nested_handlers) / sizeof(*nested_handlers); ++i) {
		struct pg_synthesis_job *nested = request(&synthesis, handler_scope, nested_handlers[i].source);
		for (size_t turns = 0; pg_synthesis_status(nested) == PG_SYNTHESIS_PENDING; ++turns) {
			assert(turns < 10000);
			assert(!pg_synthesis_result(nested));
			pg_synthesis_advance(&synthesis, chunk);
		}
		const struct pg_evidence *proof = complete(&synthesis, nested, nested_handlers[i].status);
		if (!proof) continue;
		const struct pg_effect_row *effects;
		const struct pg_term *value;
		assert(pg_effect_type_view(pg_evidence_classifier(proof), &effects, &value));
		assert(pg_effect_count(effects) == (size_t)nested_handlers[i].emits);
		if (nested_handlers[i].emits) assert(pg_effect_contains(effects, pg_operation_label(operation)) == 1);
		const struct pg_evidence *normal = normalize(&synthesis, context, proof);
		assert(normal);
		if (nested_handlers[i].requests) {
			const struct pg_object *label;
			const struct pg_term *payload, *continuation;
			assert(pg_computation_request_view(pg_evidence_subject(normal)->core, &label, &payload, &continuation));
			assert(label == pg_operation_label(operation));
			assert(payload == pg_evidence_subject(u0)->core);
		} else assert(pg_evidence_subject(normal)->core == pg_evidence_subject(returned)->core);
	}
	const struct pg_evidence *called = complete(&synthesis,
		request(&synthesis, scope, "called := Op Arg;"), PG_SYNTHESIS_DONE);
	const char *wrong_body = "handler := (Op Arg) @Op req k => Result;";
	pg_parser_init(&clause_parser, typing->graph, wrong_body, strlen(wrong_body));
	assert(pg_parser_next(&clause_parser, &clause_definition) == 1);
	struct pg_handler_clause incompatible_clause = {operation,
		complete(&synthesis, pg_synthesis_handler_clause(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(carrier_job)},
			clause_definition.expression->items[0].expression), PG_SYNTHESIS_DONE)};
	assert(!pg_prove_handler(typing, called, returned_clause, carrier, 1, &incompatible_clause));
	struct pg_handler_clause clause = {operation, clause_function};
	const struct pg_evidence *handled = pg_prove_handler(typing, called, returned_clause, carrier, 1, &clause);
	assert(handled);
	const struct pg_evidence *answer = pg_prove_return_value(typing, normalize(&synthesis, context, handled));
	assert(answer && pg_evidence_subject(answer)->core == pg_evidence_subject(u0)->core);
	struct pg_effect_inference inference;
	assert(!pg_effect_inference_init(&inference, typing->graph));
	const struct pg_effect_row *input_row;
	const struct pg_term *input_value;
	assert(total_effect_type_view(pg_evidence_classifier(called), &input_row, &input_value));
	const struct pg_effect_row *empty = pg_effect_row(typing->graph, 0, NULL);
	struct pg_effect_equation *input_effect = pg_effect_equation(&inference, input_row);
	struct pg_effect_equation *return_effect = pg_effect_equation(&inference, empty);
	struct pg_effect_equation *clause_effect = pg_effect_equation(&inference, input_row);
	struct pg_effect_equation *output_effect = pg_effect_equation(&inference, empty);
	assert(!pg_effect_dependency(&inference, output_effect, empty, clause_effect));
	assert(!pg_effect_handler_dependencies(&inference, output_effect, input_effect,
		input_row, return_effect, 1, &clause_effect));
	pg_effect_inference_seal(&inference);
	const char *emitting_source = "handler := (Op Arg) @Op req k => {x := Op req; k x;} @#return x => x;";
	pg_parser_init(&clause_parser, typing->graph, emitting_source, strlen(emitting_source));
	assert(pg_parser_next(&clause_parser, &clause_definition) == 1);
	struct pg_synthesis_job *emitting_input = pg_synthesis_request(&synthesis, scope, clause_definition.expression->left);
	struct pg_synthesis_job *emitting_return = pg_synthesis_handler_return(&synthesis, scope,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(emitting_input)}, clause_definition.expression->items[1].expression);
	struct pg_synthesis_input context_job = checked_input(context);
	struct pg_synthesis_job *inferred_job = pg_synthesis_handler_carrier(&synthesis, context_job,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(emitting_return)}, &inference, output_effect);
	assert(inferred_job && !pg_synthesis_result(inferred_job));
	assert(inferred_job == pg_synthesis_handler_carrier(&synthesis, context_job,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(emitting_return)}, &inference, output_effect));
	struct pg_synthesis_job *emitting_job = pg_synthesis_handler(&synthesis, scope,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(inferred_job)}, clause_definition.expression);
	const struct pg_evidence *emitting_handler = complete(&synthesis, emitting_job, PG_SYNTHESIS_DONE);
	borrowed_result(emitting_job, emitting_handler);
	assert(forwarded_output(emitting_job).pending == pg_synthesis_pending(pg_synthesis_work_project(emitting_job).rule));
	const struct pg_evidence *automatic_emitting = complete(&synthesis,
		pg_synthesis_request(&synthesis, scope, clause_definition.expression), PG_SYNTHESIS_DONE);
	same_judgement(automatic_emitting, emitting_handler);
	const struct pg_effect_row *inferred = pg_effect_inference_result(&inference, output_effect);
	assert(inferred == input_row);
	const struct pg_evidence *inferred_carrier = pg_synthesis_result(inferred_job);
	same_judgement(inferred_carrier, pg_prove_effect_type(typing, inferred, u1));
	complete(&synthesis, pg_synthesis_handler_carrier(&synthesis, context_job,
		(struct pg_synthesis_input){.checked = u1}, &inference, output_effect), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_synthesis_job *dependent_return = request(&synthesis, scope,
		"dependent := \\T:Result => \\x:T => x;");
	complete(&synthesis, pg_synthesis_handler_carrier(&synthesis, context_job,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(dependent_return)}, &inference, output_effect), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *emitting_function = complete(&synthesis,
		pg_synthesis_handler_clause(&synthesis, scope, (struct pg_synthesis_input){.checked = inferred_carrier},
			clause_definition.expression->items[0].expression), PG_SYNTHESIS_DONE);
	struct pg_handler_clause emitting_clause = {operation, emitting_function};
	assert(emitting_handler);
	assert(!pg_prove_handler(typing, called, returned_clause, carrier, 1, &emitting_clause));
	const struct pg_evidence *emitted = normalize(&synthesis, context, emitting_handler);
	const struct pg_object *emitted_label;
	const struct pg_term *emitted_payload, *emitted_continuation;
	assert(pg_computation_request_view(pg_evidence_subject(emitted)->core,
		&emitted_label, &emitted_payload, &emitted_continuation));
	assert(emitted_label == pg_operation_label(operation));
	const struct pg_evidence *outer = pg_prove_handler(typing,
		emitting_handler, returned_clause, carrier, 1, &clause);
	assert(outer);
	const struct pg_evidence *outer_value = pg_prove_return_value(typing, normalize(&synthesis, context, outer));
	assert(outer_value && pg_evidence_subject(outer_value)->core == pg_evidence_subject(u0)->core);
	struct pg_typing foreign;
	assert(!pg_typing_init(&foreign, typing->graph));
	const struct pg_evidence *foreign_context = pg_prove_empty_context(&foreign);
	const struct pg_evidence *foreign_type = pg_prove_universe(&foreign, foreign_context, 1);
	const struct pg_operation_declaration *foreign_operation = pg_operation_declaration(&foreign, foreign_type, foreign_type);
	assert(foreign_operation);
	assert(!pg_synthesis_operation(&synthesis, foreign_operation));
	pg_synthesis_destroy(&synthesis);
	pg_effect_inference_destroy(&inference);
	pg_typing_destroy(&foreign);
	pg_whnf_work_destroy(&work);
	puts("effect expectations: post-synthesis widening, unchanged producers and directed rejection passed");
}

static void recursive_field_aliases(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *self = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, self,
		pg_prove_universe(typing, empty, 0));
	struct pg_token token = {.kind = PG_TOKEN_IDENT, .text = "Self", .length = 4};
	const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis,
		pg_synthesis_root(&synthesis), token, self, checked_input(context));
	assert(scope);
	const char *sources[] = {"field := @ -> Self;", "field := Self -> @;"};
	for (size_t i = 0; i < 2; ++i) {
		struct pg_synthesis_job *producer = request(&synthesis, scope, sources[i]);
		struct pg_token alias = {.kind = PG_TOKEN_IDENT, .text = "Alias", .length = 5};
		const struct pg_source_scope *named = pg_synthesis_name(&synthesis, scope, alias, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)});
		assert(named);
		struct pg_synthesis_job *consumer = request(&synthesis, named, "field := Alias;");
		assert(!pg_synthesis_result(producer) && !pg_synthesis_result(consumer));
		const struct pg_evidence *proof = complete(&synthesis, consumer, PG_SYNTHESIS_DONE);
		const struct pg_term *core = pg_evidence_subject(proof)->core;
		assert(core == pg_evidence_subject(pg_synthesis_result(producer))->core);
		assert(pg_data_field_positive(core, self, 0) == (i ? 0 : 1));
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void dependent_application_jobs(struct pg_typing *typing)
{
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *domain = pg_prove_universe(typing, empty, 2);
	const struct pg_object *a = pg_binder(typing->graph), *x = pg_binder(typing->graph);
	const struct pg_evidence *a_context = pg_prove_context_extension(typing, empty, a, domain);
	const struct pg_evidence *a_type = pg_prove_value_type(typing, pg_prove_variable(typing, a_context, a));
	const struct pg_evidence *x_context = pg_prove_context_extension(typing, a_context, x, a_type);
	const struct pg_evidence *body = pg_prove_return(typing, pg_prove_variable(typing, x_context, x));
	const struct pg_evidence *inner = pg_prove_lambda(typing,
		pg_prove_pi(typing, x_context, pg_prove_classifier(typing, x_context, body)), body);
	const struct pg_evidence *function = pg_prove_lambda(typing,
		pg_prove_pi(typing, a_context, pg_prove_classifier(typing, a_context, inner)), inner);
	const struct pg_evidence *type_argument = pg_prove_type_value(typing, pg_prove_universe(typing, empty, 1));
	const struct pg_evidence *value_argument = pg_prove_type_value(typing, pg_prove_universe(typing, empty, 0));
	assert(function && type_argument && value_argument);
	const struct pg_evidence *expected = pg_prove_application(typing,
		pg_prove_application(typing, function, type_argument), value_argument);
	assert(expected);
	for (size_t chunk = 1; chunk <= 64; chunk *= 64) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(pg_whnf_work_init(&work, typing->graph) == 0);
		assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
		struct pg_synthesis_job *first = pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_normalize(&synthesis, empty, function))}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_return(&synthesis, empty, pg_prove_return(typing, type_argument)))});
		struct pg_synthesis_job *second = pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(first)}, (struct pg_synthesis_input){.checked = value_argument});
		assert(first && second && !pg_synthesis_result(first) && !pg_synthesis_result(second));
		for (size_t count = 0; pg_synthesis_status(second) == PG_SYNTHESIS_PENDING; ++count) {
			assert(count < 10000);
			pg_synthesis_advance(&synthesis, chunk);
		}
		assert(pg_synthesis_status(second) == PG_SYNTHESIS_DONE);
		same_judgement(pg_synthesis_result(second), expected);
		const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
		const struct pg_evidence *values[] = {function, type_argument, value_argument};
		const char *names[] = {"f", "t", "v"};
		for (size_t i = 0; i < 3; ++i) {
			scope = pg_synthesis_name(&synthesis, scope,
				(struct pg_token){.kind = PG_TOKEN_IDENT, .text = names[i], .length = 1}, (struct pg_synthesis_input){.checked = values[i]});
			assert(scope);
		}
		struct pg_parser parser;
		struct pg_definition definition;
		const char *source = "main := (f t) v;";
		pg_parser_init(&parser, typing->graph, source, strlen(source));
		assert(pg_parser_next(&parser, &definition) == 1);
		struct pg_synthesis_job *surface = pg_synthesis_request(&synthesis, scope, definition.expression);
		for (size_t count = 0; pg_synthesis_status(surface) == PG_SYNTHESIS_PENDING; ++count) {
			assert(count < 10000);
			pg_synthesis_advance(&synthesis, chunk);
		}
		assert(pg_synthesis_status(surface) == PG_SYNTHESIS_DONE);
		same_judgement(pg_synthesis_result(surface), expected);
		/* Surface inspection and the direct API build the same application DAG,
		 * not an extra classifier-normalization layer for the inspected callee. */
		for (const struct pg_syntax *call = definition.expression;
			call->kind == PG_SYNTAX_APPLICATION; call = call->left) {
			struct pg_synthesis_job *callee = pg_synthesis_request(&synthesis, scope, call->left);
			struct pg_synthesis_job *argument = pg_synthesis_request(&synthesis, scope, call->right);
			size_t jobs = synthesis.jobs.count;
			struct pg_synthesis_job *direct = pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(callee)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(argument)});
			assert(direct && synthesis.jobs.count == jobs);
			assert(pg_synthesis_status(direct) == PG_SYNTHESIS_DONE);
			same_judgement(pg_synthesis_result(direct), pg_synthesis_result(
				pg_synthesis_request(&synthesis, scope, call)));
		}
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
	}
}

static void constant_telescope_results(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	struct pg_synthesis_input context = checked_input(pg_prove_empty_context(typing));
	for (size_t accepted = 0; accepted < 2; ++accepted) {
		struct pg_synthesis_job *function = request(&synthesis, root, "f := \\A:@ => \\x:A => @;");
		if (accepted) complete(&synthesis, function, PG_SYNTHESIS_DONE);
		struct pg_pending *result = pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 2);
		struct pg_synthesis_job *scope = pg_pending_job(pg_synthesis_rule_input(&synthesis,
			pg_pending_job(pg_synthesis_rule_input(&synthesis, pg_pending_job(result), 0).pending), 0).pending);
		const struct pg_object *scope_binder = pg_synthesis_pi_scope_binder(scope);
		assert(scope_binder && pg_synthesis_work_role(scope)->size == 2 * sizeof(void *));
		assert(!pg_synthesis_pi_scope_binder(function));
		assert(pg_synthesis_work_project(scope).preparing && !pg_synthesis_work_project(scope).rule);
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps && !pg_synthesis_result(scope));
		borrowed_result(scope, NULL);
		size_t jobs = synthesis.jobs.count;
		assert(result == pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 2));
		assert(synthesis.jobs.count == jobs);
		const struct pg_evidence *proof = complete_pending(&synthesis, result, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_pi_scope_binder(scope) == scope_binder);
		assert(pg_evidence_context(pg_synthesis_result(scope))->binder == scope_binder);
		borrowed_result(scope, pg_synthesis_result(scope));
		assert(!pg_synthesis_work_project(scope).preparing && pg_synthesis_work_project(scope).rule);
		assert(pg_evidence_judgement(proof) == PG_JUDGEMENT_COMPUTATION_TYPE);
		const struct pg_term *type = pg_evidence_subject(proof)->core;
		const struct pg_term *domain, *codomain;
		const struct pg_object *binder;
		const struct pg_evidence *callable = pg_synthesis_result(function);
		assert(pg_pi_view(pg_evidence_classifier(callable), &domain, &binder, &codomain));
		assert(pg_pi_view(codomain, &domain, &binder, &codomain));
		assert(pg_alpha_equal(type, codomain) == 1);
		jobs = synthesis.jobs.count;
		assert(result == pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 2));
		assert(synthesis.jobs.count == jobs);
		const struct pg_evidence *whole = complete_pending(&synthesis,
			pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 0), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_subject(whole)->core, pg_evidence_classifier(callable)) == 1);
		/* Removing only A would leave x's domain referring outside its scope. */
		complete_pending(&synthesis, pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 1), PG_SYNTHESIS_REJECTED);
		complete_pending(&synthesis, pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 3), PG_SYNTHESIS_REJECTED);
	}
	struct pg_synthesis_job *dependent = request(&synthesis, root, "f := \\A:@ => \\x:A => x;");
	complete_pending(&synthesis, pg_synthesis_constant_result(&synthesis, context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(dependent)}, 2), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void identity_instance_jobs(struct pg_typing *typing)
{
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const struct pg_object *a = pg_binder(typing->graph), *b = pg_binder(typing->graph);
	const struct pg_object *x = pg_binder(typing->graph), *y = pg_binder(typing->graph), *r = pg_binder(typing->graph);
	context = pg_prove_context_extension(typing, context, a, pg_prove_universe(typing, context, 1));
	context = pg_prove_context_extension(typing, context, b, pg_prove_universe(typing, context, 1));
	context = pg_prove_context_extension(typing, context, x, pg_prove_value_type(typing, pg_prove_variable(typing, context, a)));
	context = pg_prove_context_extension(typing, context, y, pg_prove_value_type(typing, pg_prove_variable(typing, context, b)));
	const struct pg_evidence *family_type = pg_prove_identity_type(typing, pg_prove_universe(typing, context, 1),
		pg_prove_variable(typing, context, a), pg_prove_variable(typing, context, b));
	context = pg_prove_context_extension(typing, context, r, family_type);
	const struct pg_evidence *family = pg_prove_variable(typing, context, r);
	const struct pg_evidence *left = pg_prove_variable(typing, context, x), *right = pg_prove_variable(typing, context, y);
	const struct pg_evidence *expected = pg_prove_identity_instance(typing, family, left, right);
	assert(expected && pg_evidence_classifier(left) != pg_evidence_classifier(right));
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	struct pg_synthesis_job *producer = pg_synthesis_return(&synthesis, context, pg_prove_return(typing, family));
	struct pg_synthesis_input l = checked_input(left), rr = checked_input(right);
	size_t jobs = synthesis.jobs.count;
	struct pg_synthesis_job *instance = pg_synthesis_identity_instance(&synthesis, context, pending_input(producer), l, rr);
	assert(synthesis.jobs.count == jobs + 1);
	assert(instance && !pg_synthesis_result(instance));
	assert(pg_synthesis_identity_instance(&synthesis, context, pending_input(producer), l, rr) == instance);
	const struct pg_evidence *result = complete(&synthesis, instance, PG_SYNTHESIS_DONE);
	same_judgement(result, expected);
	assert(pg_evidence_subject(result)->operands[0]->core == pg_evidence_subject(family)->core);
	struct pg_synthesis_input f = checked_input(pg_synthesis_result(producer));
	jobs = synthesis.jobs.count;
	struct pg_synthesis_job *canonical = pg_synthesis_identity_instance(&synthesis, context, f, l, rr);
	assert(canonical == instance);
	assert(pg_synthesis_status(canonical) == PG_SYNTHESIS_DONE && pg_synthesis_result(canonical) == result);
	assert(synthesis.jobs.count == jobs);
	assert(pg_synthesis_identity_instance(&synthesis, context, pending_input(producer), l, rr) == instance);
	struct pg_synthesis_input ambiguous = {.checked = family, .pending = pg_synthesis_pending(producer)};
	assert(!pg_synthesis_identity_instance(&synthesis, context, ambiguous, l, rr));
	assert(!pg_synthesis_reflexivity(&synthesis, context, ambiguous));
	assert(!pg_synthesis_identity_formation(&synthesis, ambiguous));
	/* An opaque selected family still exposes its supplied outer endpoints.
	 * It does not supply an additional Identity direction by assumption. */
	struct pg_dimensions opaque_dimensions;
	assert(pg_dimensions_init(&opaque_dimensions, typing->graph) == 0);
	struct pg_pending *opaque_formation = pg_synthesis_identity_formation(&synthesis, pending_input(instance));
	assert(complete_pending(&synthesis, opaque_formation, PG_SYNTHESIS_DONE) == result);
	jobs = synthesis.jobs.count;
	assert(pg_synthesis_identity_formation(&synthesis, checked_input(result)) == opaque_formation);
	assert(synthesis.jobs.count == jobs);
	for (size_t side = 0; side < 2; ++side) {
		struct pg_coordinate coordinate = {side ? PG_ENDPOINT_ONE : PG_ENDPOINT_ZERO, 0};
		const struct pg_dimension_map *outer = pg_dimension_map(&opaque_dimensions, 0, 1, &coordinate);
		struct pg_pending *selected = pg_synthesis_identity_face(&synthesis, context, pending_input(instance), outer);
		const struct pg_evidence *endpoint = complete_pending(&synthesis, selected, PG_SYNTHESIS_DONE);
		jobs = synthesis.jobs.count;
		assert(pg_synthesis_identity_face(&synthesis, context, checked_input(result), outer) == selected);
		assert(synthesis.jobs.count == jobs);
		same_judgement(endpoint, side ? right : left);
	}
	/* A checked request already present before discovery remains the owner. */
	const struct pg_evidence *fresh_base = pg_prove_universe(typing, context, 1);
	const struct pg_evidence *fresh_point = pg_prove_type_value(typing, pg_prove_universe(typing, context, 0));
	const struct pg_evidence *fresh_line = pg_prove_identity_type(typing, fresh_base, fresh_point, fresh_point);
	jobs = synthesis.jobs.count;
	struct pg_pending *known = pg_synthesis_identity_formation(&synthesis, checked_input(fresh_line));
	assert(pg_pending_query(known) && !pg_pending_job(known) && synthesis.jobs.count == jobs);
	struct pg_synthesis_input line_inputs[] = {checked_input(fresh_base), checked_input(fresh_point), checked_input(fresh_point)};
	struct pg_synthesis_job *line_job = pg_synthesis_plain_rule_inputs(&synthesis, PG_IDENTITY_FORM, NULL, 3, line_inputs);
	struct pg_pending *discovered = pg_synthesis_identity_formation(&synthesis, pending_input(line_job));
	uint64_t fuel = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == fuel && !pg_pending_result(known) && !pg_pending_result(discovered));
	assert(complete_pending(&synthesis, discovered, PG_SYNTHESIS_DONE) == pg_pending_result(known));
	assert(forwarded_output(pg_pending_job(discovered)).pending == known);
	assert(!pg_pending_job(discovered)->result);
	assert(pg_synthesis_result(line_job) == fresh_line);
	assert(pg_synthesis_identity_formation(&synthesis, checked_input(fresh_line)) == known);
	for (size_t side = 0; side < 2; ++side) {
		struct pg_coordinate coordinate = {side ? PG_ENDPOINT_ONE : PG_ENDPOINT_ZERO, 0};
		const struct pg_dimension_map *outer = pg_dimension_map(&opaque_dimensions, 0, 1, &coordinate);
		struct pg_pending *known_face = pg_synthesis_identity_face(&synthesis, context, checked_input(fresh_line), outer);
		struct pg_pending *discovered_face = pg_synthesis_identity_face(&synthesis, context, pending_input(line_job), outer);
		assert(complete_pending(&synthesis, discovered_face, PG_SYNTHESIS_DONE) == pg_pending_result(known_face));
		jobs = synthesis.jobs.count;
		assert(pg_synthesis_identity_face(&synthesis, context, checked_input(fresh_line), outer) == known_face);
		assert(synthesis.jobs.count == jobs);
	}
	struct pg_coordinate extra[] = {{PG_ENDPOINT_ZERO, 0}, {PG_AXIS, 0}};
	complete_pending(&synthesis, pg_synthesis_identity_face(&synthesis, context, pending_input(instance),
		pg_dimension_map(&opaque_dimensions, 1, 2, extra)), PG_SYNTHESIS_UNSUPPORTED);
	assert(pg_synthesis_result(instance) == result);
	pg_dimensions_destroy(&opaque_dimensions);
	complete(&synthesis, pg_synthesis_identity_instance(&synthesis, context, f, rr, l), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_identity_instance(&synthesis, context, l, l, rr), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_identity_instance(&synthesis, context, f,
		checked_input(pg_prove_return(typing, left)), rr), PG_SYNTHESIS_REJECTED);
	/* A selected reflexive family over a line forms a square. Run the full
	 * pending instance -> recovered formation -> boundary pipeline. */
	const struct pg_evidence *base = pg_prove_universe(typing, context, 1);
	const struct pg_evidence *point = pg_prove_type_value(typing, pg_prove_universe(typing, context, 0));
	const struct pg_evidence *line = pg_prove_identity_type(typing, base, point, point);
	const struct pg_evidence *path = pg_prove_reflexivity(typing, base, point);
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, typing->graph) == 0);
	struct pg_coordinate coordinates[] = {{PG_AXIS, 0}, {PG_ENDPOINT_ZERO, 0}};
	const struct pg_dimension_map *face = pg_dimension_map(&dimensions, 1, 2, coordinates);
	uint64_t steps = synthesis.steps;
	struct pg_synthesis_job *line_family = pg_synthesis_reflexivity(&synthesis, context,
		checked_input(pg_prove_type_value(typing, line)));
	struct pg_synthesis_job *path_job = pg_synthesis_return(&synthesis, context, pg_prove_return(typing, path));
	struct pg_synthesis_job *square = pg_synthesis_identity_instance(&synthesis, context, pending_input(line_family), pending_input(path_job), pending_input(path_job));
	struct pg_pending *formation = pg_synthesis_identity_formation(&synthesis, pending_input(square));
	struct pg_pending *boundary = pg_synthesis_identity_face(&synthesis, context, pending_input(square), face);
	assert(square && formation && boundary && synthesis.steps == steps);
	assert(!pg_synthesis_result(square) && !pg_pending_result(formation) && !pg_pending_result(boundary));
	const struct pg_evidence *edge = complete_pending(&synthesis, boundary, PG_SYNTHESIS_DONE);
	same_judgement(edge, path);
	const struct pg_evidence *recovered = complete_pending(&synthesis, formation, PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(recovered) == PG_IDENTITY_FORM);
	assert(pg_evidence_subject(recovered)->core == pg_evidence_subject(pg_synthesis_result(square))->core);
	struct pg_pending *shared_face = pg_synthesis_identity_face(&synthesis, context, checked_input(recovered), face);
	assert(shared_face != boundary);
	assert(complete_pending(&synthesis, shared_face, PG_SYNTHESIS_DONE) == edge);
	pg_dimensions_destroy(&dimensions);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void cube_application_jobs(struct pg_typing *typing, size_t arity)
{
	/* A regression bound for this fixture, not a language evaluation limit. */
	unsigned budget = 1000000;
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, typing->graph) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *a = pg_binder(typing->graph), *x = pg_binder(typing->graph), *y = pg_binder(typing->graph);
	const struct pg_evidence *a_context = pg_prove_context_extension(typing, empty, a,
		pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *a_type = pg_prove_value_type(typing, pg_prove_variable(typing, a_context, a));
	const struct pg_evidence *source = pg_prove_context_extension(typing, a_context, x, a_type);
	const struct pg_evidence *domain = pg_prove_projection(typing, source, a_type);
	const struct pg_evidence *body_context = pg_prove_context_extension(typing, source, y, domain);
	const struct pg_evidence *body = pg_prove_return(typing, pg_prove_variable(typing, body_context, y));
	if (arity == 2) {
		const struct pg_object *z = pg_binder(typing->graph);
		const struct pg_evidence *inner_domain = pg_prove_projection(typing, body_context, domain);
		const struct pg_evidence *inner_context = pg_prove_context_extension(typing, body_context, z, inner_domain);
		const struct pg_evidence *inner_body = pg_prove_projection(typing, inner_context, body);
		body = pg_prove_lambda(typing, pg_prove_pi(typing, inner_context,
			pg_prove_classifier(typing, inner_context, inner_body)), inner_body);
	}
	const struct pg_evidence *function = pg_prove_lambda(typing,
		pg_prove_pi(typing, body_context,
			pg_prove_classifier(typing, body_context, body)), body);
	assert(function);
	for (size_t d = 1, count = 3; d <= 3; ++d, count *= 3) {
		const struct pg_binding_cube *cubes[] = {pg_binding_cube(&dimensions, d), pg_binding_cube(&dimensions, d)};
		const struct pg_dimension_map *order = pg_dimension_identity(&dimensions, d);
		const struct pg_evidence *context = pg_identity_cube_context(typing, &dimensions, source, 2, cubes, order);
		const struct pg_evidence *acted = pg_identity_cube_action(typing, &dimensions,
			source, function, 2, cubes, order);
		assert(context && acted);
		const struct pg_evidence *arguments[27];
		const struct pg_context *cursor = pg_evidence_context(context);
		for (size_t i = count; i; --i, cursor = cursor->parent)
			arguments[i - 1] = pg_prove_variable(typing, context, cursor->binder);
		for (size_t chunk = 1; chunk <= 64; chunk *= 64) {
			struct pg_whnf_work work;
			struct pg_synthesis synthesis;
			assert(pg_whnf_work_init(&work, typing->graph) == 0);
			assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
			struct pg_synthesis_input applied = checked_input(acted);
			for (size_t i = 0; i < count * arity; ++i)
				applied = pending_input(pg_synthesis_application(&synthesis, checked_input(context), applied, checked_input(arguments[i % count])));
			assert(applied.pending && !pg_synthesis_input_result(applied));
			for (size_t steps = 0; pg_synthesis_status(pg_pending_job(applied.pending)) == PG_SYNTHESIS_PENDING; steps += chunk) {
				assert(steps < budget);
				pg_synthesis_advance(&synthesis, chunk);
			}
			assert(pg_synthesis_status(pg_pending_job(applied.pending)) == PG_SYNTHESIS_DONE);
			const struct pg_evidence *exposed = complete_with_budget(&synthesis,
				pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, checked_input(context), checked_input(pg_synthesis_input_result(applied))).pending), PG_SYNTHESIS_DONE, budget);
			const struct pg_evidence *value = complete_with_budget(&synthesis,
				pg_synthesis_return(&synthesis, context, exposed), PG_SYNTHESIS_DONE, budget);
			value = complete_with_budget(&synthesis, pg_synthesis_normalize(&synthesis, context, value), PG_SYNTHESIS_DONE, budget);
			value = complete_with_budget(&synthesis, pg_synthesis_expect_inputs(&synthesis,
				(struct pg_synthesis_input){.checked = value}, (struct pg_synthesis_input){.checked = pg_prove_classifier(typing, context, arguments[count - 1])}),
				PG_SYNTHESIS_DONE, budget);
			same_judgement(value, arguments[count - 1]);
			assert(synthesis.steps < budget);
			printf("cube lambda application: arity %zu, dimension %zu, chunk %zu, %llu steps\n", arity, d, chunk,
				(unsigned long long)synthesis.steps);
			pg_synthesis_destroy(&synthesis);
			pg_whnf_work_destroy(&work);
		}
	}
	pg_dimensions_destroy(&dimensions);
}

static void wait_on(struct pg_synthesis *synthesis, struct pg_synthesis_job *parent,
	struct pg_synthesis_job *child)
{
	unsigned steps = 0;
	while (pg_synthesis_dependency(parent) != child) {
		assert(pg_synthesis_status(parent) == PG_SYNTHESIS_PENDING && ++steps < 1000);
		pg_synthesis_advance(synthesis, 1);
	}
}

static void accepted_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing), *proofs[2];
	const struct pg_object *x = pg_binder(typing->graph);
	for (size_t n = 0; n < 2; ++n) {
		const struct pg_evidence *domain = pg_prove_universe(typing, empty, n);
		const struct pg_evidence *context = pg_prove_context_extension(typing, empty, x, domain);
		const struct pg_evidence *codomain = pg_prove_return_type(typing,
			pg_prove_projection(typing, context, domain));
		proofs[n] = pg_prove_lambda(typing, pg_prove_pi(typing, context, codomain),
			pg_prove_return(typing, pg_prove_variable(typing, context, x)));
		assert(proofs[n]);
	}
	assert(pg_evidence_subject(proofs[0])->core == pg_evidence_subject(proofs[1])->core);
	assert(pg_evidence_classifier(proofs[0]) != pg_evidence_classifier(proofs[1]));
	size_t terms = typing->graph->terms.count, evidence = typing->proofs.count;
	struct pg_synthesis_input first = checked_input(proofs[0]), second = checked_input(proofs[1]);
	assert(pg_synthesis_input_result(first) == proofs[0] && pg_synthesis_input_result(second) == proofs[1]);
	assert(pg_synthesis_input_owned(&synthesis, first) && pg_synthesis_input_owned(&synthesis, second));
	assert(!pg_synthesis_input_owned(&synthesis, (struct pg_synthesis_input){0}));
	struct pg_typing foreign;
	assert(pg_typing_init(&foreign, typing->graph) == 0);
	assert(!pg_synthesis_input_owned(&synthesis, checked_input(pg_prove_empty_context(&foreign))));
	pg_typing_destroy(&foreign);
	pg_synthesis_advance(&synthesis, 100);
	assert(!synthesis.steps && !synthesis.ready && !synthesis.jobs.count);
	assert(typing->graph->terms.count == terms && typing->proofs.count == evidence);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	assert(pg_synthesis_root(&synthesis) == root);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "f", .length = 1};
	for (size_t i = 0; i < 2; ++i) {
		size_t jobs = synthesis.jobs.count;
		const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = proofs[i]});
		assert(scope && synthesis.jobs.count == jobs);
		assert(pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = proofs[i]}) == scope);
		assert(complete(&synthesis, request(&synthesis, scope, "main := f;"), PG_SYNTHESIS_DONE) == proofs[i]);
		/* Expression and projection requests reuse the accepted producer. */
		assert(synthesis.jobs.count == jobs + 2);
		if (!i) root = scope;
	}
	const char *prefixes[] = {"Low", "High"};
	const char *references[] = {"main := Low.f;", "main := High.f;"};
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_source_scope *exports = pg_synthesis_name(&synthesis,
			pg_synthesis_root(&synthesis), name, (struct pg_synthesis_input){.checked = proofs[i]});
		scope = pg_synthesis_namespace(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = prefixes[i], .length = strlen(prefixes[i])}, exports);
		assert(scope);
	}
	for (size_t i = 0; i < 2; ++i)
		assert(complete(&synthesis, request(&synthesis, scope, references[i]), PG_SYNTHESIS_DONE) == proofs[i]);
	root = pg_synthesis_root(&synthesis);
	const struct pg_source_scope *typed[2];
	struct pg_synthesis_job *resolved[2];
	struct pg_parser parser;
	struct pg_definition definition;
	const char *source = "main := f;";
	pg_parser_init(&parser, typing->graph, source, strlen(source));
	assert(pg_parser_next(&parser, &definition) == 1);
	for (size_t i = 0; i < 2; ++i) {
		typed[i] = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = proofs[i]});
		resolved[i] = pg_synthesis_request(&synthesis, typed[i], definition.expression);
		assert(complete(&synthesis, resolved[i], PG_SYNTHESIS_DONE) == proofs[i]);
	}
	assert(typed[0] != typed[1] && resolved[0] != resolved[1]);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, x,
		pg_prove_universe(typing, empty, 0));
	size_t bound_jobs = synthesis.jobs.count;
	const struct pg_source_scope *bound = pg_synthesis_bind(&synthesis, root, name, x, checked_input(context));
	assert(bound && bound->context.checked == context && !bound->context.pending);
	assert(synthesis.jobs.count == bound_jobs);
	struct pg_token intrinsic = {.kind = '#'};
	const struct pg_source_scope *space = pg_synthesis_namespace(&synthesis, root, intrinsic, typed[0]);
	assert(bound && bound != typed[0] && space);
	char spelling[] = "f";
	struct pg_token relocated = {.kind = PG_TOKEN_IDENT, .text = spelling, .length = 1, .line = 100, .offset = 256};
	terms = typing->graph->terms.count; evidence = typing->proofs.count;
	size_t jobs = synthesis.jobs.count, scopes = synthesis.scopes.count, reductions = work.jobs.count;
	uint64_t steps = synthesis.steps;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_synthesis_root(&synthesis) == root);
		assert(pg_synthesis_name(&synthesis, root, relocated, (struct pg_synthesis_input){.checked = proofs[0]}) == typed[0]);
		assert(pg_synthesis_bind(&synthesis, root, relocated, x, checked_input(context)) == bound);
		assert(pg_synthesis_namespace(&synthesis, root, intrinsic, typed[0]) == space);
		assert(pg_synthesis_request(&synthesis, pg_synthesis_name(&synthesis, root, relocated, (struct pg_synthesis_input){.checked = proofs[0]}),
			definition.expression) == resolved[0]);
		pg_synthesis_advance(&synthesis, 100);
	}
	assert(typing->graph->terms.count == terms && typing->proofs.count == evidence);
	assert(synthesis.jobs.count == jobs && synthesis.scopes.count == scopes);
	assert(work.jobs.count == reductions && synthesis.steps == steps);
	assert(pg_synthesis_namespace(&synthesis, root, intrinsic, typed[1]) != space);
	assert(pg_synthesis_name(&synthesis, typed[0], name, (struct pg_synthesis_input){.checked = proofs[0]}) != typed[0]);
	relocated.text = "g";
	assert(pg_synthesis_name(&synthesis, root, relocated, (struct pg_synthesis_input){.checked = proofs[0]}) != typed[0]);
	assert(pg_synthesis_bind(&synthesis, root, relocated, x, checked_input(context)) != bound);
	const struct pg_evidence *other_context = pg_prove_context_extension(typing, empty, x,
		pg_prove_universe(typing, empty, 1));
	assert(pg_synthesis_bind(&synthesis, root, name, x, checked_input(other_context)) != bound);
	const struct pg_object *fresh = pg_binder(typing->graph);
	other_context = pg_prove_context_extension(typing, empty, fresh,
		pg_prove_universe(typing, empty, 0));
	size_t binding_proofs = typing->proofs.count, binding_subjects = typing->occurrences.count;
	size_t binding_terms = typing->graph->terms.count;
	assert(pg_synthesis_bind(&synthesis, root, name, fresh, checked_input(other_context)) != bound);
	assert(typing->proofs.count == binding_proofs && typing->occurrences.count == binding_subjects);
	assert(typing->graph->terms.count == binding_terms);
	assert(!pg_typing_init(&foreign, typing->graph));
	const struct pg_evidence *foreign_empty = pg_prove_empty_context(&foreign);
	const struct pg_evidence *foreign_context = pg_prove_context_extension(&foreign, foreign_empty, fresh,
		pg_prove_universe(&foreign, foreign_empty, 0));
	assert(foreign_context && !pg_synthesis_bind(&synthesis, root, name, fresh, checked_input(foreign_context)));
	assert(!pg_synthesis_bind(&synthesis, root, name, x, checked_input(other_context)));
	assert(!pg_synthesis_bind(&synthesis, bound, name, fresh, checked_input(other_context)));
	pg_typing_destroy(&foreign);
	const struct pg_evidence *argument = pg_prove_type_value(typing, pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *returned = pg_prove_return(typing, argument);
	struct pg_synthesis_job *pending_function = request(&synthesis, typed[1], "main := f;");
	struct pg_synthesis_job *pending_argument = pg_synthesis_return(&synthesis, empty, returned);
	struct pg_synthesis_job *application = pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending_function)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending_argument)});
	assert(application && pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending_function)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending_argument)}) == application);
	assert(!pg_synthesis_result(application));
	const struct pg_evidence *result = complete(&synthesis, application, PG_SYNTHESIS_DONE);
	const struct pg_evidence *computed_argument = pg_synthesis_result(pending_argument);
	same_judgement(result, pg_prove_application(typing, proofs[1], computed_argument));
	struct pg_synthesis_input arg_job = checked_input(computed_argument);
	reductions = work.jobs.count;
	struct pg_synthesis_job *canonical = pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, second, arg_job);
	assert(complete(&synthesis, canonical, PG_SYNTHESIS_DONE) == result);
	assert(work.jobs.count == reductions);
	/* The same function Core at U0 cannot consume a value of U1. */
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, first, arg_job), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, arg_job, arg_job), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, second, (struct pg_synthesis_input){.checked = returned}), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = context}, second, arg_job), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_input thunked = checked_input(pg_prove_thunk(typing, proofs[1]));
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, thunked, arg_job), PG_SYNTHESIS_REJECTED);
	struct pg_parser empty_parser;
	pg_parser_init(&empty_parser, typing->graph, "", 0);
	const struct pg_syntax *empty_program = pg_parser_program(&empty_parser);
	assert(empty_program);
	struct pg_synthesis_job *namespace_only = pg_synthesis_request(&synthesis, root, empty_program);
	assert(!complete(&synthesis, namespace_only, PG_SYNTHESIS_DONE));
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(namespace_only)}, arg_job), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, (struct pg_synthesis_input){.checked = empty}, second, (struct pg_synthesis_input){.pending = pg_synthesis_pending(namespace_only)}), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static const struct pg_syntax *select_definition(struct pg_graph *graph,
	const struct pg_syntax *definitions, struct pg_token name)
{
	struct pg_syntax *member = pg_alloc(graph, sizeof(*member));
	struct pg_syntax *selection = pg_alloc(graph, sizeof(*selection));
	assert(member && selection);
	*member = (struct pg_syntax){.kind = PG_SYNTAX_ATOM, .token = name};
	*selection = (struct pg_syntax){.kind = PG_SYNTAX_QUALIFIED, .left = definitions, .right = member};
	return selection;
}

static void pending_names(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "id", .length = 2};
	struct pg_synthesis_job *export = program(&synthesis, root,
		"{{export:=&(\\A:@ => \\x:A => x);}}.export;");
	size_t jobs = synthesis.jobs.count, terms = typing->graph->terms.count, proofs = typing->proofs.count;
	const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(export)});
	assert(scope && !synthesis.steps && synthesis.jobs.count == jobs);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	for (size_t i = 0; i < 100; ++i) assert(pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(export)}) == scope);
	struct pg_synthesis_job *reference = request(&synthesis, scope, "main:=id;");
	wait_on(&synthesis, reference, export);
	const struct pg_evidence *answer = complete(&synthesis, reference, PG_SYNTHESIS_DONE);
	assert(answer == pg_synthesis_result(export));
	const struct pg_source_scope *accepted = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = answer});
	assert(accepted == pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = answer}));
	const struct pg_evidence *call = complete(&synthesis, request(&synthesis, scope,
		"main:=\\A:@ => \\x:A => id A x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	call = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, call), PG_SYNTHESIS_DONE);
	same_judgement(call, complete(&synthesis, request(&synthesis, root,
		"main:=\\A:@ => \\x:A => x;"), PG_SYNTHESIS_DONE));
	assert(!pg_synthesis_name(&synthesis, NULL, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(export)}));
	assert(!pg_synthesis_name(&synthesis, root, (struct pg_token){0}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(export)}));
	assert(!pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = NULL}));
	struct pg_synthesis foreign;
	assert(pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	assert(!pg_synthesis_name(&foreign, pg_synthesis_root(&foreign), name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(export)}));
	assert(!pg_synthesis_name(&synthesis, pg_synthesis_root(&foreign), name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(export)}));
	pg_synthesis_destroy(&foreign);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder,
		pg_prove_universe(typing, empty, 0));
	const struct pg_source_scope *open = pg_synthesis_bind(&synthesis, root, name, binder, checked_input(context));
	proofs = typing->proofs.count;
	size_t occurrences = typing->occurrences.count, maps = typing->context_maps.count;
	terms = typing->graph->terms.count;
	const struct pg_source_scope *projected = pg_synthesis_name(&synthesis, open, name, (struct pg_synthesis_input){.checked = answer});
	assert(projected && typing->proofs.count == proofs && typing->occurrences.count == occurrences);
	assert(typing->context_maps.count == maps && typing->graph->terms.count == terms);
	assert(projected == pg_synthesis_name(&synthesis, open, name, (struct pg_synthesis_input){.checked = answer}));
	same_judgement(complete(&synthesis, request(&synthesis, projected, "main:=id;"), PG_SYNTHESIS_DONE),
		pg_prove_projection(typing, context, answer));
	struct pg_synthesis_job *escaping = request(&synthesis, open, "main:=id;");
	scope = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(escaping)});
	/* A pending producer cannot export a variable out of its proof context. */
	complete(&synthesis, request(&synthesis, scope, "main:=id;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *escaped = complete(&synthesis, escaping, PG_SYNTHESIS_DONE);
	assert(!pg_prove_projection(typing, empty, escaped));
	assert(!pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = escaped}));
	const struct pg_object *sibling_binder = pg_binder(typing->graph);
	const struct pg_evidence *sibling_context = pg_prove_context_extension(typing, empty, sibling_binder,
		pg_prove_universe(typing, empty, 0));
	const struct pg_source_scope *sibling = pg_synthesis_bind(&synthesis, root, name, sibling_binder, checked_input(sibling_context));
	proofs = typing->proofs.count;
	assert(sibling && !pg_synthesis_name(&synthesis, sibling, name, (struct pg_synthesis_input){.checked = escaped}));
	assert(typing->proofs.count == proofs);
	assert(!pg_synthesis_name(&synthesis, root, name,
		(struct pg_synthesis_input){.checked = escaped}));
	assert(!pg_synthesis_name(&synthesis, root, name,
		(struct pg_synthesis_input){.checked = empty}));
	assert(!pg_synthesis_name(&synthesis, root, name,
		(struct pg_synthesis_input){.checked = empty}));
	struct pg_synthesis_job *not_term = program(&synthesis, root, "x:=@;");
	scope = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(not_term)});
	complete(&synthesis, request(&synthesis, scope, "main:=id;"), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_synthesis_job *failed = request(&synthesis, root, "main:=missing;");
	scope = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(failed)});
	complete(&synthesis, request(&synthesis, scope, "main:=id;"), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *cycle = program(&synthesis, root, "{{a:=b; b:=a;}}.a;");
	scope = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(cycle)});
	reference = request(&synthesis, scope, "main:=id;");
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(reference) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(reference));
	assert(!pg_synthesis_result(reference) && !synthesis.ready);
	uint64_t steps = synthesis.steps;
	size_t cycle_jobs = synthesis.jobs.count, cycle_terms = typing->graph->terms.count;
	size_t cycle_proofs = typing->proofs.count;
	assert(!pg_synthesis_operation_origin(reference));
	assert(!pg_synthesis_operation_declaration(reference));
	assert(synthesis.jobs.count == cycle_jobs && synthesis.steps == steps);
	assert(typing->graph->terms.count == cycle_terms && typing->proofs.count == cycle_proofs);
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("pending names: source export reuse, checked projection, failed/non-term inputs and cycle waiting passed");
}

static void reference_export_owners(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	assert(!pg_whnf_work_init(&work, typing->graph));
	for (size_t checked = 0; checked < 2; ++checked) {
		struct pg_synthesis synthesis;
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
		struct pg_synthesis_job *declaration = request(&synthesis, root, "main:=@{zero:*;succ:*->*;};");
		struct pg_synthesis_input input = {.pending = pg_synthesis_pending(declaration)};
		if (checked) input = checked_input(complete(&synthesis, declaration, PG_SYNTHESIS_DONE));
		const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, root,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Nat", .length = 3}, input);
		struct pg_synthesis_job *alias = request(&synthesis, scope, "main:=Nat;");
		assert(pg_synthesis_work_role(alias)->size <= 4 * sizeof(void *));
		scope = pg_synthesis_name(&synthesis, root,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Alias", .length = 5},
			(struct pg_synthesis_input){.pending = pg_synthesis_pending(alias)});
		struct pg_synthesis_job *member = request(&synthesis, scope, "main:=Alias.zero;");
		pg_synthesis_advance(&synthesis, 0);
		assert(!pg_synthesis_result(member));
		const struct pg_evidence *answer = complete(&synthesis, member, PG_SYNTHESIS_DONE);
		assert(answer && pg_synthesis_result(alias) == pg_synthesis_result(declaration));
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
		uint64_t steps = synthesis.steps;
		assert(pg_synthesis_result(member) == answer);
		assert(synthesis.jobs.count == jobs && typing->proofs.count == proofs && synthesis.steps == steps);
		pg_synthesis_destroy(&synthesis);
	}
	pg_whnf_work_destroy(&work);
	puts("reference exports: pending and checked declarations borrow metadata through aliases without another scope cache");
}

static void source_imports(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "id", .length = 2};
	struct pg_synthesis_job *provider = program(&synthesis, root,
		"{{export:=&(\\A:@ => \\x:A => x);}}.export;");
	const struct pg_source_scope *bindings = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(provider)});
	const struct pg_source_scope *scope = pg_synthesis_import_scope(&synthesis, root, bindings);
	assert(scope && !synthesis.steps);
	assert(pg_synthesis_import_scope(&synthesis, root, bindings) == scope);
	assert(pg_synthesis_import_scope(&synthesis, root, root) != scope);
	struct pg_synthesis_job *client = program(&synthesis, scope,
		"import id; import id; id::(A:@)->A->A; main:=id;");
	assert(pg_synthesis_status(provider) == PG_SYNTHESIS_PENDING);
	complete(&synthesis, client, PG_SYNTHESIS_DONE);
	const struct pg_evidence *answer = pg_synthesis_result(provider);
	assert(answer && pg_synthesis_result(pg_synthesis_definition(client,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "main", .length = 4})) == answer);
	assert(!pg_synthesis_definition(client, name));
	const struct pg_syntax_item *item;
	struct pg_synthesis_job *imported[2], *obligation;
	for (size_t i = 0; i < 2; ++i) {
		assert(pg_synthesis_definition_entry(client, i, &item, &imported[i]) == 1);
		assert(item->operation == PG_SYNTAX_IMPORT && imported[i]);
	}
	assert(imported[0] == imported[1]);
	assert(!imported[0]->result && !provider->result);
	struct pg_synthesis_input output = forwarded_output(imported[0]);
	assert(output.pending && pg_synthesis_input_result(output) == answer);
	uint64_t read_steps = synthesis.steps;
	size_t proofs = typing->proofs.count;
	assert(pg_synthesis_result(imported[0]) == answer);
	assert(synthesis.steps == read_steps && typing->proofs.count == proofs);
	assert(pg_synthesis_definition_entry(client, 2, &item, &obligation) == 1);
	assert(item->operation == PG_TOKEN_EXPECT && obligation != imported[0]);
	assert(pg_synthesis_status(obligation) == PG_SYNTHESIS_DONE);
	size_t counts[2];
	const char *repeated[] = {"import id;", "import id; import id; import id;"};
	for (size_t i = 0; i < 2; ++i) {
		size_t jobs = synthesis.jobs.count;
		complete(&synthesis, program(&synthesis, scope, repeated[i]), PG_SYNTHESIS_DONE);
		counts[i] = synthesis.jobs.count - jobs;
	}
	assert(counts[0] == counts[1]);
	assert(complete(&synthesis, request(&synthesis, scope,
		"{{import id;}}.id;"), PG_SYNTHESIS_DONE) == answer);
	complete(&synthesis, request(&synthesis, scope, "main:=id;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *call = complete(&synthesis, request(&synthesis, scope,
		"{{import id; f:=&(\\A:@ => \\x:A => id A x);}}.f;"), PG_SYNTHESIS_DONE);
	call = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, call), PG_SYNTHESIS_DONE);
	same_judgement(call, answer);
	const char *shadowed[] = {
		"{{import id; id:=@;}}.id;",
		"{{id:=@; import id;}}.id;"
	};
	for (size_t i = 0; i < sizeof(shadowed) / sizeof(*shadowed); ++i)
		assert(complete(&synthesis, request(&synthesis, scope, shadowed[i]), PG_SYNTHESIS_DONE)
			== pg_prove_universe(typing, empty, 0));
	struct pg_token module_name = {.kind = PG_TOKEN_IDENT, .text = "Client", .length = 6};
	const struct pg_source_scope *exports = pg_synthesis_module_namespace(&synthesis, root, module_name, client);
	assert(complete(&synthesis, request(&synthesis, exports, "main:=Client.main;"), PG_SYNTHESIS_DONE) == answer);
	complete(&synthesis, request(&synthesis, exports, "main:=Client.id;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, program(&synthesis, pg_synthesis_import_scope(&synthesis, root, exports),
		"import Client;"), PG_SYNTHESIS_UNSUPPORTED);
	complete(&synthesis, program(&synthesis, root, "import id;"), PG_SYNTHESIS_UNSUPPORTED);
	complete(&synthesis, program(&synthesis, pg_synthesis_import_scope(&synthesis, scope, root),
		"import id;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, program(&synthesis, scope, "import absent;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, program(&synthesis, scope, "import id; id::@;"), PG_SYNTHESIS_REJECTED);
	/* Importing a raw computation is naming, not assignment-time quotation. */
	struct pg_synthesis_job *raw = request(&synthesis, root, "main:=\\A:@ => \\x:A => x;");
	bindings = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(raw)});
	const struct pg_source_scope *raw_scope = pg_synthesis_import_scope(&synthesis, root, bindings);
	const struct pg_evidence *raw_answer = complete(&synthesis, request(&synthesis, raw_scope,
		"{{import id;}}.id;"), PG_SYNTHESIS_DONE);
	assert(raw_answer == pg_synthesis_result(raw));
	assert(pg_evidence_judgement(pg_synthesis_result(raw)) == PG_JUDGEMENT_COMPUTATION);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder,
		pg_prove_universe(typing, empty, 0));
	const struct pg_source_scope *open = pg_synthesis_bind(&synthesis, root, name, binder, checked_input(context));
	const struct pg_source_scope *open_imports = pg_synthesis_import_scope(&synthesis, open,
		pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = answer}));
	same_judgement(complete(&synthesis, request(&synthesis, open_imports,
		"{{import id;}}.id;"), PG_SYNTHESIS_DONE), pg_prove_projection(typing, context, answer));
	assert(!pg_synthesis_import_scope(&synthesis, root, open));
	assert(!pg_synthesis_import_scope(&synthesis, root, NULL));
	assert(!pg_synthesis_import_scope(&synthesis, NULL, bindings));
	struct pg_synthesis foreign;
	assert(pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	assert(!pg_synthesis_import_scope(&synthesis, root, pg_synthesis_root(&foreign)));
	assert(!pg_synthesis_import_scope(&synthesis, pg_synthesis_root(&foreign), bindings));
	pg_synthesis_destroy(&foreign);
	assert(!pg_synthesis_name(&synthesis, root, name,
		(struct pg_synthesis_input){.checked = empty}));
	struct pg_synthesis_job *invalid[] = {
		request(&synthesis, open, "main:=id;"),
		program(&synthesis, root, "x:=@;"),
		request(&synthesis, root, "main:=absent;")
	};
	enum pg_synthesis_status statuses[] = {PG_SYNTHESIS_REJECTED,
		PG_SYNTHESIS_UNSUPPORTED, PG_SYNTHESIS_REJECTED};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
		bindings = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(invalid[i])});
		scope = pg_synthesis_import_scope(&synthesis, root, bindings);
		complete(&synthesis, program(&synthesis, scope, "import id; id:=@;"), statuses[i]);
	}
	provider = program(&synthesis, root, "{{a:=b; b:=a;}}.a;");
	bindings = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(provider)});
	scope = pg_synthesis_import_scope(&synthesis, root, bindings);
	client = program(&synthesis, scope, "import id; import id; main:=id;");
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(client) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(client));
	assert(!synthesis.ready);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("source imports: selected pending symbols, repeated imports, shadowing, closure and shared dependencies passed");
}

static void definition_selections(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	const char *source = "left:=id; right:=id; id:=&(\\A:@ => \\x:A => x); id::(A:@)->A->A;";
	struct pg_parser parser;
	pg_parser_init(&parser, typing->graph, source, strlen(source));
	const struct pg_syntax *definitions = pg_parser_program(&parser);
	assert(definitions);
	struct pg_token left = {.kind = PG_TOKEN_IDENT, .text = "left", .length = 4};
	struct pg_token right = {.kind = PG_TOKEN_IDENT, .text = "right", .length = 5};
	struct pg_synthesis_job *selected = pg_synthesis_request(&synthesis, scope, select_definition(typing->graph, definitions, left));
	struct pg_synthesis_job *module = pg_synthesis_request(&synthesis, scope, definitions);
	const struct pg_syntax_item *item = NULL;
	struct pg_synthesis_job *producer = NULL, *registered[4] = {0};
	size_t initial_jobs = synthesis.jobs.count, initial_scopes = synthesis.scopes.count;
	size_t initial_terms = typing->graph->terms.count, initial_proofs = typing->proofs.count;
	uint64_t initial_steps = synthesis.steps;
	for (size_t i = 0; i < 4; ++i) {
		assert(pg_synthesis_definition_entry(module, i, &item, &producer) == 1);
		assert(item == &definitions->items[i] && !producer);
		assert(pg_synthesis_definition_entry(selected, i, &item, &producer) == 1);
		assert(item == &definitions->items[i] && !producer);
	}
	assert(item->operation == PG_TOKEN_EXPECT);
	assert(pg_synthesis_definition_entry(module, 4, &item, &producer) == 0);
	assert(synthesis.jobs.count == initial_jobs && synthesis.scopes.count == initial_scopes);
	assert(typing->graph->terms.count == initial_terms && typing->proofs.count == initial_proofs);
	assert(synthesis.steps == initial_steps);
	while (pg_synthesis_status(selected) == PG_SYNTHESIS_PENDING) {
		assert(synthesis.steps < initial_steps + 10000);
		pg_synthesis_advance(&synthesis, 1);
		if (pg_synthesis_status(selected) == PG_SYNTHESIS_PENDING) {
			assert(!pg_synthesis_result(selected));
			assert(!forwarded_output(selected).pending);
		}
		for (size_t i = 0; i < 4; ++i) {
			assert(pg_synthesis_definition_entry(selected, i, &item, &producer) == 1);
			if (registered[i]) assert(producer == registered[i]);
			registered[i] = producer;
		}
	}
	const struct pg_evidence *answer = complete(&synthesis, selected, PG_SYNTHESIS_DONE);
	assert(!selected->result);
	struct pg_synthesis_input output = forwarded_output(selected);
	assert(output.pending == pg_synthesis_pending(registered[0]));
	assert(pg_synthesis_input_result(output) == answer);
	complete(&synthesis, module, PG_SYNTHESIS_DONE);
	for (size_t i = 0; i < 4; ++i) {
		assert(pg_synthesis_definition_entry(module, i, &item, &producer) == 1);
		assert(producer && producer == registered[i]);
		assert(pg_synthesis_status(producer) == PG_SYNTHESIS_DONE);
		if (item->operation == PG_TOKEN_ASSIGN)
			assert(pg_synthesis_definition(module, item->name) == producer);
	}
	assert(pg_synthesis_definition_entry(producer, 0, &item, &producer) == -1);
	assert(pg_synthesis_definition(selected, left) == pg_synthesis_definition(module, left));
	assert(pg_synthesis_definition(selected, right) == pg_synthesis_definition(module, right));
	size_t jobs = synthesis.jobs.count, scopes = synthesis.scopes.count;
	size_t terms = typing->graph->terms.count, proofs = typing->proofs.count, reductions = work.jobs.count;
	struct pg_synthesis_job *second = pg_synthesis_request(&synthesis, scope, select_definition(typing->graph, definitions, right));
	assert(complete(&synthesis, second, PG_SYNTHESIS_DONE) == answer);
	assert(!second->result);
	assert(pg_synthesis_definition(second, left) == pg_synthesis_definition(module, left));
	assert(synthesis.jobs.count == jobs + 1 && synthesis.scopes.count == scopes);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs && work.jobs.count == reductions);
	/* Shared immutable annotation inputs produce one obligation, not a fresh
	 * synthetic name/EXPECT tree per module entry. */
	struct pg_syntax *repeated = pg_alloc(typing->graph, sizeof(*repeated));
	struct pg_syntax_item *items = pg_alloc(typing->graph, 5 * sizeof(*items));
	assert(repeated && items);
	*repeated = *definitions;
	memcpy(items, definitions->items, 4 * sizeof(*items));
	items[4] = items[3];
	repeated->items = items;
	repeated->item_count = 5;
	struct pg_synthesis_job *repeated_module = pg_synthesis_request(&synthesis, scope, repeated);
	complete(&synthesis, repeated_module, PG_SYNTHESIS_DONE);
	struct pg_synthesis_job *first_check, *second_check;
	assert(pg_synthesis_definition_entry(repeated_module, 3, &item, &first_check) == 1);
	assert(pg_synthesis_definition_entry(repeated_module, 4, &item, &second_check) == 1);
	assert(first_check && first_check == second_check);
	const char *invalid[] = {"left:=@; right:=missing;", "left:=@; right:=@; right::@;",
		"left:=@; right:=@; left:=@;"};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
		pg_parser_init(&parser, typing->graph, invalid[i], strlen(invalid[i]));
		definitions = pg_parser_program(&parser);
		assert(definitions);
		module = pg_synthesis_request(&synthesis, scope, definitions);
		selected = pg_synthesis_request(&synthesis, scope, select_definition(typing->graph, definitions, left));
		second = pg_synthesis_request(&synthesis, scope, select_definition(typing->graph, definitions, right));
		complete(&synthesis, selected, PG_SYNTHESIS_REJECTED);
		complete(&synthesis, second, PG_SYNTHESIS_REJECTED);
		complete(&synthesis, module, PG_SYNTHESIS_REJECTED);
		for (size_t j = 0; j < definitions->item_count; ++j) {
			assert(pg_synthesis_definition_entry(module, j, &item, &producer) == 1);
			assert(item == &definitions->items[j]);
		}
		assert(pg_synthesis_definition(selected, left) == pg_synthesis_definition(second, left));
	}
	source = "left:=@; a:=b; b:=a;";
	pg_parser_init(&parser, typing->graph, source, strlen(source));
	definitions = pg_parser_program(&parser);
	assert(definitions);
	selected = pg_synthesis_request(&synthesis, scope, select_definition(typing->graph, definitions, left));
	second = pg_synthesis_request(&synthesis, scope, select_definition(typing->graph, definitions, right));
	/* A missing member rejects even when a different definition is pending. */
	complete(&synthesis, second, PG_SYNTHESIS_REJECTED);
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(selected) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(selected));
	assert(pg_synthesis_status(pg_synthesis_definition(selected, left)) == PG_SYNTHESIS_DONE);
	assert(!pg_synthesis_result(selected) && !synthesis.ready);
	assert(!forwarded_output(selected).pending && !selected->result);
	assert(pg_synthesis_definition_entry(selected, 1, &item, &producer) == 1);
	assert(producer && pg_synthesis_status(producer) == PG_SYNTHESIS_PENDING);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
	module = program(&synthesis, pg_synthesis_root(&synthesis),
		"id:=\\A:@ => \\x:A => x; id::(A:@)->A->A;");
	complete(&synthesis, module, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_definition_entry(module, 0, &item, &producer) == 1);
	const struct pg_evidence *stored = pg_synthesis_result(producer);
	assert(pg_evidence_judgement(stored) == PG_JUDGEMENT_VALUE);
	assert(pg_synthesis_definition_entry(module, 1, &item, &producer) == 1);
	assert(pg_evidence_subject(pg_synthesis_result(producer))->core ==
		pg_evidence_subject(pg_prove_force(typing, stored))->core);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("definition selections: shared producers, whole-module checking and pending/missing boundaries passed");
}

static void retained_module_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	assert(!pg_whnf_work_init(&work, typing->graph));
	for (size_t wrong = 0; wrong < 3; ++wrong) {
		struct pg_synthesis synthesis;
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
		const char *source = "id:=&(\\A:@ => \\x:A => x); id::(A:@)->A->A;";
		struct pg_parser parser;
		pg_parser_init(&parser, typing->graph, source, strlen(source));
		const struct pg_syntax *syntax = pg_parser_program(&parser);
		assert(syntax);
		struct pg_synthesis_job *module = pg_synthesis_request(&synthesis, scope, syntax);
		const struct pg_source_scope *local = pg_synthesis_definition_scope(&synthesis, scope, syntax);
		struct pg_synthesis_job *definition = pg_synthesis_definition_request(&synthesis, scope, syntax, syntax->items[0].expression);
		struct pg_synthesis_job *type = pg_synthesis_request(&synthesis, local, syntax->items[1].expression);
		struct pg_synthesis_job *check = pg_synthesis_source_expect(&synthesis, local, (struct pg_synthesis_input){.pending = pg_synthesis_pending(definition)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(type)});
		assert(module && definition && type && check);
		uint64_t steps = synthesis.steps;
		size_t proofs = typing->proofs.count;
		assert(!pg_synthesis_retain_definition_input(&synthesis, module, 0, wrong == 1 ? type : definition));
		assert(!pg_synthesis_retain_definition_input(&synthesis, module, 1, wrong == 2 ? definition : check));
		assert(!pg_synthesis_retain_definition_input(&synthesis, module, 1, wrong == 2 ? definition : check));
		assert(pg_synthesis_retain_definition_input(&synthesis, module, 1, type) == -1);
		assert(pg_synthesis_retain_definition_input(&synthesis, module, 2, check) == -1);
		assert(pg_synthesis_retain_definition_input(&synthesis, definition, 0, check) == -1);
		assert(synthesis.steps == steps && typing->proofs.count == proofs);
		assert(!pg_synthesis_result(module));
		const struct pg_syntax_item *item;
		struct pg_synthesis_job *retained;
		assert(pg_synthesis_definition_entry(module, 1, &item, &retained) == 1);
		assert(item == &syntax->items[1] && retained == (wrong == 2 ? definition : check));
		complete(&synthesis, module, wrong ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
		if (!wrong) assert(pg_synthesis_status(check) == PG_SYNTHESIS_DONE);
		pg_synthesis_destroy(&synthesis);
	}
	pg_whnf_work_destroy(&work);
	puts("retained module inputs: unaccepted edges, canonical registration and mismatched producers checked");
}

static void definition_owner_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const char *source = "value:=@; main:=value;";
	struct pg_parser parser;
	pg_parser_init(&parser, typing->graph, source, strlen(source));
	const struct pg_syntax *syntax = pg_parser_program(&parser);
	assert(syntax);
	struct pg_synthesis_job *module = pg_synthesis_request(&synthesis, root, syntax);
	struct pg_synthesis_job *registration = pg_synthesis_prepare_module(&synthesis, module);
	struct pg_synthesis_job *definition = pg_synthesis_definition_request(&synthesis, root, syntax, syntax->items[0].expression);
	const struct pg_source_scope *scope = pg_synthesis_prepared_environment(registration), *incoming;
	const struct pg_syntax *definitions, *expression;
	assert(scope && scope == pg_synthesis_prepared_environment(definition));
	assert(!pg_synthesis_definition_input(&synthesis, definition, &incoming, &definitions, &expression));
	assert(incoming == root && definitions == syntax && expression == syntax->items[0].expression);
	assert(pg_synthesis_definition_input(&other, definition, &incoming, &definitions, &expression) == -1);
	assert(!pg_synthesis_definition_request(&synthesis, pg_synthesis_root(&other), syntax, expression));
	/* A definition never allocates the expression/Match/constructor layout. */
	assert(pg_synthesis_work_role(definition)->size <= 2 * sizeof(void *));
	/* Registration owns the name index; a module owns only its checking cursor. */
	assert(pg_synthesis_work_role(module)->size <= 2 * sizeof(void *));
	assert(pg_synthesis_work_role(registration) != pg_synthesis_work_role(module));
	assert(pg_synthesis_work_role(registration)->size == sizeof(struct pg_index) + 5 * sizeof(void *));
	assert((const void *)scope->definitions == registration && scope->registration == registration);
	struct pg_source_environment environment;
	assert(!pg_synthesis_environment_input(&synthesis, scope, &environment));
	assert(environment.definitions == syntax && environment.registration == registration);
	assert(!pg_synthesis_intern_scope(&other, (struct pg_source_scope){
		.parent = pg_synthesis_root(&other), .context = checked_input(pg_prove_empty_context(typing)),
		.definitions = (void *)registration}));
	assert(!pg_synthesis_intern_scope(&synthesis, (struct pg_source_scope){
		.parent = root, .context = root->context, .definitions = (void *)definition}));
	size_t jobs = synthesis.jobs.count, scopes = synthesis.scopes.count, proofs = typing->proofs.count;
	assert(pg_synthesis_definition_request(&synthesis, root, syntax, expression) == definition);
	assert(pg_synthesis_definition_scope(&synthesis, root, syntax) == scope);
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && jobs == synthesis.jobs.count && scopes == synthesis.scopes.count && proofs == typing->proofs.count);
	struct pg_synthesis_job *body;
	assert(pg_synthesis_definition_body(&synthesis, definition, &body) == -1);
	while (pg_synthesis_status(registration) == PG_SYNTHESIS_PENDING) {
		assert(synthesis.steps < 100);
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(pg_synthesis_status(registration) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(definition) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(definition));
	struct pg_definition_frontier frontier;
	assert(!pg_synthesis_definition_frontier(&synthesis, registration, &frontier));
	assert(frontier.complete && frontier.entries[0] == definition && frontier.activated == 2);
	assert(pg_synthesis_definition(registration, syntax->items[0].name) == definition);
	assert(!pg_synthesis_definition_body(&synthesis, definition, &body) && !body);
	/* Closed literals share identical typed contexts, not lexical name maps. */
	body = pg_synthesis_request(&synthesis, scope, expression);
	assert(pg_synthesis_request(&synthesis, root, expression) == body);
	struct pg_synthesis_job *wrong = request(&synthesis, root, "v:=#1;");
	assert(pg_synthesis_definition_resume_body(&synthesis, definition, wrong) == -1);
	assert(!pg_synthesis_definition_resume_body(&synthesis, definition, body));
	assert(pg_synthesis_definition_resume_body(&synthesis, definition, body) == -1);
	complete(&synthesis, module, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(definition) == pg_synthesis_result(body));
	assert(pg_synthesis_prepared_environment(definition) == scope);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("definition owners: compact state, borrowed inputs, dormant registration, zero fuel and body scope checked");
}

static void lexical_owner_storage(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const char *source[] = {"v:=missing;", "v:=missing.field;",
		"v:=missing @zero=>#1;", "{{ value:=#1; }}.value",
		"v:=@missing;"};
	size_t slots[] = {5, 5, 8, 5, 2};
	const struct pg_synthesis_work_class *roles[5];
	for (size_t i = 0; i < 5; ++i) {
		struct pg_synthesis_job *job = i == 3 ? program(&synthesis, root, source[i])
			: request(&synthesis, root, source[i]);
		const struct pg_source_scope *scope;
		const struct pg_syntax *syntax;
		assert(!pg_synthesis_source_input(&synthesis, job, &scope, &syntax));
		assert(scope == root && job->inputs[0] == scope && job->inputs[1] == syntax);
		roles[i] = pg_synthesis_work_role(job);
		assert(roles[i]->size <= slots[i] * sizeof(void *));
		assert(pg_synthesis_is_match(job) == (i == 2));
		size_t jobs = synthesis.jobs.count, refs = synthesis.source_references.count;
		size_t proofs = typing->proofs.count, terms = typing->graph->terms.count;
		assert(pg_synthesis_request(&synthesis, root, syntax) == job);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && !pg_synthesis_result(job));
		assert(jobs == synthesis.jobs.count && refs == synthesis.source_references.count);
		assert(proofs == typing->proofs.count && terms == typing->graph->terms.count);
		assert(pg_synthesis_source_input(&other, job, &scope, &syntax) == -1);
		assert(!pg_synthesis_request(&synthesis, pg_synthesis_root(&other), job->inputs[1]));
		if (i == 3) {
			const struct pg_evidence *context = pg_prove_context_extension(typing,
				pg_synthesis_scope_context(root), pg_binder(typing->graph),
				pg_prove_universe(typing, pg_synthesis_scope_context(root), 0));
			assert(context && !pg_synthesis_member_at(&synthesis, root, job->inputs[1],
				NULL, pg_evidence_context(context)));
		}
	}
	assert(roles[0] == roles[1]);
	for (size_t i = 1; i < 5; ++i)
		for (size_t j = i + 1; j < 5; ++j) assert(roles[i] != roles[j]);
	const char *return_source = "v:=#1 @#return x=>x;";
	struct pg_parser parser;
	struct pg_definition definition;
	pg_parser_init(&parser, typing->graph, return_source, strlen(return_source));
	assert(pg_parser_next(&parser, &definition) == 1);
	const struct pg_syntax *returned = definition.expression;
	struct pg_synthesis_job *sequence = pg_synthesis_return_handler(&synthesis, root, returned);
	assert(sequence && sequence->input_count == 6);
	assert(pg_synthesis_sequence(&synthesis, pg_synthesis_work_dependency(sequence, 0),
		pg_synthesis_work_dependency(sequence, 2), pg_synthesis_work_dependency(sequence, 4)) == sequence);
	size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
	assert(pg_synthesis_request(&synthesis, root, returned) == sequence);
	assert(pg_synthesis_return_handler(&synthesis, root, returned) == sequence);
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.jobs.count == jobs && typing->proofs.count == proofs && !synthesis.steps);
	assert(!pg_synthesis_result(sequence));
	borrowed_result(sequence, complete(&synthesis, sequence, PG_SYNTHESIS_DONE));
	pg_synthesis_destroy(&other); pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("lexical owners: private state, borrowed keys, exact reuse, zero fuel and module/member separation passed");
}

static void source_oracle_owners(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	assert(!pg_whnf_work_init(&work, typing->graph));
	for (uint64_t chunk = 1; chunk <= 17; chunk += 16) {
		struct pg_synthesis synthesis, other;
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_source_scope *root = pg_synthesis_root(&synthesis), *scope;
		const struct pg_syntax *syntax;
		struct pg_synthesis_job *quote = request(&synthesis, root, "v:=&(\\x:@ => x);");
		assert(!pg_synthesis_source_input(&synthesis, quote, &scope, &syntax));
		assert(scope == root && syntax->kind == PG_SYNTAX_QUOTE);
		const struct pg_syntax *lambda_syntax = syntax->left;
		struct pg_synthesis_job *lambda = pg_synthesis_request(&synthesis, root, lambda_syntax);
		assert(pg_synthesis_work_role(lambda)->size == sizeof(void *));
		assert(pg_synthesis_work_role(quote)->size == 2 * sizeof(void *));
		assert(pg_synthesis_work_role(lambda) != pg_synthesis_work_role(quote));
		assert(!pg_synthesis_source_input(&synthesis, lambda, &scope, &syntax));
		assert(scope == root && syntax == lambda_syntax);
		assert(pg_synthesis_source_input(&other, quote, &scope, &syntax) == -1);
		assert(!pg_synthesis_source_lambda(&synthesis, root, lambda_syntax->right));
		assert(!pg_synthesis_source_quote(&synthesis, root, lambda_syntax));
		assert(!pg_synthesis_source_lambda(&synthesis, pg_synthesis_root(&other), lambda_syntax));
		struct pg_synthesis_job *binding = pg_synthesis_binding(&synthesis, root, lambda_syntax);
		const struct pg_source_scope *inner = pg_synthesis_binding_scope(binding);
		struct pg_synthesis_job *body = pg_synthesis_request(&synthesis, inner, lambda_syntax->right);
		struct pg_synthesis_job *rule = pg_synthesis_lambda_body(&synthesis, pending_input(binding), pending_input(body));
		assert(pg_synthesis_source_input(&synthesis, rule, &scope, &syntax) == -1);
		struct pg_synthesis_job *pi = request(&synthesis, root, "type:=(x:@)->x;");
		assert(pg_synthesis_work_role(pi)->size == 3 * sizeof(void *));
		assert(!pg_synthesis_source_input(&synthesis, pi, &scope, &syntax));
		assert(scope == root && syntax->kind == PG_SYNTAX_PI);
		assert(pg_synthesis_source_pi(&synthesis, root, syntax) == pi);
		assert(!pg_synthesis_source_pi(&synthesis, root, lambda_syntax));
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
		assert(pg_synthesis_source_lambda(&synthesis, root, lambda_syntax) == lambda);
		assert(pg_synthesis_request(&synthesis, root, quote->inputs[1]) == quote);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && jobs == synthesis.jobs.count && proofs == typing->proofs.count);
		assert(!pg_synthesis_quote_operand(quote) && !pg_synthesis_result(lambda));
		while (!pg_synthesis_work_project(quote).rule) {
			assert(synthesis.steps < 200);
			assert(!quote->result && !lambda->result);
			pg_synthesis_advance(&synthesis, 1);
		}
		assert(pg_synthesis_quote_operand(quote) == lambda && pg_synthesis_source_origin(quote) == lambda);
		assert(pg_synthesis_work_project(lambda).rule == rule);
		const struct pg_derivation_input *construction = pg_synthesis_plain_derivation(pg_synthesis_work_project(quote).rule);
		assert(construction && construction->rule == PG_THUNK_INTRO);
		for (unsigned i = 0; pg_synthesis_status(quote) == PG_SYNTHESIS_PENDING; ++i) {
			assert(i < 1000);
			assert(!quote->result && !lambda->result);
			pg_synthesis_advance(&synthesis, chunk);
		}
		assert(pg_synthesis_status(quote) == PG_SYNTHESIS_DONE);
		assert(!quote->result && !lambda->result);
		assert(forwarded_output(lambda).pending == pg_synthesis_pending(rule));
		assert(pg_synthesis_result(quote) == pg_synthesis_result(pg_synthesis_work_project(quote).rule));
		assert(pg_synthesis_result(lambda) == pg_synthesis_result(rule));
		const struct pg_term *content;
		assert(pg_thunk_type_view(pg_evidence_classifier(pg_synthesis_result(quote)), &content));
		assert(content == pg_evidence_classifier(pg_synthesis_result(lambda)));
		complete(&synthesis, pi, PG_SYNTHESIS_DONE);
		const struct pg_term *domain, *codomain;
		const struct pg_object *binder;
		assert(pg_pi_view(pg_evidence_subject(pg_synthesis_result(pi))->core, &domain, &binder, &codomain));
		assert(domain == pg_universe(typing->graph, 0));
		assert(codomain == total_return_type(typing->graph, pg_reference(typing->graph, binder)));
		const char *blocks[] = {"v:={@;x:=@;x;};", "v:={x:=@;missing;}.x;"};
		for (size_t i = 0; i < 2; ++i) {
			struct pg_synthesis_job *block = request(&synthesis, root, blocks[i]);
			assert(!pg_synthesis_source_input(&synthesis, block, &scope, &syntax));
			assert(scope == root && pg_synthesis_block_syntax(syntax));
			assert(pg_synthesis_work_role(block)->size == 2 * sizeof(size_t) + 4 * sizeof(void *) + sizeof(struct pg_index));
			assert(pg_synthesis_work_role(block) != pg_synthesis_work_role(body));
			assert(pg_synthesis_source_block(&synthesis, root, syntax) == block);
			assert(!pg_synthesis_source_block(&synthesis, pg_synthesis_root(&other), syntax));
			assert(!pg_synthesis_source_block(&synthesis, root, lambda_syntax));
			assert(!pg_synthesis_block_scope(body, 0) && !pg_synthesis_block_scope(block, 0));
			size_t count = synthesis.jobs.count;
			uint64_t steps = synthesis.steps;
			pg_synthesis_advance(&synthesis, 0);
			assert(synthesis.steps == steps && synthesis.jobs.count == count);
			assert(!pg_synthesis_result(block) && !forwarded_output(block).pending);
			struct pg_synthesis_projection projection = pg_synthesis_work_project(block);
			assert(projection.preparing && !projection.rule && projection.value_kind == 0);
			while (pg_synthesis_status(block) == PG_SYNTHESIS_PENDING) {
				assert(synthesis.steps < steps + 1000 && !block->result);
				pg_synthesis_advance(&synthesis, chunk);
			}
			assert(pg_synthesis_status(block) == PG_SYNTHESIS_DONE && !block->result);
			projection = pg_synthesis_work_project(block);
			assert(!projection.preparing && projection.rule);
			assert(forwarded_output(block).pending == pg_synthesis_pending(projection.rule));
			assert(pg_synthesis_result(block) == pg_synthesis_result(projection.rule));
			assert(pg_evidence_judgement(pg_synthesis_result(block)) == PG_JUDGEMENT_COMPUTATION);
			assert(pg_synthesis_block_scope(block, 0) == root);
			assert(!pg_synthesis_block_scope(block, pg_synthesis_block_end(syntax)));
			if (!i) assert(pg_synthesis_block_scope(block, 2)->parent == root);
		}
		const char *invalid_blocks[] = {"v:={x:=@;x:=@;x;};", "v:={x:=@;}.missing;", "v:={x:@:=#1;x;};"};
		for (size_t i = 0; i < 3; ++i) {
			struct pg_synthesis_job *block = request(&synthesis, root, invalid_blocks[i]);
			complete(&synthesis, block, PG_SYNTHESIS_REJECTED);
			assert(!block->result && !pg_synthesis_result(block));
		}
		/* An IH demand reads its Lambda callee's actual checked output. */
		complete(&synthesis, program(&synthesis, root,
			"D:=@{nil:*;cons:*->*;};"
			"keep:=&(\\p:D=>p @nil=>p @cons rest=>(\\unused:D=>p) *rest);"
			"main:=&(keep (D.cons D.nil));"), PG_SYNTHESIS_DONE);
		pg_synthesis_destroy(&other);
		pg_synthesis_destroy(&synthesis);
	}
	pg_whnf_work_destroy(&work);
	puts("source Oracle owners: compact local states, exact input sharing, lexical inspection, zero/split fuel and ordinary acceptance passed");
}

static void literal_rule_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_evidence *empty = pg_synthesis_scope_context(root);
	const struct pg_evidence *universe = pg_prove_universe(typing, empty, 0);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder, universe);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "x", .length = 1};
	const struct pg_source_scope *named = pg_synthesis_name(&synthesis, root, name, checked_input(universe));
	const struct pg_source_scope *bound = pg_synthesis_bind(&synthesis, root, name, binder, checked_input(context));
	assert(named && bound);
	const char *texts[] = {"v:=@;", "v:=#-2147483648;", "v:=#2147483647;", "v:=#\"hello\";"};
	for (size_t i = 0; i < sizeof(texts) / sizeof(*texts); ++i) {
		struct pg_parser parser;
		struct pg_definition definition;
		pg_parser_init(&parser, typing->graph, texts[i], strlen(texts[i]));
		assert(pg_parser_next(&parser, &definition) == 1);
		struct pg_synthesis_job *job = pg_synthesis_request(&synthesis, root, definition.expression);
		const struct pg_derivation_input *header = pg_synthesis_plain_derivation(job);
		assert(header && header->rule == (i ? PG_HOST_VALUE_INTRO : PG_UNIVERSE_FORM));
		assert(!pg_synthesis_work_role(job)->source_key);
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
		uint64_t steps = synthesis.steps;
		assert(pg_synthesis_request(&synthesis, named, definition.expression) == job);
		assert(!pg_synthesis_request(&synthesis, pg_synthesis_root(&other), definition.expression));
		assert(pg_synthesis_rule_header_matches(job, header));
		struct pg_derivation_input wrong = *header;
		wrong.parameters.level = 1;
		assert(!pg_synthesis_rule_header_matches(job, &wrong));
		if (i) {
			struct pg_synthesis_structure declared = pg_synthesis_type_structure_input(&synthesis,
				pg_synthesis_rule_input(&synthesis, job, 0));
			jobs = synthesis.jobs.count;
			assert(structure_same(declared, pg_synthesis_classifier_structure(&synthesis, job)));
			assert(synthesis.jobs.count == jobs && typing->proofs.count == proofs && synthesis.steps == steps);
		}
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps && synthesis.jobs.count == jobs && typing->proofs.count == proofs);
		assert(!pg_synthesis_result(job));
		struct pg_synthesis_job *scoped = pg_synthesis_request(&synthesis, bound, definition.expression);
		assert(scoped && scoped != job);
		complete(&synthesis, job, PG_SYNTHESIS_DONE);
		complete(&synthesis, scoped, PG_SYNTHESIS_DONE);
		assert(pg_evidence_context(pg_synthesis_result(job)) == pg_evidence_context(empty));
		assert(pg_evidence_context(pg_synthesis_result(scoped)) == pg_evidence_context(context));
		jobs = synthesis.jobs.count; proofs = typing->proofs.count; steps = synthesis.steps;
		assert(pg_synthesis_request(&synthesis, named, definition.expression) == job);
		assert(synthesis.jobs.count == jobs && typing->proofs.count == proofs && synthesis.steps == steps);
	}
	struct pg_synthesis_job *invalid[] = {request(&synthesis, root, "v:=#2147483648;"),
		request(&synthesis, root, "v:=#-2147483649;")};
	for (size_t i = 0; i < 2; ++i) complete(&synthesis, invalid[i], PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("literal rules: no source wrapper, exact typed contexts, sharing, zero fuel and Int32 bounds checked");
}

static void namespaces(struct pg_synthesis *synthesis, const struct pg_source_scope *exports,
	const struct pg_identity_library *library)
{
	struct pg_token intrinsic = {.kind = '#'};
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "N", .length = 1};
	const struct pg_source_scope *root = pg_synthesis_root(synthesis);
	size_t terms = synthesis->typing->graph->terms.count, jobs = synthesis->jobs.count;
	size_t proofs = synthesis->typing->proofs.count, evaluations = synthesis->normalization->jobs.count;
	const struct pg_source_scope *scope = pg_synthesis_namespace(synthesis, root, intrinsic, exports);
	scope = pg_synthesis_namespace(synthesis, scope, name, exports);
	const struct pg_source_scope *nested = pg_synthesis_namespace(synthesis, root, name, exports);
	struct pg_token outer = {.kind = PG_TOKEN_IDENT, .text = "Outer", .length = 5};
	scope = pg_synthesis_namespace(synthesis, scope, outer, nested);
	assert(scope);
	assert(synthesis->typing->graph->terms.count == terms && synthesis->jobs.count == jobs);
	assert(synthesis->typing->proofs.count == proofs && synthesis->normalization->jobs.count == evaluations);
	const char *aliases[] = {"main := #refl;", "main := N.refl;", "main := Outer.N.refl;"};
	for (size_t i = 0; i < sizeof(aliases) / sizeof(*aliases); ++i)
		assert(complete(synthesis, request(synthesis, scope, aliases[i]), PG_SYNTHESIS_DONE) == library->reflexivity);
	assert(synthesis->typing->graph->terms.count == terms && synthesis->normalization->jobs.count == evaluations);
	const char *good[] = {
		"main := \\A:@ => \\x:A => #refl A x :: N.Eq A x x;",
		"{{ alias:=&#refl; main:=&(\\A:@ => \\x:A => alias A x :: #Eq A x x); }}.main;",
		"main := \\refl:@ => #refl;",
		"main := \\A:@ => { f:=&Outer.N.refl; f; }.f;"
	};
	for (size_t i = 0; i < sizeof(good) / sizeof(*good); ++i)
		complete(synthesis, request(synthesis, scope, good[i]), PG_SYNTHESIS_DONE);
	const char *missing[] = {"main := #missing;", "main := Missing.refl;", "main := Outer.refl;",
		"main := N;", "main := refl;", "main := #Outer.N.refl;"};
	for (size_t i = 0; i < sizeof(missing) / sizeof(*missing); ++i)
		complete(synthesis, request(synthesis, scope, missing[i]), PG_SYNTHESIS_REJECTED);
	const char *shadowed[] = {"main := \\N:@ => N.refl;", "{{ N:=@; main:=N.refl; }}.main;"};
	for (size_t i = 0; i < sizeof(shadowed) / sizeof(*shadowed); ++i)
		complete(synthesis, request(synthesis, scope, shadowed[i]), PG_SYNTHESIS_UNSUPPORTED);
	const struct pg_source_scope *shadow = pg_synthesis_namespace(synthesis, scope, name, root);
	complete(synthesis, request(synthesis, shadow, "main := N.refl;"), PG_SYNTHESIS_REJECTED);
	assert(complete(synthesis, request(synthesis, scope, "main := N.refl;"), PG_SYNTHESIS_DONE) == library->reflexivity);
	shadow = pg_synthesis_name(synthesis, scope, name, (struct pg_synthesis_input){.checked = library->equality});
	complete(synthesis, request(synthesis, shadow, "main := N.refl;"), PG_SYNTHESIS_UNSUPPORTED);
	assert(!pg_synthesis_namespace(synthesis, NULL, name, exports));
	assert(!pg_synthesis_namespace(synthesis, root, name, NULL));
	assert(!pg_synthesis_namespace(synthesis, root, (struct pg_token){0}, exports));
	assert(!pg_synthesis_namespace(synthesis, root, (struct pg_token){.kind = '@'}, exports));
	const struct pg_evidence *empty = pg_prove_empty_context(synthesis->typing);
	const struct pg_object *binder = pg_binder(synthesis->typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(synthesis->typing, empty, binder,
		pg_prove_universe(synthesis->typing, empty, 0));
	const struct pg_source_scope *open = pg_synthesis_bind(synthesis, root, name, binder, checked_input(context));
	assert(open && !pg_synthesis_namespace(synthesis, root, name, open));
	assert(pg_synthesis_namespace(synthesis, open, intrinsic, exports));
	struct pg_synthesis other;
	assert(pg_synthesis_init(&other, synthesis->typing, synthesis->normalization,
		PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *foreign = pg_synthesis_root(&other);
	assert(!pg_synthesis_namespace(synthesis, root, name, foreign));
	assert(!pg_synthesis_namespace(synthesis, foreign, name, exports));
	pg_synthesis_destroy(&other);
	/* Qualified paths are traversed without recursive C calls or Core nodes. */
	size_t depth = 4096;
	char *source = pg_alloc(synthesis->typing->graph, depth * 2 + 32);
	assert(source);
	size_t length = (size_t)sprintf(source, "main := ");
	const struct pg_source_scope *deep = exports;
	for (size_t i = 0; i < depth; ++i) {
		deep = pg_synthesis_namespace(synthesis, root, name, deep);
		assert(deep);
		source[length++] = 'N'; source[length++] = '.';
	}
	strcpy(source + length, "refl;");
	assert(complete(synthesis, request(synthesis, deep, source), PG_SYNTHESIS_DONE) == library->reflexivity);
	puts("namespaces: shared evidence, qualified Identity, lexical shadowing, closed exports and deep paths passed");
}

static void module_namespaces(struct pg_synthesis *synthesis, const struct pg_source_scope *ambient)
{
	struct pg_graph *graph = synthesis->typing->graph;
	const struct pg_source_scope *root = pg_synthesis_root(synthesis);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "Library", .length = 7};
	struct pg_token proof_name = {.kind = PG_TOKEN_IDENT, .text = "proof", .length = 5};
	const char *source = "eq:=&Eq; proof:=&refl; id:=&(\\A:@ => \\x:A => x);";
	struct pg_parser parser;
	pg_parser_init(&parser, graph, source, strlen(source));
	const struct pg_syntax *definitions = pg_parser_program(&parser);
	assert(definitions);
	struct pg_synthesis_job *module = pg_synthesis_request(synthesis, ambient, definitions);
	size_t terms = graph->terms.count, proofs = synthesis->typing->proofs.count, jobs = synthesis->jobs.count;
	uint64_t steps = synthesis->steps;
	const struct pg_source_scope *scope = pg_synthesis_module_namespace(synthesis, root, name, module);
	assert(scope && pg_synthesis_module_namespace(synthesis, root, name, module) == scope);
	assert(graph->terms.count == terms && synthesis->typing->proofs.count == proofs);
	assert(synthesis->jobs.count == jobs && synthesis->steps == steps);
	struct pg_synthesis_job *reference = request(synthesis, scope, "main:=Library.proof;");
	pg_synthesis_advance(synthesis, 2);
	assert(pg_synthesis_status(reference) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_dependency(reference) && pg_synthesis_dependency(reference) == pg_synthesis_dependency(module));
	const struct pg_evidence *answer = complete(synthesis, reference, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(module) == PG_SYNTHESIS_DONE);
	assert(answer == pg_synthesis_result(pg_synthesis_definition(module, proof_name)));
	struct pg_synthesis_job *selection = pg_synthesis_request(synthesis, ambient,
		select_definition(graph, definitions, proof_name));
	assert(pg_synthesis_module_namespace(synthesis, root, name, selection) == scope);
	assert(complete(synthesis, selection, PG_SYNTHESIS_DONE) == answer);
	complete(synthesis, request(synthesis, scope,
		"main:=\\A:@ => \\x:A => Library.proof A x :: Library.eq A x x;"), PG_SYNTHESIS_DONE);
	complete(synthesis, request(synthesis, scope, "main:=Library.refl;"), PG_SYNTHESIS_REJECTED);
	complete(synthesis, request(synthesis, scope, "main:=refl;"), PG_SYNTHESIS_REJECTED);
	complete(synthesis, request(synthesis, scope, "main:=\\Library:@ => Library.proof;"), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_synthesis_job *consumer_module = program(synthesis, scope, "alias:=Library.id;");
	struct pg_token consumer_name = {.kind = PG_TOKEN_IDENT, .text = "Consumer", .length = 8};
	const struct pg_source_scope *consumer = pg_synthesis_module_namespace(synthesis, root, consumer_name, consumer_module);
	assert(consumer);
	const struct pg_evidence *call = complete(synthesis, request(synthesis, consumer,
		"main:=\\A:@ => \\x:A => Consumer.alias A x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *empty = pg_prove_empty_context(synthesis->typing);
	call = complete(synthesis, pg_synthesis_nf(synthesis, empty, call), PG_SYNTHESIS_DONE);
	const struct pg_evidence *identity = complete(synthesis, request(synthesis, root,
		"main:=\\A:@ => \\x:A => x;"), PG_SYNTHESIS_DONE);
	same_judgement(call, identity);
	complete(synthesis, request(synthesis, consumer, "main:=Consumer.Library.id;"), PG_SYNTHESIS_REJECTED);
	assert(!pg_synthesis_module_namespace(synthesis, root, name, NULL));
	assert(!pg_synthesis_module_namespace(synthesis, NULL, name, module));
	assert(!pg_synthesis_module_namespace(synthesis, root, (struct pg_token){0}, module));
	assert(!pg_synthesis_module_namespace(synthesis, root, name, reference));
	assert(!pg_synthesis_module_namespace(synthesis, root, name, pg_synthesis_plain_rule_inputs(synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){checked_input(empty), checked_input(answer)})));
	pg_parser_init(&parser, graph, source, strlen(source));
	const struct pg_syntax *fresh_definitions = pg_parser_program(&parser);
	assert(fresh_definitions);
	struct pg_synthesis_job *fresh_selection = pg_synthesis_request(synthesis, ambient,
		select_definition(graph, fresh_definitions, proof_name));
	jobs = synthesis->jobs.count;
	assert(!pg_synthesis_module_namespace(synthesis, root, (struct pg_token){0}, fresh_selection));
	assert(!pg_synthesis_module_namespace(synthesis, NULL, name, fresh_selection));
	assert(synthesis->jobs.count == jobs);
	complete(synthesis, fresh_selection, PG_SYNTHESIS_DONE);
	const struct pg_object *binder = pg_binder(graph);
	const struct pg_evidence *context = pg_prove_context_extension(synthesis->typing, empty, binder,
		pg_prove_universe(synthesis->typing, empty, 0));
	const struct pg_source_scope *open = pg_synthesis_bind(synthesis, root, name, binder, checked_input(context));
	struct pg_synthesis_job *open_module = program(synthesis, open, "alias:=Library;");
	assert(!pg_synthesis_module_namespace(synthesis, root, name, open_module));
	complete(synthesis, open_module, PG_SYNTHESIS_DONE);
	struct pg_synthesis foreign;
	assert(pg_synthesis_init(&foreign, synthesis->typing, synthesis->normalization,
		PG_DEFINITION_EXPLICIT_THUNK) == 0);
	assert(!pg_synthesis_module_namespace(&foreign, pg_synthesis_root(&foreign), name, module));
	assert(!pg_synthesis_module_namespace(synthesis, pg_synthesis_root(&foreign), name, module));
	pg_synthesis_destroy(&foreign);
	module = program(synthesis, root, "good:=@; bad:=missing;");
	scope = pg_synthesis_module_namespace(synthesis, root, name, module);
	assert(scope);
	complete(synthesis, request(synthesis, scope, "main:=Library.good;"), PG_SYNTHESIS_REJECTED);
	module = program(synthesis, root, "good:=@; a:=b; b:=a;");
	scope = pg_synthesis_module_namespace(synthesis, root, name, module);
	assert(scope);
	reference = request(synthesis, scope, "main:=Library.good;");
	complete(synthesis, request(synthesis, scope, "main:=Library.absent;"), PG_SYNTHESIS_REJECTED);
	pg_synthesis_advance(synthesis, 1000);
	assert(pg_synthesis_status(reference) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(reference));
	assert(!pg_synthesis_result(reference) && !synthesis->ready);
	steps = synthesis->steps;
	pg_synthesis_advance(synthesis, 1000);
	assert(synthesis->steps == steps);
	puts("source module namespaces: pending imports, shared proofs, lexical exports and whole-module validity passed");
}

static void named_identity(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis), *scope = root;
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_identity_library *library = pg_identity_library(typing, &work, 0);
	assert(library);
	size_t library_work = work.jobs.count;
	const struct pg_evidence *functions[] = {library->equality, library->reflexivity, library->symmetry, library->composition,
		library->congruence};
	/* These are ordinary checked functions, not special source-name rules. */
	const char *names[] = {"Eq", "refl", "sym", "trans", "ap"};
	for (size_t n = 0; n < sizeof(functions) / sizeof(*functions); ++n) {
		scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = names[n], .length = strlen(names[n])}, (struct pg_synthesis_input){.checked = functions[n]});
		assert(scope);
	}
	assert(!synthesis.steps && !synthesis.ready && work.jobs.count == library_work);
	namespaces(&synthesis, scope, library);
	module_namespaces(&synthesis, scope);
	const struct pg_evidence *named = complete(&synthesis, request(&synthesis, scope, "main := refl;"), PG_SYNTHESIS_DONE);
	assert(named == functions[1]);
	const char *sources[] = {
		"main := \\A : @ => \\x : A => refl A x :: Eq A x x;",
		"main := \\A : @ => \\x : A => \\p : Eq A x x => refl (Eq A x x) p :: Eq (Eq A x x) p p;",
		"{{ duplicate := &refl; proof := &(\\A : @ => \\x : A => duplicate A x :: Eq A x x); }}.proof;"
	};
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		struct pg_synthesis_job *source_job = request(&synthesis, scope, sources[i]);
		struct pg_synthesis_structure source_core = pg_synthesis_term_structure(&synthesis, source_job);
		complete_structure(&synthesis, source_core, PG_SYNTHESIS_DONE);
		const struct pg_evidence *answer = complete(&synthesis, source_job, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_type_structure_result(source_core) == pg_evidence_subject(answer)->core);
		struct pg_synthesis_job *bulk = request(&synthesis, scope, sources[i]);
		pg_synthesis_advance(&synthesis, 10000);
		assert(pg_synthesis_status(bulk) == PG_SYNTHESIS_DONE);
		same_judgement(answer, pg_synthesis_result(bulk));
		if (i == 0) {
			const struct pg_evidence *nf = complete(&synthesis,
				pg_synthesis_nf(&synthesis, empty, answer), PG_SYNTHESIS_DONE);
			assert(pg_alpha_equal(pg_evidence_subject(nf)->core, pg_evidence_subject(functions[1])->core) == 1);
		}
	}
	complete(&synthesis, request(&synthesis, scope,
		"main := \\A : @ => \\x : A => \\y : A => refl A x :: Eq A x y;"), PG_SYNTHESIS_REJECTED);
	const char *path_functions[] = {
		"main := \\A:@ => \\x:A => \\y:A => \\p:Eq A x y => sym A x y p :: Eq A y x;",
		"main := \\A:@ => \\x:A => \\y:A => \\z:A => \\p:Eq A x y => \\q:Eq A y z => trans A x y z p q :: Eq A x z;"
	};
	for (size_t i = 0; i < sizeof(path_functions) / sizeof(*path_functions); ++i) {
		const struct pg_evidence *result = complete(&synthesis, request(&synthesis, scope, path_functions[i]), PG_SYNTHESIS_DONE);
		const struct pg_evidence *expected = functions[i + 2];
		assert(pg_alpha_equal(pg_evidence_classifier(result), pg_evidence_classifier(expected)) == 1);
		result = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, result), PG_SYNTHESIS_DONE);
		expected = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, expected), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_subject(result)->core, pg_evidence_subject(expected)->core) == 1);
	}
	const char *diagonals[] = {
		"main := \\A:@ => \\x:A => sym A x x (refl A x);",
		"main := \\A:@ => \\x:A => trans A x x x (refl A x) (refl A x);"
	};
	for (size_t i = 0; i < sizeof(diagonals) / sizeof(*diagonals); ++i) {
		const struct pg_evidence *result = complete(&synthesis, request(&synthesis, scope, diagonals[i]), PG_SYNTHESIS_DONE);
		result = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, result), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_subject(result)->core, pg_evidence_subject(library->reflexivity)->core) == 1);
	}
	complete(&synthesis, request(&synthesis, scope,
		"main := \\A:@ => \\x:A => \\y:A => \\p:Eq A x y => sym A x y p :: Eq A x y;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\A:@ => \\x:A => \\y:A => \\z:A => \\p:Eq A x y => \\q:Eq A x z => trans A x y z p q;"), PG_SYNTHESIS_REJECTED);
	const char *actions[] = {
		"main := \\A:@ => \\x:A => \\y:A => \\p:Eq A x y => ap A A (&(\\t:A => t)) x y p :: Eq A x y;",
		"main := \\A:@ => \\x:A => \\y:A => \\p:Eq A x y => ap A A (&(\\t:A => x)) x y p :: Eq A x x;"
	};
	const char *action_results[] = {
		"main := \\A:@ => \\x:A => \\y:A => \\p:Eq A x y => p;",
		"main := \\A:@ => \\x:A => \\y:A => \\p:Eq A x y => refl A x;"
	};
	for (size_t i = 0; i < sizeof(actions) / sizeof(*actions); ++i) {
		const struct pg_evidence *result = complete(&synthesis, request(&synthesis, scope, actions[i]), PG_SYNTHESIS_DONE);
		const struct pg_evidence *expected = complete(&synthesis, request(&synthesis, scope, action_results[i]), PG_SYNTHESIS_DONE);
		result = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, result), PG_SYNTHESIS_DONE);
		expected = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, expected), PG_SYNTHESIS_DONE);
		same_judgement(result, expected);
	}
	/* For an unknown f, do not fabricate returned endpoints or a value proof. */
	const struct pg_evidence *generic = complete(&synthesis, request(&synthesis, scope,
		"main := \\A:@ => \\B:@ => \\f:A->B => \\x:A => \\y:A => \\p:Eq A x y => ap A B f x y p;"), PG_SYNTHESIS_DONE);
	const struct pg_term *generic_type = pg_evidence_classifier(generic), *domain;
	const struct pg_object *arguments[6];
	for (size_t i = 0; i < 6; ++i) assert(pg_pi_view(generic_type, &domain, &arguments[i], &generic_type));
	const struct pg_term *f = pg_application(typing->graph, pg_reference(typing->graph, &pg_force_operation),
		pg_reference(typing->graph, arguments[2]));
	const struct pg_term *left = pg_application(typing->graph, f, pg_reference(typing->graph, arguments[3]));
	const struct pg_term *right = pg_application(typing->graph, f, pg_reference(typing->graph, arguments[4]));
	const struct pg_term *expected_type = pg_identity_instance(typing->graph,
		pg_identity_action(typing->graph, total_return_type(typing->graph, pg_reference(typing->graph, arguments[1]))), left, right);
	struct pg_conversion comparison;
	assert(pg_conversion_init(&comparison, &work, generic_type, expected_type) == 0);
	assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&comparison);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\A:@ => \\x:A => \\y:A => ap A A (&(\\t:A => t)) x y (refl A x);"), PG_SYNTHESIS_REJECTED);
	const struct pg_identity_library *higher = pg_identity_library(typing, &work, 1);
	assert(higher);
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Eq1", .length = 3}, (struct pg_synthesis_input){.checked = higher->equality});
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "refl1", .length = 5}, (struct pg_synthesis_input){.checked = higher->reflexivity});
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "trr", .length = 3}, (struct pg_synthesis_input){.checked = library->transport[PG_IDENTITY_RIGHT]});
	assert(scope);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\A : @ => refl1 (@) A :: Eq1 (@) A A;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *round_trip = complete(&synthesis, request(&synthesis, scope,
		"main := \\A : @ => \\x : A => trr A A (refl1 (@) A) x :: A;"), PG_SYNTHESIS_DONE);
	round_trip = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, round_trip), PG_SYNTHESIS_DONE);
	const struct pg_evidence *identity = complete(&synthesis, request(&synthesis, root,
		"main := \\A : @ => \\x : A => x;"), PG_SYNTHESIS_DONE);
	same_judgement(round_trip, identity);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\A : @ => refl (@) A;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, root, "main := refl;"), PG_SYNTHESIS_REJECTED);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "refl", .length = 4};
	const struct pg_source_scope *shadow = pg_synthesis_name(&synthesis, scope, name, (struct pg_synthesis_input){.checked = functions[0]});
	assert(shadow);
	assert(complete(&synthesis, request(&synthesis, shadow, "main := refl;"), PG_SYNTHESIS_DONE) == functions[0]);
	assert(complete(&synthesis, request(&synthesis, scope, "main := refl;"), PG_SYNTHESIS_DONE) == functions[1]);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *open = pg_prove_context_extension(typing, empty, binder,
		pg_prove_universe(typing, empty, 0));
	assert(!pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = pg_prove_variable(typing, open, binder)}));
	assert(!pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.checked = empty}));
	assert(!pg_synthesis_name(&synthesis, root, (struct pg_token){0}, (struct pg_synthesis_input){.checked = functions[0]}));
	struct pg_typing foreign;
	assert(pg_typing_init(&foreign, typing->graph) == 0);
	assert(!pg_synthesis_name(&synthesis, root, name,
		(struct pg_synthesis_input){.checked = pg_prove_universe(&foreign, pg_prove_empty_context(&foreign), 0)}));
	pg_typing_destroy(&foreign);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("source Identity: checked named functions, dependent annotations, higher reflexivity and post-check rejection passed");
}

static void library_levels(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(!pg_identity_library(NULL, &work, 0));
	assert(!pg_identity_library(typing, NULL, 0));
	assert(!pg_identity_library(typing, &work, UINT64_MAX));
	struct pg_graph foreign_graph = {0};
	struct pg_whnf_work foreign_work;
	assert(pg_whnf_work_init(&foreign_work, &foreign_graph) == 0);
	assert(!pg_identity_library(typing, &foreign_work, 0));
	pg_whnf_work_destroy(&foreign_work);
	pg_graph_destroy(&foreign_graph);
	for (uint64_t level = 0; level < 3; ++level) {
		const struct pg_identity_library *library = pg_identity_library(typing, &work, level);
		const struct pg_identity_library *copy = pg_identity_library(typing, &work, level);
		assert(library && copy);
		const struct pg_evidence *exports[] = {library->equality, library->reflexivity, library->instance,
			library->transport[0], library->transport[1], library->lifting[0], library->lifting[1],
			library->symmetry, library->composition, library->congruence};
		const struct pg_evidence *copies[] = {copy->equality, copy->reflexivity, copy->instance,
			copy->transport[0], copy->transport[1], copy->lifting[0], copy->lifting[1], copy->symmetry, copy->composition, copy->congruence};
		for (size_t i = 0; i < sizeof(exports) / sizeof(*exports); ++i) {
			const struct pg_evidence *proof = exports[i];
			assert(pg_evidence_owned_by(proof, typing) && !pg_evidence_context(proof));
			assert(pg_evidence_rule(proof) == PG_LAMBDA_INTRO);
			const struct pg_evidence *pi = pg_evidence_for_subject(typing, pg_evidence_subject(proof)->type, NULL);
			const struct pg_evidence *domain = pg_prove_pi_domain(typing, pi);
			uint64_t actual;
			assert(pg_universe_level(pg_evidence_subject(domain)->core, &actual) && actual == level);
			same_judgement(proof, copies[i]);
			assert(pg_evidence_subject(proof)->core != pg_evidence_subject(copies[i])->core);
		}
	}
	pg_whnf_work_destroy(&work);
}

static void named_transport(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	const struct pg_identity_library *library = pg_identity_library(typing, &work, 0);
	assert(library);
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "instance", .length = 8}, (struct pg_synthesis_input){.checked = library->instance});
	assert(scope);
	const struct pg_evidence *empty = pg_prove_empty_context(typing), *contexts[4] = {empty};
	const struct pg_object *bindings[6];
	for (size_t i = 0; i < 6; ++i) bindings[i] = pg_binder(typing->graph);
	for (size_t i = 0; i < 2; ++i) contexts[i + 1] = pg_prove_context_extension(typing,
		contexts[i], bindings[i], pg_prove_universe(typing, contexts[i], 0));
	const struct pg_evidence *relation = pg_prove_identity_type(typing,
		pg_prove_universe(typing, contexts[2], 0),
		pg_prove_variable(typing, contexts[2], bindings[0]), pg_prove_variable(typing, contexts[2], bindings[1]));
	contexts[3] = pg_prove_context_extension(typing, contexts[2], bindings[2], relation);
	const char *fields[] = {"trr", "trl", "liftr", "liftl"};
	for (size_t i = 0; i < 4; ++i) {
		enum pg_identity_direction direction = i % 2 ? PG_IDENTITY_LEFT : PG_IDENTITY_RIGHT;
		const struct pg_evidence *domain = pg_prove_variable(typing, contexts[3], bindings[i % 2]);
		const struct pg_evidence *context = pg_prove_context_extension(typing, contexts[3], bindings[4], domain);
		const struct pg_evidence *family = pg_prove_variable(typing, context, bindings[2]);
		const struct pg_evidence *value = pg_prove_variable(typing, context, bindings[4]);
		const struct pg_evidence *field = i < 2 ? pg_prove_identity_transport(typing, family, value, direction)
			: pg_prove_identity_lift(typing, family, value, direction);
		const struct pg_evidence *body = pg_prove_return_contract(typing, PG_TOTALITY_TOTAL, field);
		assert(body && pg_prove_abstract(typing, context, context, body) == body);
		const struct pg_evidence *function = pg_prove_abstract(typing, empty, context, body);
		assert(function);
		const struct pg_evidence *export = i < 2 ? library->transport[direction] : library->lifting[direction];
		same_judgement(function, export);
		const struct pg_evidence *partial = pg_prove_abstract(typing, contexts[2], context, body);
		assert(pg_prove_abstract(typing, empty, contexts[2], partial) == function);
		size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
		assert(pg_prove_abstract(typing, empty, context, body) == function);
		assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
		assert(!pg_prove_abstract(typing, empty, contexts[3], body));
		assert(!pg_prove_abstract(typing, empty, context, value));
		assert(!pg_prove_abstract(typing, context, contexts[3], partial));
		const struct pg_evidence *unrelated = pg_prove_context_extension(typing, contexts[3], pg_binder(typing->graph), domain);
		assert(!pg_prove_abstract(typing, unrelated, context, body));
		scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = fields[i], .length = strlen(fields[i])}, (struct pg_synthesis_input){.checked = export});
		assert(scope);
	}
	const char *names[] = {"A", "B", "r", "s", "x", "y"};
	const struct pg_evidence *context = empty;
	const struct pg_evidence *projected_relation = NULL;
	for (size_t i = 0; i < 6; ++i) {
		if (i < 3) context = contexts[i + 1];
		else {
			const struct pg_evidence *type = i == 3 ? pg_prove_projection(typing, context, relation)
				: pg_prove_variable(typing, context, bindings[i - 4]);
			if (i == 3) projected_relation = type;
			context = pg_prove_context_extension(typing, context, bindings[i], type);
		}
		scope = pg_synthesis_bind(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = names[i], .length = strlen(names[i])}, bindings[i], checked_input(context));
		assert(scope);
	}
	const char *sources[] = {"main := trr A B r x :: B;", "main := trl A B r y :: A;",
		"main := liftr A B r x :: instance A B r x (trr A B r x);",
		"main := liftl A B r y :: instance A B r (trl A B r y) y;"};
	const struct pg_evidence *values[4];
	for (size_t i = 0; i < 4; ++i) {
		const struct pg_evidence *result = complete(&synthesis, request(&synthesis, scope, sources[i]), PG_SYNTHESIS_DONE);
		values[i] = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
		const struct pg_evidence *r = pg_prove_variable(typing, context, bindings[2]);
		const struct pg_evidence *x = pg_prove_variable(typing, context, bindings[4 + i % 2]);
		enum pg_identity_direction direction = i % 2 ? PG_IDENTITY_LEFT : PG_IDENTITY_RIGHT;
		const struct pg_evidence *expected = i < 2 ? pg_prove_identity_transport(typing, r, x, direction)
			: pg_prove_identity_lift(typing, r, x, direction);
		const struct pg_evidence *normal = complete(&synthesis, pg_synthesis_nf(&synthesis, context, values[i]), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_subject(normal)->core, pg_evidence_subject(expected)->core) == 1);
		struct pg_conversion comparison;
		assert(pg_conversion_init(&comparison, &work, pg_evidence_classifier(normal), pg_evidence_classifier(expected)) == 0);
		assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_EQUAL);
		assert(pg_prove_conversion(typing, normal, pg_prove_classifier(typing, context, expected),
			pg_conversion_certificate(&comparison)));
		pg_conversion_destroy(&comparison);
	}
	/* Application discovery must use the same formation work as an explicit
	 * request, including a projected Identity and repeated callers. */
	size_t discovery_jobs = synthesis.jobs.count;
	struct pg_pending *discovered = pg_synthesis_identity_formation(&synthesis,
		checked_input(projected_relation));
	assert(pg_synthesis_pending_status(discovered) == PG_SYNTHESIS_DONE);
	assert(synthesis.jobs.count == discovery_jobs);
	assert(pg_pending_result(discovered) == pg_identity_formation(typing, projected_relation));
	const struct pg_evidence *selected = complete(&synthesis, request(&synthesis, scope,
		"main := \\p : instance A B r x y => p;"), PG_SYNTHESIS_DONE);
	const struct pg_term *domain, *codomain;
	const struct pg_object *selected_binder;
	assert(pg_pi_view(pg_evidence_classifier(selected), &domain, &selected_binder, &codomain));
	const struct pg_evidence *selected_type = pg_prove_identity_instance(typing,
		pg_prove_variable(typing, context, bindings[2]), pg_prove_variable(typing, context, bindings[4]),
		pg_prove_variable(typing, context, bindings[5]));
	assert(domain == pg_evidence_subject(selected_type)->core);
	/* Names do not add Context extensions. Crossing many shadowing names must
	 * preserve the outer Identity assumptions and distinct relation witnesses. */
	const struct pg_evidence *alias = pg_prove_variable(typing, context, bindings[4]);
	size_t queries = typing->typed_queries.count;
	for (size_t i = 0; i < 128; ++i) {
		scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "unused", .length = 6}, (struct pg_synthesis_input){.checked = alias});
		assert(scope);
	}
	assert(typing->typed_queries.count == queries);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\p : instance A B r x y => p :: instance A B s x y;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope,
		"main := liftr A B r x :: instance A B s x (trr A B r x);"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope,
		"main := instance A B r y x;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope,
		"main := instance A B (&(\\a : A => \\b : B => A)) x y;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *other = complete(&synthesis, request(&synthesis, scope, "main := trr A B s x;"), PG_SYNTHESIS_DONE);
	other = complete(&synthesis, pg_synthesis_return(&synthesis, context, other), PG_SYNTHESIS_DONE);
	struct pg_conversion comparison;
	assert(pg_conversion_init(&comparison, &work, pg_evidence_subject(values[0])->core, pg_evidence_subject(other)->core) == 0);
	assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&comparison);
	const struct pg_evidence *diagonal = pg_prove_reflexivity(typing,
		pg_prove_universe(typing, context, 0), pg_prove_variable(typing, context, bindings[0]));
	scope = pg_synthesis_name(&synthesis, scope, (struct pg_token){.kind = PG_TOKEN_IDENT, .text = "diagonal", .length = 8}, (struct pg_synthesis_input){.checked = diagonal});
	assert(scope);
	const struct pg_evidence *result = complete(&synthesis, request(&synthesis, scope, "main := trr A A diagonal x :: A;"), PG_SYNTHESIS_DONE);
	result = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
	result = complete(&synthesis, pg_synthesis_nf(&synthesis, context, result), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(result)->core == pg_reference(typing->graph, bindings[4]));
	complete(&synthesis, request(&synthesis, scope, "main := trr B A r y;"), PG_SYNTHESIS_REJECTED);
	/* The action's classifier computes to Pi; its source term stays unevaluated
	 * during application synthesis, just as any other checked callee does. */
	const struct pg_evidence *identity = complete(&synthesis, request(&synthesis, scope,
		"main := \\T : @ => T;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *acted = pg_prove_reflexivity(typing,
		pg_prove_classifier(typing, context, identity), identity);
	assert(acted);
	scope = pg_synthesis_name(&synthesis, scope, (struct pg_token){.kind = PG_TOKEN_IDENT, .text = "acted", .length = 5}, (struct pg_synthesis_input){.checked = acted});
	assert(scope);
	struct pg_whnf_job *untouched = pg_whnf_request(&work, &pg_pure_policy, pg_evidence_subject(acted)->core);
	result = complete(&synthesis, request(&synthesis, scope, "main := acted A B r;"), PG_SYNTHESIS_DONE);
	assert(pg_whnf_steps(untouched) == 0 && pg_whnf_status(untouched) == PG_EVAL_PENDING);
	result = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
	result = complete(&synthesis, pg_synthesis_nf(&synthesis, context, result), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(result)->core == pg_reference(typing->graph, bindings[2]));
	const struct pg_evidence *wrapped = acted;
	for (size_t i = 0; i < 3; ++i) {
		wrapped = i == 1 ? pg_prove_return(typing, wrapped) : pg_prove_thunk(typing, wrapped);
		assert(wrapped);
		scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "wrapped", .length = 7}, (struct pg_synthesis_input){.checked = wrapped});
		untouched = pg_whnf_request(&work, &pg_pure_policy, pg_evidence_subject(wrapped)->core);
		result = complete(&synthesis, request(&synthesis, scope, "main := wrapped A B r;"), PG_SYNTHESIS_DONE);
		assert(pg_whnf_steps(untouched) == 0);
		result = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
		result = complete(&synthesis, pg_synthesis_nf(&synthesis, context, result), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(result)->core == pg_reference(typing->graph, bindings[2]));
	}
	const struct pg_evidence *returned_a = pg_prove_return(typing, pg_prove_variable(typing, context, bindings[0]));
	const struct pg_evidence *computed_path = pg_prove_reflexivity(typing,
		pg_prove_classifier(typing, context, returned_a), returned_a);
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "computed_path", .length = 13}, (struct pg_synthesis_input){.checked = computed_path});
	assert(scope);
	untouched = pg_whnf_request(&work, &pg_pure_policy, pg_evidence_subject(computed_path)->core);
	const char *path_blocks[] = {
		"main := { v := computed_path; v; };",
		"main := { computed_path; diagonal; };",
		"main := { v := { inner := computed_path; inner; }; v; };",
		"main := { v := computed_path; missing; }.v;"
	};
	for (size_t i = 0; i < sizeof(path_blocks) / sizeof(*path_blocks); ++i) {
		result = complete(&synthesis, request(&synthesis, scope, path_blocks[i]), PG_SYNTHESIS_DONE);
		if (!i) {
			assert(pg_whnf_steps(untouched) == 0 && pg_whnf_status(untouched) == PG_EVAL_PENDING);
			assert(pg_evidence_rule(result) == PG_FOLD_ELIM);
			assert(pg_evidence_subject(pg_evidence_premise(result, 0))->core == pg_evidence_subject(computed_path)->core);
		}
		result = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
		result = complete(&synthesis, pg_synthesis_nf(&synthesis, context, result), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(result)->core == pg_identity_action(typing->graph, pg_reference(typing->graph, bindings[0])));
	}
	result = complete(&synthesis, request(&synthesis, scope, "main := acted A A computed_path;"), PG_SYNTHESIS_DONE);
	result = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
	result = complete(&synthesis, pg_synthesis_nf(&synthesis, context, result), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(result)->core == pg_identity_action(typing->graph, pg_reference(typing->graph, bindings[0])));
	/* Sequencing exposes a classifier, not the contents of a quoted value. */
	result = complete(&synthesis, request(&synthesis, scope, "main := { v := &computed_path; v; };"), PG_SYNTHESIS_DONE);
	result = complete(&synthesis, pg_synthesis_return(&synthesis, context, result), PG_SYNTHESIS_DONE);
	const struct pg_term *content;
	assert(pg_thunk_type_view(pg_evidence_classifier(result), &content));
	result = complete(&synthesis, pg_synthesis_unthunk(&synthesis, context, result), PG_SYNTHESIS_DONE);
	assert(pg_alpha_equal(pg_evidence_subject(result)->core, pg_evidence_subject(computed_path)->core) == 1);
	complete(&synthesis, request(&synthesis, scope, "main := { f := acted; f; };"), PG_SYNTHESIS_REJECTED);
	size_t jobs = synthesis.jobs.count;
	struct pg_synthesis_job *exposure = pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, checked_input(context), checked_input(acted)).pending);
	assert(exposure && pg_synthesis_status(exposure) == PG_SYNTHESIS_DONE && synthesis.jobs.count == jobs);
	assert(pg_evidence_subject(pg_synthesis_result(exposure))->core == pg_evidence_subject(acted)->core);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void fair_work(struct pg_typing *typing)
{
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const struct pg_evidence *value = pg_prove_type_value(typing, pg_prove_universe(typing, context, 0));
	const struct pg_evidence *input = pg_prove_return(typing, value);
	for (size_t i = 0; i < 256; ++i) input = pg_prove_force(typing, pg_prove_thunk(typing, input));
	assert(input);
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	struct pg_synthesis_job *fast = request(&synthesis, scope, "main := @;");
	struct pg_synthesis_job *slow = pg_synthesis_normalize(&synthesis, context, input);
	assert(slow && pg_synthesis_normalize(&synthesis, context, input) == slow);
	pg_synthesis_advance(&synthesis, 16);
	assert(pg_synthesis_status(fast) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(slow) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(slow));
	/* Newly arriving work must also run while an older reduction is pending. */
	struct pg_synthesis_job *later = request(&synthesis, scope, "main := \\A : @ => A;");
	struct pg_synthesis_job *consumer = pg_synthesis_reflexivity(&synthesis, context, pending_input(slow));
	for (unsigned steps = 0; pg_synthesis_status(later) == PG_SYNTHESIS_PENDING; ++steps) {
		assert(steps < 128);
		pg_synthesis_advance(&synthesis, 1);
		assert(pg_synthesis_status(slow) == PG_SYNTHESIS_PENDING);
	}
	assert(pg_synthesis_status(later) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(slow) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_dependency(consumer) == slow);
	size_t advances = 0;
	while (pg_synthesis_status(consumer) == PG_SYNTHESIS_PENDING) {
		assert(++advances < 10000);
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(pg_synthesis_status(consumer) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(slow) == PG_SYNTHESIS_DONE && !synthesis.ready && !synthesis.ready_tail);
	const struct pg_evidence *split_result = pg_synthesis_result(consumer);
	const struct pg_evidence *expected = pg_prove_return(typing, value);
	same_judgement(pg_synthesis_result(slow), expected);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 10000);
	assert(synthesis.steps == steps);
	struct pg_parser parser;
	struct pg_definition definition;
	pg_parser_init(&parser, typing->graph, "main := @;", strlen("main := @;"));
	assert(pg_parser_next(&parser, &definition) == 1);
	size_t jobs = synthesis.jobs.count;
	assert(pg_synthesis_request(&synthesis, scope, definition.expression) == fast);
	assert(synthesis.jobs.count == jobs && synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	/* A cold store and a bulk budget reach the same accepted judgement. */
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	scope = pg_synthesis_root(&synthesis);
	fast = request(&synthesis, scope, "main := @;");
	slow = pg_synthesis_normalize(&synthesis, context, input);
	later = request(&synthesis, scope, "main := \\A : @ => A;");
	consumer = pg_synthesis_reflexivity(&synthesis, context, pending_input(slow));
	pg_synthesis_advance(&synthesis, 10000);
	assert(pg_synthesis_status(fast) == PG_SYNTHESIS_DONE && pg_synthesis_status(later) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(consumer) == PG_SYNTHESIS_DONE && !synthesis.ready && !synthesis.ready_tail);
	same_judgement(pg_synthesis_result(consumer), split_result);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void dependency_failures(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	struct pg_effect_inference effects;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_effect_inference_init(&effects, typing->graph));
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	struct pg_synthesis_job *sources[] = {
		request(&synthesis, scope, "x:=missing;"),
		program(&synthesis, scope, "import Missing;"),
		pg_synthesis_effect_substitution(&synthesis, pg_universe(typing->graph, 0), &effects, 0, NULL)
	};
	enum pg_synthesis_status statuses[] = {PG_SYNTHESIS_REJECTED, PG_SYNTHESIS_UNSUPPORTED, PG_SYNTHESIS_ERROR};
	struct pg_derivation_input first = {.rule = PG_RETURN_INTRO, .count = 1};
	struct pg_derivation_input second = {.rule = PG_THUNK_INTRO, .count = 1};
	struct pg_synthesis_job *consumers[3][2];
	for (size_t i = 0; i < 3; ++i) {
		consumers[i][0] = pg_synthesis_rule_inputs(&synthesis, &first, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(sources[i])}, NULL, NULL);
		consumers[i][1] = pg_synthesis_rule_inputs(&synthesis, &second, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(sources[i])}, NULL, NULL);
		assert(consumers[i][0] && consumers[i][1]);
		assert(pg_synthesis_rule_inputs(&synthesis, &first, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(sources[i])}, NULL, NULL) == consumers[i][0]);
	}
	for (unsigned step = 0; !pg_synthesis_dependency(consumers[2][1]); ++step) {
		assert(step < 1000);
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(pg_synthesis_dependency(consumers[2][0]) == sources[2]);
	assert(pg_synthesis_dependency(consumers[2][1]) == sources[2]);
	pg_effect_inference_fail(&effects);
	for (size_t i = 0; i < 3; ++i) {
		for (size_t j = 0; j < 2; ++j) {
			assert(!complete(&synthesis, consumers[i][j], statuses[i]));
			assert(!pg_synthesis_dependency(consumers[i][j]));
		}
		assert(pg_synthesis_status(sources[i]) == statuses[i]);
		/* An already failed input has the same outcome as a waiting input. */
		struct pg_derivation_input later = {.rule = PG_VALUE_FROM_TYPE, .count = 1};
		assert(!complete(&synthesis, pg_synthesis_rule_inputs(&synthesis, &later, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(sources[i])}, NULL, NULL), statuses[i]));
	}
	assert(!synthesis.ready);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 100);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_effect_inference_destroy(&effects);
	pg_whnf_work_destroy(&work);
	puts("dependency failures: shared and late consumers preserve rejection, unsupported and error outcomes");
}

static void endpoint_jobs(struct pg_typing *typing)
{
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const struct pg_evidence *type = pg_prove_universe(typing, context, 1);
	const struct pg_evidence *value = pg_prove_type_value(typing, pg_prove_universe(typing, context, 0));
	for (size_t i = 0; i < 3; ++i) {
		const struct pg_evidence *next = pg_prove_identity_type(typing, type, value, value);
		value = pg_prove_reflexivity(typing, type, value);
		type = next;
		assert(type && value);
	}
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, typing->graph) == 0);
	struct pg_coordinate coordinates[] = {{PG_ENDPOINT_ZERO, 0}, {PG_AXIS, 0}, {PG_AXIS, 1}};
	const struct pg_dimension_map *selector = pg_dimension_map(&dimensions, 2, 3, coordinates);
	const struct pg_evidence *expected = pg_identity_face_endpoint(typing, context, type, 2, PG_IDENTITY_LEFT);
	assert(expected);
	for (unsigned split = 0; split < 2; ++split) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(pg_whnf_work_init(&work, typing->graph) == 0);
		assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
		size_t jobs = synthesis.jobs.count;
		struct pg_pending *job = pg_synthesis_identity_endpoint(&synthesis, context, type, selector);
		assert(job && pg_synthesis_identity_endpoint(&synthesis, context, type, selector) == job);
		assert(pg_pending_query(job) && !pg_pending_job(job) && synthesis.jobs.count == jobs);
		assert(pg_synthesis_identity_face(&synthesis, context, checked_input(type), selector) == job);
		assert(!pg_synthesis_identity_face(&synthesis, NULL, checked_input(type), selector));
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance_pending(&synthesis, job, 0);
		assert(synthesis.steps == steps);
		struct pg_synthesis_job *consumer = pg_synthesis_reflexivity(&synthesis, context, (struct pg_synthesis_input){.pending = job});
		for (unsigned i = 0; pg_synthesis_status(consumer) == PG_SYNTHESIS_PENDING; ++i) {
			assert(i < 100);
			pg_synthesis_advance(&synthesis, split ? 1 : 100);
		}
		assert(pg_synthesis_status(consumer) == PG_SYNTHESIS_DONE);
		assert(pg_pending_result(job) == expected);
		for (unsigned code = 0; code < 26; ++code) {
			struct pg_coordinate selected[3];
			size_t axes = 0;
			unsigned digits = code;
			for (size_t i = 0; i < 3; ++i, digits /= 3) {
				selected[i] = (struct pg_coordinate){PG_ENDPOINT_ZERO, 0};
				if (digits % 3 == 1) selected[i].kind = PG_ENDPOINT_ONE;
				if (digits % 3 == 2) selected[i] = (struct pg_coordinate){PG_AXIS, axes++};
			}
			const struct pg_dimension_map *face = pg_dimension_map(&dimensions, axes, 3, selected);
			struct pg_pending *face_job = pg_synthesis_identity_face(&synthesis, context, checked_input(type), face);
			assert(face_job && pg_synthesis_identity_face(&synthesis, context, checked_input(type), face) == face_job);
			for (unsigned i = 0; pg_synthesis_pending_status(face_job) == PG_SYNTHESIS_PENDING; ++i) {
				assert(i < 100);
				pg_synthesis_advance_pending(&synthesis, face_job, split ? 1 : 100);
			}
			assert(pg_synthesis_pending_status(face_job) == PG_SYNTHESIS_DONE);
			assert(pg_pending_result(face_job) == pg_identity_proper_face(typing, context, type, face));
		}
		assert(!pg_synthesis_identity_face(&synthesis, context, checked_input(type), pg_dimension_identity(&dimensions, 3)));
		static const size_t permutations[6][3] = {
			{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
		};
		struct pg_synthesis_input producer = checked_input(type);
		for (size_t p = 0; p < 6; ++p) {
			struct pg_coordinate axes[3];
			for (size_t i = 0; i < 3; ++i) axes[i] = (struct pg_coordinate){PG_AXIS, permutations[p][i]};
			const struct pg_dimension_map *permutation = pg_dimension_map(&dimensions, 3, 3, axes);
			for (unsigned code = 0; code < 26; ++code) {
				struct pg_coordinate selected[3];
				size_t n = 0;
				unsigned digits = code;
				for (size_t i = 0; i < 3; ++i, digits /= 3)
					selected[i] = digits % 3 == 2 ? (struct pg_coordinate){PG_AXIS, n++}
						: (struct pg_coordinate){digits % 3 ? PG_ENDPOINT_ONE : PG_ENDPOINT_ZERO, 0};
				const struct pg_dimension_map *face = pg_dimension_map(&dimensions, n, 3, selected);
				const struct pg_dimension_map *ordered, *orientation, *intrinsic = NULL;
				const struct pg_dimension_map *composed = pg_dimension_compose(&dimensions, permutation, face);
				assert(pg_dimension_face_factor(&dimensions, composed, &ordered, &orientation) == 0);
				struct pg_pending *source = pg_synthesis_permutation_source_face(&synthesis,
					&dimensions, context, producer, permutation, face, &intrinsic);
				assert(source == pg_synthesis_identity_face(&synthesis, context, producer, ordered));
				assert(intrinsic == orientation && intrinsic->source < 3);
				assert(pg_dimension_compose(&dimensions, ordered, intrinsic) == composed);
				assert(pg_synthesis_pending_status(source) == PG_SYNTHESIS_DONE);
			}
			const struct pg_dimension_map *unchanged = permutation;
			assert(!pg_synthesis_permutation_source_face(&synthesis, &dimensions, context, producer,
				permutation, pg_dimension_identity(&dimensions, 3), &unchanged));
			assert(unchanged == permutation);
		}
		struct pg_coordinate reversed[] = {{PG_AXIS, 1}, {PG_AXIS, 0}, {PG_ENDPOINT_ZERO, 0}};
		complete_pending(&synthesis, pg_synthesis_identity_face(&synthesis, context, checked_input(type),
			pg_dimension_map(&dimensions, 2, 3, reversed)), PG_SYNTHESIS_UNSUPPORTED);
		const struct pg_evidence *roundtrip = pg_prove_value_type(typing, pg_prove_type_value(typing, type));
		assert(roundtrip == type && pg_synthesis_identity_endpoint(&synthesis, context, roundtrip, selector) == job);
		const struct pg_evidence *alternate = pg_prove_reindex(typing,
			pg_prove_substitution_projection(typing, context, context), type);
		assert(alternate != type && pg_evidence_subject(alternate) == pg_evidence_subject(type));
		assert(pg_synthesis_identity_endpoint(&synthesis, context, alternate, selector) != job);
		assert(!pg_synthesis_identity_endpoint(&synthesis, context, value, selector));
		assert(!pg_synthesis_identity_endpoint(&synthesis, context, type, pg_dimension_identity(&dimensions, 3)));
		struct pg_pending *unsupported = pg_synthesis_identity_endpoint(&synthesis, context,
			pg_prove_universe(typing, context, 0), selector);
		complete_pending(&synthesis, unsupported, PG_SYNTHESIS_UNSUPPORTED);
		pg_synthesis_advance(&synthesis, 100);
		assert(!synthesis.ready);
		/* A new Solve invocation borrows the same completed typed owner. */
		pg_synthesis_destroy(&synthesis);
		assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
		coordinates[0].kind = PG_ENDPOINT_ONE;
		const struct pg_evidence *cancel_type = pg_prove_value_type(typing, pg_prove_type_value(typing, roundtrip));
		struct pg_pending *cancelled = pg_synthesis_identity_endpoint(&synthesis, context, cancel_type,
			pg_dimension_map(&dimensions, 2, 3, coordinates));
		assert(complete_pending(&synthesis, cancelled, PG_SYNTHESIS_DONE));
		struct pg_pending *cancelled_face = pg_synthesis_identity_face(&synthesis, context, checked_input(cancel_type), selector);
		assert(cancelled_face == job && !synthesis.jobs.count);
		assert(pg_pending_result(cancelled_face) == expected);
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
	}
	pg_dimensions_destroy(&dimensions);
}

static void substitution_jobs(struct pg_typing *typing)
{
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *a = pg_binder(typing->graph), *x = pg_binder(typing->graph), *b = pg_binder(typing->graph);
	const struct pg_evidence *source = pg_prove_context_extension(typing, empty, a,
		pg_prove_universe(typing, empty, 1));
	source = pg_prove_context_extension(typing, source, x,
		pg_prove_value_type(typing, pg_prove_variable(typing, source, a)));
	const struct pg_evidence *destination = pg_prove_context_extension(typing, empty, b,
		pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *b_value = pg_prove_variable(typing, destination, b);
	const struct pg_evidence *a_value = pg_prove_type_value(typing,
		pg_prove_universe(typing, destination, 0));
	const struct pg_evidence *computation = pg_prove_return(typing, b_value);
	for (unsigned i = 0; i < 32; ++i)
		computation = pg_prove_force(typing, pg_prove_thunk(typing, computation));
	for (unsigned split = 0; split < 2; ++split) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(pg_whnf_work_init(&work, typing->graph) == 0);
		assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
		struct pg_synthesis_input images[] = {checked_input(a_value),
			pending_input(pg_synthesis_return(&synthesis, destination, computation))};
		size_t jobs = synthesis.jobs.count, terms = typing->graph->terms.count, evidence = typing->proofs.count;
		struct pg_synthesis_job *job = pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 2, images);
		assert(synthesis.jobs.count == jobs + 1 && !synthesis.steps);
		assert(typing->graph->terms.count == terms && typing->proofs.count == evidence);
		assert(job && pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 2, images) == job);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && !pg_synthesis_result(job));
		assert(synthesis.jobs.count == jobs + 1);
		pg_synthesis_advance(&synthesis, 8);
		assert(pg_synthesis_status(job) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(job));
		for (unsigned i = 0; pg_synthesis_status(job) == PG_SYNTHESIS_PENDING; ++i) {
			assert(i < 10000);
			pg_synthesis_advance(&synthesis, split ? 1 : 10000);
		}
		assert(pg_synthesis_status(job) == PG_SYNTHESIS_DONE);
		jobs = synthesis.jobs.count;
		assert(job == pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 2, images));
		assert(synthesis.jobs.count == jobs);
		const struct pg_evidence *map = pg_synthesis_result(job);
		assert(!job->result && pg_synthesis_input_result(forwarded_output(job)) == map);
		assert(forwarded_output(job).pending);
		assert(pg_evidence_rule(map) == PG_CONTEXT_SUBSTITUTION);
		assert(pg_evidence_premise(map, 0) == source && pg_evidence_premise(map, 1) == destination);
		const struct pg_evidence *reindexed = pg_prove_reindex(typing, map, pg_prove_variable(typing, source, x));
		same_judgement(reindexed, b_value);
		const struct pg_evidence *lift_type = pg_prove_value_type(typing, pg_prove_variable(typing, source, a));
		for (size_t i = 0; i < 32; ++i)
			lift_type = pg_prove_thunk_type(typing, pg_prove_computation_type(typing,
				PG_TOTALITY_TOTAL, pg_effect_row(typing->graph, 0, NULL), lift_type));
		const struct pg_evidence *extension = pg_prove_context_extension(typing, source,
			pg_binder(typing->graph), lift_type);
		const struct pg_object *lift_binder = pg_binder(typing->graph);
		struct pg_typed_query *checked = pg_substitution_lift_request(typing, map, extension, lift_binder);
		assert(checked && !pg_typed_query_steps(checked));
		struct pg_synthesis_job *lift = query_consumer(&synthesis, checked, checked);
		assert(lift && pg_synthesis_status(lift) == PG_SYNTHESIS_PENDING);
		struct pg_context_lift *worker = pg_context_lift_request(typing,
			pg_evidence_context_map(map), pg_evidence_context(extension), lift_binder);
		assert(worker && !pg_context_lift_result(worker) && !pg_context_lift_steps(worker));
		uint64_t before_lift = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == before_lift && !pg_synthesis_result(lift));
		assert(checked == pg_substitution_lift_request(typing, map, extension, lift_binder));
		assert(!pg_substitution_lift_request(typing, map, source, lift_binder));
		int checked_after_allocation = 0;
		while (pg_synthesis_status(lift) == PG_SYNTHESIS_PENDING) {
			uint64_t steps = pg_context_lift_steps(worker);
			uint64_t checked_steps = pg_typed_query_steps(checked);
			pg_synthesis_advance(&synthesis, 1);
			assert(pg_context_lift_steps(worker) <= steps + 1);
			assert(pg_typed_query_steps(checked) <= checked_steps + 1);
			if (pg_context_lift_result(worker) && !pg_typed_query_result(checked)) checked_after_allocation = 1;
		}
		assert(checked_after_allocation);
		const struct pg_evidence *lifted = pg_synthesis_result(lift);
		assert(lifted == pg_typed_query_result(checked));
		assert(lifted && pg_evidence_context_map(lifted) == pg_context_lift_result(worker));
		if (!split) assert(pg_context_lift_steps(worker) > 1);
		const struct pg_evidence *direct_lift = pg_prove_substitution_lift(typing, map, extension, lift_binder);
		assert(direct_lift && pg_evidence_premise(lifted, 0) == extension);
		assert(pg_evidence_premise(lifted, 1) == pg_evidence_premise(direct_lift, 1));
		assert(pg_evidence_context(lifted)->binder == lift_binder);
		assert(pg_evidence_context_map(lifted)->count == pg_evidence_context_map(direct_lift)->count);
		for (size_t i = 0; i < pg_evidence_context_map(lifted)->count; ++i)
			same_judgement(pg_substitution_image_at(typing, lifted, i), pg_substitution_image_at(typing, direct_lift, i));
		struct pg_synthesis_input wrong[] = {images[1], images[0]};
		struct pg_synthesis_job *wrong_order = pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 2, wrong);
		assert(wrong_order && wrong_order != job);
		complete(&synthesis, wrong_order, PG_SYNTHESIS_REJECTED);
		struct pg_synthesis_job *wrong_arity = pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 1, images);
		complete(&synthesis, wrong_arity, PG_SYNTHESIS_REJECTED);
		complete(&synthesis, pg_synthesis_substitution(&synthesis, images[0],
			checked_input(destination), 0, NULL), PG_SYNTHESIS_REJECTED);
		complete(&synthesis, pg_synthesis_substitution(&synthesis, checked_input(empty), checked_input(destination), 0, NULL), PG_SYNTHESIS_DONE);
		/* Both checked and pending inputs retain their actual owner. Validation
		 * must not allocate requests or advance the foreign producer. */
		struct pg_typing foreign;
		struct pg_synthesis other;
		assert(!pg_typing_init(&foreign, typing->graph));
		assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_evidence *foreign_context = pg_prove_empty_context(&foreign);
		struct pg_synthesis_input foreign_image = checked_input(pg_prove_universe(&foreign, foreign_context, 0));
		struct pg_synthesis_input other_image = pending_input(pg_synthesis_return(&other, destination, computation));
		jobs = synthesis.jobs.count;
		assert(!pg_synthesis_substitution(&synthesis, checked_input(foreign_context), checked_input(destination), 0, NULL));
		assert(!pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(foreign_context), 0, NULL));
		assert(!pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 1, &foreign_image));
		assert(!pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 1, &other_image));
		assert(!pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), SIZE_MAX, images));
		assert(!pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 1, NULL));
		struct pg_synthesis_input invalid = {.checked = a_value, .pending = pg_synthesis_pending(pg_pending_job(images[1].pending))};
		assert(!pg_synthesis_substitution(&synthesis, checked_input(source), checked_input(destination), 1, &invalid));
		assert(synthesis.jobs.count == jobs && !other.steps);
		pg_synthesis_destroy(&other);
		pg_typing_destroy(&foreign);
		/* A checked family image is not an unfinished value-conversion demand. */
		const struct pg_evidence *indices = pg_prove_context_extension(typing, empty, pg_binder(typing->graph),
			pg_prove_universe(typing, empty, 0));
		const struct pg_object *family_binder = pg_binder(typing->graph);
		const struct pg_evidence *family_context = pg_prove_family_context_extension(typing, empty, family_binder,
			indices, pg_prove_universe(typing, indices, 0));
		const struct pg_evidence *family = pg_prove_variable(typing, family_context, family_binder);
		const struct pg_evidence *prefix = pg_prove_substitution_projection(typing, empty, family_context);
		struct pg_synthesis_input pair = pg_synthesis_substitution_pair(&synthesis, prefix, family_context, family);
		assert(pair.checked && !pair.pending && synthesis.jobs.count == jobs);
		assert(pair.checked == pg_prove_substitution_pair(typing, prefix, family_context, family));
		assert(pair.checked == pg_synthesis_substitution_pair(&synthesis, prefix, family_context, family).checked);
		assert(!pg_synthesis_input_owned(&synthesis, pg_synthesis_substitution_pair(&synthesis, prefix, family_context, b_value)));
		assert(synthesis.jobs.count == jobs);
		struct pg_synthesis_input family_image = checked_input(family);
		struct pg_synthesis_job *family_map = pg_synthesis_substitution(&synthesis,
			checked_input(family_context), checked_input(family_context), 1, &family_image);
		assert(synthesis.jobs.count == jobs + 1);
		assert(complete(&synthesis, family_map, PG_SYNTHESIS_DONE) == pair.checked);
		assert(synthesis.jobs.count == jobs + 1);
		pg_synthesis_destroy(&synthesis);
		assert(pg_evidence_rule(map) == PG_CONTEXT_SUBSTITUTION);
		assert(pg_substitution_image_at(typing, map, 1) == pg_prove_structural_subject(typing,
			pg_evidence_context_map(map)->images[1]));
		pg_whnf_work_destroy(&work);
	}
	/* Abandon a forward telescope cursor after its first pair is scheduled. */
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	struct pg_synthesis_input images[] = {checked_input(a_value), checked_input(computation)};
	struct pg_synthesis_job *cancelled = pg_synthesis_substitution(&synthesis,
		checked_input(source), checked_input(destination), 2, images);
	pg_synthesis_advance(&synthesis, 1);
	assert(pg_synthesis_status(cancelled) == PG_SYNTHESIS_PENDING && !cancelled->result);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void square_template_jobs(struct pg_typing *typing)
{
	struct pg_dimensions dimensions;
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_dimensions_init(&dimensions, typing->graph) == 0);
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *source = pg_prove_context_extension(typing, empty, pg_binder(typing->graph),
		pg_prove_universe(typing, empty, 1));
	const struct pg_binding_cube *cube = pg_binding_cube(&dimensions, 2);
	struct pg_coordinate axes[] = {{PG_AXIS, 1}, {PG_AXIS, 0}};
	const struct pg_evidence *original = pg_identity_cube_context(typing, &dimensions, source, 1, &cube,
		pg_dimension_identity(&dimensions, 2));
	const struct pg_evidence *opposite = pg_identity_cube_context(typing, &dimensions, source, 1, &cube,
		pg_dimension_map(&dimensions, 2, 2, axes));
	const struct pg_evidence *destination = pg_context_parent_input(typing, original);
	const struct pg_evidence *template = pg_context_parent_input(typing, opposite);
	const struct pg_evidence *cursor = template;
	struct pg_synthesis_input images[8];
	for (size_t i = 8; i; --i, cursor = pg_context_parent_input(typing, cursor)) {
		const struct pg_binding_face *binding = pg_binding_face_view(pg_evidence_context(cursor)->binder);
		const struct pg_dimension_map *ordered, *intrinsic;
		assert(pg_dimension_face_factor(&dimensions, binding->face, &ordered, &intrinsic) == 0);
		assert(intrinsic == pg_dimension_identity(&dimensions, ordered->source));
		images[i - 1] = (struct pg_synthesis_input){.pending = pg_synthesis_identity_face(&synthesis, destination,
			checked_input(pg_context_declared_input(typing, original)), ordered)};
		assert(images[i - 1].pending);
		assert(!pg_synthesis_input_result(images[i - 1]));
	}
	struct pg_synthesis_job *map_job = pg_synthesis_substitution(&synthesis, checked_input(template), checked_input(destination), 8, images);
	struct pg_synthesis_input formation = checked_input(pg_context_declared_input(typing, opposite));
	struct pg_synthesis_job *type_job = pg_pending_job(pg_synthesis_reindex_input(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(map_job)}, formation).pending);
	assert(type_job && pg_synthesis_reindex_input(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(map_job)}, formation).pending == pg_synthesis_pending(type_job));
	assert(!pg_synthesis_result(map_job) && !pg_synthesis_result(type_job));
	struct pg_pending *recovery = pg_synthesis_identity_formation(&synthesis, pending_input(type_job));
	assert(recovery && pg_synthesis_identity_formation(&synthesis, pending_input(type_job)) == recovery);
	assert(!pg_pending_result(recovery));
	struct pg_coordinate vertex[] = {{PG_ENDPOINT_ZERO, 0}, {PG_ENDPOINT_ONE, 0}};
	const struct pg_dimension_map *face = pg_dimension_map(&dimensions, 0, 2, vertex);
	struct pg_pending *selected = pg_synthesis_identity_face(&synthesis, destination, pending_input(type_job), face);
	assert(selected && pg_synthesis_identity_face(&synthesis, destination, pending_input(type_job), face) == selected);
	struct pg_coordinate swapped_axes[] = {{PG_AXIS, 1}, {PG_AXIS, 0}};
	struct pg_coordinate swapped_vertex[] = {{PG_ENDPOINT_ONE, 0}, {PG_ENDPOINT_ZERO, 0}};
	const struct pg_dimension_map *intrinsic = NULL;
	uint64_t before_request = synthesis.steps;
	assert(pg_synthesis_permutation_source_face(&synthesis, &dimensions, destination, pending_input(type_job),
		pg_dimension_map(&dimensions, 2, 2, swapped_axes),
		pg_dimension_map(&dimensions, 0, 2, swapped_vertex), &intrinsic) == selected);
	assert(intrinsic == pg_dimension_identity(&dimensions, 0));
	assert(synthesis.steps == before_request && !pg_pending_result(selected));
	const struct pg_evidence *endpoint = complete_pending(&synthesis, selected, PG_SYNTHESIS_DONE);
	const struct pg_evidence *type = pg_synthesis_result(type_job);
	assert(type && endpoint);
	/* Driving the selected Face does not schedule an unrelated discovery root. */
	const struct pg_evidence *recovered = complete_pending(&synthesis, recovery, PG_SYNTHESIS_DONE);
	assert(recovered && recovered == pg_identity_formation(typing, type));
	struct pg_pending *canonical_recovery = pg_synthesis_identity_formation(&synthesis,
		checked_input(type));
	assert(forwarded_output(pg_pending_job(recovery)).pending == canonical_recovery);
	assert(!pg_pending_job(recovery)->result);
	assert(pg_synthesis_pending_status(canonical_recovery) == PG_SYNTHESIS_DONE);
	assert(pg_pending_result(canonical_recovery) == recovered);
	struct pg_pending *selected_canonical = pg_synthesis_identity_face(&synthesis, destination, checked_input(type), face);
	assert(forwarded_output(pg_pending_job(selected)).pending == selected_canonical);
	assert(!pg_pending_job(selected)->result);
	assert(pg_synthesis_pending_status(selected_canonical) == PG_SYNTHESIS_DONE);
	assert(pg_pending_result(selected_canonical) == endpoint);
	struct pg_pending *recovered_face = pg_synthesis_identity_face(&synthesis, destination, checked_input(recovered), face);
	assert(recovered_face != selected_canonical);
	assert(complete_pending(&synthesis, recovered_face, PG_SYNTHESIS_DONE) == endpoint);
	const struct pg_evidence *wrapped_type = pg_prove_value_type(typing, pg_prove_type_value(typing, type));
	assert(complete_pending(&synthesis, pg_synthesis_identity_face(&synthesis, destination, checked_input(wrapped_type), face),
		PG_SYNTHESIS_DONE) == endpoint);
	const struct pg_evidence *map = pg_synthesis_result(map_job);
	assert(map);
	size_t warm_jobs = synthesis.jobs.count;
	struct pg_synthesis_input canonical = pg_synthesis_reindex_input(&synthesis,
		checked_input(map), checked_input(pg_context_declared_input(typing, opposite)));
	assert(canonical.checked == type && !canonical.pending && synthesis.jobs.count == warm_jobs);
	complete_input(&synthesis, pg_synthesis_reindex_input(&synthesis,
		formation, formation), PG_SYNTHESIS_REJECTED);
	complete_pending(&synthesis, pg_synthesis_identity_face(&synthesis, destination, pending_input(map_job), face), PG_SYNTHESIS_REJECTED);
	complete_pending(&synthesis, pg_synthesis_identity_formation(&synthesis, pending_input(map_job)), PG_SYNTHESIS_REJECTED);
	complete_pending(&synthesis, pg_synthesis_identity_formation(&synthesis,
		checked_input(pg_prove_universe(typing, empty, 0))), PG_SYNTHESIS_UNSUPPORTED);
	assert(pg_evidence_context(type) == pg_evidence_context(destination));
	assert(pg_evidence_judgement(type) == PG_JUDGEMENT_VALUE_TYPE);
	assert(pg_evidence_classifier(type) == pg_evidence_classifier(pg_context_declared_input(typing, original)));
	assert(!pg_context_lookup(pg_evidence_context(destination), pg_evidence_context(opposite)->binder));
	/* A fully degenerate square supplies all its boundaries without a center
	 * assumption. Test the transposed classifier independently of a symmetry rule. */
	const struct pg_evidence *closed_type = pg_prove_universe(typing, empty, 1);
	const struct pg_evidence *closed_value = pg_prove_type_value(typing,
		pg_prove_universe(typing, empty, 0));
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *next = pg_prove_identity_type(typing, closed_type, closed_value, closed_value);
		closed_value = pg_prove_reflexivity(typing, closed_type, closed_value);
		closed_type = next;
		assert(closed_type && closed_value);
	}
	cursor = template;
	for (size_t i = 8; i; --i, cursor = pg_context_parent_input(typing, cursor)) {
		const struct pg_binding_face *binding = pg_binding_face_view(pg_evidence_context(cursor)->binder);
		const struct pg_dimension_map *ordered, *intrinsic;
		assert(pg_dimension_face_factor(&dimensions, binding->face, &ordered, &intrinsic) == 0);
		assert(intrinsic == pg_dimension_identity(&dimensions, ordered->source));
		images[i - 1] = (struct pg_synthesis_input){.pending = pg_synthesis_identity_face(&synthesis, empty, checked_input(closed_type), ordered)};
	}
	struct pg_synthesis_job *closed_map = pg_synthesis_substitution(&synthesis, checked_input(template), checked_input(empty), 8, images);
	struct pg_synthesis_job *target_type = pg_pending_job(pg_synthesis_reindex_input(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(closed_map)}, formation).pending);
	struct pg_synthesis_input center = checked_input(closed_value);
	struct pg_synthesis_job *checked = pg_synthesis_expect_inputs(&synthesis,
		center, (struct pg_synthesis_input){.pending = pg_synthesis_pending(target_type)});
	assert(checked && pg_synthesis_expect_inputs(&synthesis,
		center, (struct pg_synthesis_input){.pending = pg_synthesis_pending(target_type)}) == checked);
	assert(!pg_synthesis_result(target_type));
	const struct pg_evidence *checked_center = complete(&synthesis, checked, PG_SYNTHESIS_DONE);
	const struct pg_evidence *transposed_type = pg_synthesis_result(target_type);
	assert(pg_evidence_classifier(checked_center) == pg_evidence_subject(transposed_type)->core);
	assert(pg_evidence_subject(checked_center)->core == pg_evidence_subject(closed_value)->core);
	struct pg_synthesis_job *canonical_check = pg_synthesis_expect_inputs(&synthesis,
		center, (struct pg_synthesis_input){.checked = transposed_type});
	assert(pg_synthesis_status(canonical_check) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(canonical_check) == checked_center);
	complete(&synthesis, pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(target_type)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(target_type)}), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	pg_dimensions_destroy(&dimensions);
}

static void dependent_cube_substitution(struct pg_typing *typing)
{
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, typing->graph) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *a = pg_binder(typing->graph), *x = pg_binder(typing->graph);
	const struct pg_evidence *source = pg_prove_context_extension(typing, empty, a,
		pg_prove_universe(typing, empty, 0));
	source = pg_prove_context_extension(typing, source, x,
		pg_prove_value_type(typing, pg_prove_variable(typing, source, a)));
	for (size_t dimension = 1; dimension <= 2; ++dimension) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(pg_whnf_work_init(&work, typing->graph) == 0);
		assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
		const struct pg_binding_cube *cubes[] = {
			pg_binding_cube(&dimensions, dimension), pg_binding_cube(&dimensions, dimension)};
		struct pg_coordinate swap[] = {{PG_AXIS, 1}, {PG_AXIS, 0}};
		const struct pg_dimension_map *order = dimension == 1 ? pg_dimension_identity(&dimensions, 1)
			: pg_dimension_map(&dimensions, 2, 2, swap);
		const struct pg_evidence *original = pg_identity_cube_context(typing, &dimensions, source, 2, cubes,
			pg_dimension_identity(&dimensions, dimension));
		const struct pg_evidence *target = pg_identity_cube_context(typing, &dimensions, source, 2, cubes, order);
		assert(original && target);
		size_t count = dimension == 1 ? 6 : 18;
		struct pg_synthesis_input images[18];
		const struct pg_evidence *cursor = target;
		for (size_t i = count; i; --i, cursor = pg_context_parent_input(typing, cursor)) {
			const struct pg_binding_face *binding = pg_binding_face_view(pg_evidence_context(cursor)->binder);
			const struct pg_dimension_map *ordered, *intrinsic;
			assert(pg_dimension_face_factor(&dimensions, binding->face, &ordered, &intrinsic) == 0);
			/* Deliberately omit the intrinsic center permutation. Geometry alone
			 * must not certify a substitution of the dependent telescope. */
			const struct pg_binding_face *image = pg_binding_face(&dimensions, binding->cube, ordered);
			const struct pg_evidence *value = pg_prove_variable(typing, original, &image->variable);
			assert(value);
			images[i - 1] = checked_input(value);
		}
		assert(cursor == empty);
		struct pg_synthesis_job *map = pg_synthesis_substitution(&synthesis, checked_input(target), checked_input(original), count, images);
		if (dimension == 1) {
			const struct pg_evidence *result = complete(&synthesis, map, PG_SYNTHESIS_DONE);
			assert(pg_evidence_premise(result, 0) == target);
		} else {
			const struct pg_evidence *type_cube = target;
			for (size_t i = 0; i < 9; ++i) type_cube = pg_context_parent_input(typing, type_cube);
			complete(&synthesis, pg_synthesis_substitution(&synthesis,
				checked_input(pg_context_parent_input(typing, type_cube)), checked_input(original), 8, images), PG_SYNTHESIS_DONE);
			complete(&synthesis, pg_synthesis_substitution(&synthesis,
				checked_input(type_cube), checked_input(original), 9, images), PG_SYNTHESIS_REJECTED);
			complete(&synthesis, map, PG_SYNTHESIS_REJECTED);
			assert(!pg_synthesis_result(map));
		}
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
	}
	pg_dimensions_destroy(&dimensions);
}

static void open_eliminator_conversion(struct pg_typing *typing)
{
	struct pg_graph *graph = typing->graph;
	const struct pg_object *x = pg_binder(graph), *self = pg_binder(graph);
	const struct pg_term *variable = pg_reference(graph, x);
	const struct pg_term *identity = pg_lambda(graph, x, variable);
	const struct pg_term *loop = pg_lambda(graph, self,
		pg_application(graph, pg_reference(graph, self), pg_reference(graph, self)));
	loop = pg_application(graph, loop, loop);
	const size_t arities[] = {0, 0};
	const struct pg_data_layout *layout = pg_data_layout(graph, 2, arities);
	const struct pg_term *zero = pg_reference(graph, pg_data_constructor(layout, 0));
	struct pg_match_clause branches[] = {
		{pg_data_constructor(layout, 0), zero}, {pg_data_constructor(layout, 1), loop}};
	const struct pg_term *open = pg_data_match(graph, layout, variable, 2, branches);
	const struct pg_term *over = pg_application(graph, open, variable);
	const struct pg_term *wrapped = pg_application(graph, pg_reference(graph, &pg_total_result_operation), over);
	const struct pg_term *forced = pg_application(graph, pg_reference(graph, &pg_force_operation), over);
	const struct pg_term *closed = pg_data_match(graph, layout,
		pg_application(graph, identity, zero), 2, branches);
	/* Congruence must still reduce selected children, and a fold continuation
	 * may expose its right-unit rule only after beta reduction. */
	branches[1].branch = variable;
	const struct pg_term *plain = pg_data_match(graph, layout, variable, 2, branches);
	branches[1].branch = pg_application(graph, identity, variable);
	const struct pg_term *expanded = pg_data_match(graph, layout, variable, 2, branches);
	const struct pg_term *returned = pg_application(graph, pg_reference(graph, &pg_return_operation), variable);
	const struct pg_term *unit = pg_lambda(graph, x, returned);
	const struct pg_term *fold = pg_computation_fold(graph, variable,
		pg_application(graph, identity, unit), 0, NULL);
	const struct pg_term *left[] = {open, wrapped, forced, closed, expanded, fold};
	const struct pg_term *right[] = {zero, zero, zero, zero, plain, variable};
	const uint64_t chunks[] = {1, 7, 64};
	for (size_t c = 0; c < sizeof(chunks) / sizeof(*chunks); ++c) {
		struct pg_whnf_work work;
		assert(!pg_whnf_work_init(&work, graph));
		for (size_t i = 0; i < sizeof(left) / sizeof(*left); ++i) {
			struct pg_conversion comparison;
			assert(!pg_conversion_init(&comparison, &work, left[i], right[i]));
			for (uint64_t n = 0; n < 10000 && pg_conversion_status(&comparison) == PG_CONVERSION_PENDING; n += chunks[c])
				pg_conversion_advance(&comparison, chunks[c]);
			assert(pg_conversion_status(&comparison) == (i < 3 ? PG_CONVERSION_DIFFERENT : PG_CONVERSION_EQUAL));
			assert(!!pg_conversion_certificate(&comparison) == (i >= 3));
			pg_conversion_destroy(&comparison);
		}
		pg_whnf_work_destroy(&work);
	}
}

static void direct_checked_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *type = pg_prove_universe(typing, empty, 1);
	const struct pg_evidence *value = pg_prove_type_value(typing, pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *extended = pg_prove_context_extension(typing, empty, pg_binder(typing->graph), type);
	const struct pg_evidence *map = pg_prove_substitution(typing, empty, extended, 0, NULL);
	const struct pg_evidence *local_value = pg_prove_type_value(typing, pg_prove_universe(typing, extended, 0));
	const struct pg_evidence *local_type = pg_prove_universe(typing, extended, 1);
	struct pg_synthesis_input v = {.checked = value}, t = {.checked = type}, m = {.checked = map};
	size_t jobs = synthesis.jobs.count, terms = typing->graph->terms.count, proofs = typing->proofs.count;
	struct pg_synthesis_job *check = pg_synthesis_expect_inputs(&synthesis, v, t);
	struct pg_synthesis_job *reindex = pg_pending_job(pg_synthesis_reindex_input(&synthesis, m, v).pending);
	assert(check && reindex && synthesis.jobs.count == jobs + 2);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs && !synthesis.steps);
	assert(pg_synthesis_expect_input(check).checked == value && !pg_synthesis_expect_input(check).pending);
	assert(pg_synthesis_rule_input(&synthesis, reindex, 0).checked == map);
	assert(pg_synthesis_plain_rule_inputs(&synthesis, PG_REINDEX, NULL, 2,
		(struct pg_synthesis_input[]){m, v}) == reindex);
	assert(pg_synthesis_reindex_input(&synthesis, m, v).pending == pg_synthesis_pending(reindex));
	assert(pg_synthesis_expect_inputs(&synthesis, v, t) == check);
	assert(synthesis.jobs.count == jobs + 2);
	struct pg_synthesis_job *local = pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = local_value}, (struct pg_synthesis_input){.checked = local_type});
	assert(local && local != check && pg_evidence_subject(local_value)->core == pg_evidence_subject(value)->core);
	struct pg_synthesis_job *foreign = pg_synthesis_plain_rule_inputs(&other, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){checked_input(empty), checked_input(value)});
	assert(!pg_synthesis_expect_inputs(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(foreign)}, t));
	assert(!pg_synthesis_input_owned(&synthesis, pg_synthesis_reindex_input(&synthesis, m, (struct pg_synthesis_input){.pending = pg_synthesis_pending(foreign)})));
	assert(!pg_synthesis_expect_inputs(&synthesis, (struct pg_synthesis_input){0}, t));
	assert(!pg_synthesis_input_owned(&synthesis, pg_synthesis_reindex_input(&synthesis, m, (struct pg_synthesis_input){value, pg_synthesis_pending(check)})));
	assert(!pg_synthesis_expect_inputs(&synthesis, (struct pg_synthesis_input){value, pg_synthesis_pending(check)}, t));
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && !pg_synthesis_result(check) && !pg_synthesis_result(reindex));
	const struct pg_evidence *checked = complete(&synthesis, check, PG_SYNTHESIS_DONE);
	same_judgement(checked, value);
	assert(pg_evidence_rule(checked) == PG_TYPE_CONVERSION && pg_evidence_premise(checked, 0) == value);
	same_judgement(complete(&synthesis, local, PG_SYNTHESIS_DONE), local_value);
	same_judgement(complete(&synthesis, reindex, PG_SYNTHESIS_DONE), local_value);
	struct pg_synthesis_job *mismatch = pg_synthesis_expect_inputs(&synthesis, v,
		(struct pg_synthesis_input){.checked = local_type});
	complete(&synthesis, mismatch, PG_SYNTHESIS_REJECTED);
	complete_input(&synthesis, pg_synthesis_reindex_input(&synthesis, m,
		(struct pg_synthesis_input){.checked = local_value}), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *dependent = pg_pending_job(pg_synthesis_reindex_input(&synthesis, m,
		(struct pg_synthesis_input){.pending = pg_synthesis_pending(mismatch)}).pending);
	complete(&synthesis, dependent, PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void reindex_frontier_sharing(void)
{
	struct pg_graph graph;
	struct pg_typing typing;
	struct pg_whnf_work reduction;
	struct pg_synthesis synthesis, resumed;
	assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
	assert(!pg_whnf_work_init(&reduction, &graph));
	assert(!pg_synthesis_init(&synthesis, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_object *x = pg_binder(&graph);
	const struct pg_evidence *context = pg_prove_context_extension(&typing, empty, x, pg_prove_universe(&typing, empty, 1));
	const struct pg_evidence *value = pg_prove_variable(&typing, context, x);
	const struct pg_evidence *image = pg_prove_type_value(&typing, pg_prove_universe(&typing, empty, 0));
	const struct pg_evidence *map = pg_prove_substitution(&typing, context, empty, 1, &image);
	assert(value && map && !pg_reindex_receipt(&typing, map, value));
	const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis, pg_synthesis_root(&synthesis),
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "x", .length = 1}, x, checked_input(context));
	struct pg_synthesis_job *producers[] = {request(&synthesis, scope, "a:=x;"), request(&synthesis, scope, "b:=x;")};
	struct pg_synthesis_job *requests[2];
	for (size_t i = 0; i < 2; ++i) {
		struct pg_synthesis_input premises[] = {checked_input(map), pending_input(producers[i])};
		requests[i] = pg_synthesis_plain_rule_inputs(&synthesis, PG_REINDEX, NULL, 2, premises);
		assert(pg_synthesis_reindex_input(&synthesis, premises[0], premises[1]).pending == pg_synthesis_pending(requests[i]));
		assert(requests[i] && !pg_synthesis_result(requests[i]));
		size_t next = SIZE_MAX;
		assert(pg_synthesis_rule_frontier(&synthesis, requests[i], &next) == 1 && !next);
		assert(pg_synthesis_rule_resume(&synthesis, requests[i], 2) == -1);
	}
	assert(requests[0] != requests[1]);
	struct pg_occurrence_action *action = pg_occurrence_action_request(&typing,
		pg_evidence_context_map(map), pg_evidence_subject(value));
	assert(action && !pg_occurrence_action_steps(action));
	size_t jobs = synthesis.jobs.count, proofs = typing.proofs.count, terms = graph.terms.count;
	pg_synthesis_advance(&synthesis, 0);
	assert(jobs == synthesis.jobs.count && proofs == typing.proofs.count && terms == graph.terms.count);
	assert(!synthesis.steps && !pg_occurrence_action_steps(action));
	while (!pg_synthesis_result(requests[0]) || !pg_synthesis_result(requests[1])) {
		uint64_t steps = pg_occurrence_action_steps(action);
		pg_synthesis_advance(&synthesis, 1);
		assert(pg_occurrence_action_steps(action) <= steps + 1 && synthesis.steps < 1000);
		if (pg_occurrence_action_steps(action) > steps) {
			size_t next;
			for (size_t i = 0; i < 2; ++i) {
				if (pg_synthesis_status(requests[i]) != PG_SYNTHESIS_PENDING) continue;
				if (pg_synthesis_rule_frontier(&synthesis, requests[i], &next) == 1) assert(next < 2);
			}
		}
	}
	assert(pg_synthesis_result(producers[0]) == value && pg_synthesis_result(producers[1]) == value);
	const struct pg_evidence *result = pg_synthesis_result(requests[0]);
	assert(result == pg_synthesis_result(requests[1]) && result == pg_reindex_receipt(&typing, map, value));
	assert(pg_evidence_premise(result, 0) == map && pg_evidence_premise(result, 1) == value);
	const void *checked_key[] = {requests[0]->inputs[0], NULL, NULL, map, NULL, value, NULL};
	assert(!pg_synthesis_work_find(&synthesis, pg_synthesis_work_role(requests[0]), 7, checked_key, NULL));
	jobs = synthesis.jobs.count; proofs = typing.proofs.count; terms = graph.terms.count;
	uint64_t steps = synthesis.steps, action_steps = pg_occurrence_action_steps(action);
	for (size_t i = 0; i < 2; ++i)
		assert(pg_synthesis_reindex_input(&synthesis, checked_input(map), pending_input(producers[i])).pending == pg_synthesis_pending(requests[i]));
	struct pg_synthesis_input warm = pg_synthesis_reindex_input(&synthesis, checked_input(map), checked_input(value));
	assert(warm.checked == result && !warm.pending);
	assert(jobs == synthesis.jobs.count && proofs == typing.proofs.count && terms == graph.terms.count);
	assert(steps == synthesis.steps && action_steps == pg_occurrence_action_steps(action));
	/* Exact proof selections share the action, not their admitted receipts. */
	const struct pg_evidence *identity = pg_prove_substitution(&typing, empty, empty, 0, NULL);
	const struct pg_evidence *alternate_image = pg_prove_reindex(&typing, identity, image);
	assert(alternate_image != image && pg_evidence_subject(alternate_image) == pg_evidence_subject(image));
	const struct pg_evidence *alternate_map = pg_prove_substitution(&typing, context, empty, 1, &alternate_image);
	assert(alternate_map != map && pg_evidence_context_map(alternate_map) == pg_evidence_context_map(map));
	struct pg_synthesis_input alternate = pg_synthesis_reindex_input(&synthesis, checked_input(alternate_map), checked_input(value));
	const struct pg_evidence *selected = complete_input(&synthesis, alternate, PG_SYNTHESIS_DONE);
	assert(selected != result && pg_evidence_subject(selected) == pg_evidence_subject(result));
	assert(pg_evidence_premise(selected, 0) == alternate_map && pg_evidence_premise(selected, 1) == value);
	assert(pg_occurrence_action_steps(action) == action_steps);
	assert(pg_synthesis_reindex_input(&synthesis, checked_input(alternate_map), checked_input(value)).pending == alternate.pending);
	/* Finishing a structural action cannot admit its result as a checked rule. */
	const struct pg_evidence *formation = pg_prove_universe(&typing, context, 0);
	struct pg_occurrence_action *unadmitted = pg_occurrence_action_request(&typing,
		pg_evidence_context_map(map), pg_evidence_subject(formation));
	while (pg_occurrence_action_advance(unadmitted, 1) == PG_SUBSTITUTION_PENDING) {}
	assert(pg_occurrence_action_result(unadmitted) && !pg_reindex_receipt(&typing, map, formation));
	pg_synthesis_destroy(&synthesis);
	assert(!pg_synthesis_init(&resumed, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	warm = pg_synthesis_reindex_input(&resumed, checked_input(map), checked_input(value));
	assert(warm.checked == result && !warm.pending && !resumed.jobs.count && !resumed.steps);
	assert(!resumed.rule_inputs.count);
	struct pg_synthesis_job *raw = pg_synthesis_plain_rule_inputs(&resumed, PG_REINDEX, NULL, 2,
		(struct pg_synthesis_input[]){checked_input(map), checked_input(formation)});
	assert(raw && pg_synthesis_reindex_input(&resumed, checked_input(map), checked_input(formation)).pending == pg_synthesis_pending(raw));
	const struct pg_evidence *admitted = complete_input(&resumed,
		pg_synthesis_reindex_input(&resumed, checked_input(map), checked_input(formation)), PG_SYNTHESIS_DONE);
	assert(admitted == pg_reindex_receipt(&typing, map, formation));
	struct pg_synthesis_input premises[] = {checked_input(map), checked_input(value)};
	struct pg_derivation_input invalid = {.rule = PG_REINDEX, .count = 2, .source = pg_evidence_subject(value)->core};
	complete(&resumed, pg_synthesis_rule_inputs(&resumed, &invalid, premises, NULL, NULL), PG_SYNTHESIS_REJECTED);
	complete(&resumed, pg_synthesis_plain_rule_inputs(&resumed, PG_REINDEX, NULL, 1, premises), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&resumed);
	pg_whnf_work_destroy(&reduction);
	pg_typing_destroy(&typing);
	pg_graph_destroy(&graph);
}

static void identity_classifier_queries(void)
{
	struct pg_graph graph;
	struct pg_typing typing;
	struct pg_whnf_work work;
	struct pg_synthesis first, second;
	assert(!pg_graph_init(&graph));
	assert(!pg_typing_init(&typing, &graph));
	assert(!pg_whnf_work_init(&work, &graph));
	assert(!pg_synthesis_init(&first, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&second, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_object *x = pg_binder(&graph);
	const struct pg_evidence *context = pg_prove_context_extension(&typing, empty, x,
		pg_prove_universe(&typing, empty, 0));
	const struct pg_evidence *value = pg_prove_variable(&typing, context, x);
	const struct pg_evidence *map = pg_prove_substitution(&typing, context, context, 1, &value);
	const struct pg_evidence *universe = pg_prove_universe(&typing, context, 0);
	const struct pg_evidence *returned = pg_prove_return(&typing, pg_prove_type_value(&typing, universe));
	assert(returned);
	const struct pg_occurrence *retained = pg_evidence_subject(returned)->type;
	const struct pg_evidence *ready = pg_evidence_for_subject(&typing, retained, NULL);
	assert(ready);
	size_t before = typing.typed_queries.count;
	assert(pg_prove_classifier(&typing, context, returned) == ready);
	assert(!pg_prove_classifier(&typing, empty, returned));
	assert(typing.typed_queries.count == before);
	struct pg_typed_query *return_query = pg_classifier_request(&typing, context, returned);
	assert(return_query && pg_classifier_request(&typing, context, returned) == return_query);
	assert(pg_prove_classifier(&typing, context, returned) == ready && !pg_typed_query_steps(return_query));
	assert(pg_typed_query_advance(return_query, 1) == 1 && pg_typed_query_result(return_query) == ready);
	assert(pg_prove_classifier(&typing, context, returned) == ready && typing.typed_queries.count == before + 1);
	struct pg_typed_query *query = pg_classifier_request(&typing, context, value);
	assert(query && !pg_typed_query_steps(query) && !pg_typed_query_result(query));
	struct pg_synthesis_job *reflexivity = pg_synthesis_reflexivity(&first, context, checked_input(value));
	struct pg_synthesis_job *family = pg_synthesis_family_action(&second, checked_input(value), map, map, 0, NULL);
	assert(reflexivity && family && first.jobs.count == 1 && second.jobs.count == 1);
	size_t terms = graph.terms.count, proofs = typing.proofs.count, queries = typing.typed_queries.count;
	pg_synthesis_advance(&first, 0);
	pg_synthesis_advance(&second, 0);
	assert(!first.steps && !second.steps && !pg_typed_query_steps(query));
	assert(graph.terms.count == terms && typing.proofs.count == proofs && typing.typed_queries.count == queries);
	/* Even a query completed in one transition yields before building the
	 * action. Cancelling its borrower must not discard the shared answer. */
	pg_synthesis_advance(&first, 1);
	assert(pg_typed_query_steps(query) == 1 && pg_typed_query_result(query));
	assert(pg_synthesis_status(reflexivity) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(reflexivity));
	assert(first.jobs.count == 1 && second.jobs.count == 1);
	pg_synthesis_destroy(&first);
	uint64_t steps = pg_typed_query_steps(query);
	while (pg_synthesis_status(family) == PG_SYNTHESIS_PENDING) {
		pg_synthesis_advance(&second, 1);
		assert(pg_typed_query_steps(query) == steps && second.steps < 1000);
	}
	assert(pg_synthesis_status(family) == PG_SYNTHESIS_DONE && second.jobs.count == 1);
	same_judgement(pg_synthesis_result(family), pg_prove_family_action(&typing,
		pg_typed_query_result(query), value, map, map, 0, NULL));
	assert(pg_classifier_request(&typing, context, value) == query);
	reflexivity = pg_synthesis_reflexivity(&second, context, checked_input(value));
	assert(reflexivity && second.jobs.count == 2);
	pg_synthesis_advance(&second, 1);
	assert(pg_synthesis_status(reflexivity) == PG_SYNTHESIS_DONE && pg_synthesis_result(reflexivity));
	assert(pg_typed_query_steps(query) == steps);
	terms = graph.terms.count; proofs = typing.proofs.count; queries = typing.typed_queries.count;
	assert(pg_synthesis_reflexivity(&second, context, checked_input(value)) == reflexivity);
	assert(pg_synthesis_family_action(&second, checked_input(value), map, map, 0, NULL) == family);
	pg_synthesis_advance(&second, 100);
	assert(second.jobs.count == 2 && graph.terms.count == terms && typing.proofs.count == proofs);
	assert(typing.typed_queries.count == queries && pg_typed_query_steps(query) == steps);
	struct pg_synthesis_job *wrong_scope = pg_synthesis_reflexivity(&second, empty, checked_input(value));
	complete(&second, wrong_scope, PG_SYNTHESIS_REJECTED);
	assert(typing.typed_queries.count == queries);
	const struct pg_evidence *pi = pg_prove_pi(&typing, context,
		pg_prove_return_type(&typing, pg_prove_universe(&typing, context, 0)));
	assert(pi);
	complete(&second, pg_synthesis_reflexivity(&second, empty, checked_input(pi)), PG_SYNTHESIS_UNSUPPORTED);
	assert(typing.typed_queries.count == queries);
	pg_synthesis_destroy(&second);
	pg_whnf_work_destroy(&work);
	pg_typing_destroy(&typing);
	pg_graph_destroy(&graph);
}

static void direct_classifier_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *x = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, x, pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *value = pg_prove_variable(typing, context, x);
	struct pg_synthesis_input c = checked_input(context), v = checked_input(value);
	struct pg_synthesis_job *normalized = pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, c, v).pending);
	struct pg_pending *formation = pg_synthesis_classifier_in(&synthesis, c, v);
	assert(normalized && formation && !pg_pending_job(formation) && synthesis.jobs.count == 1);
	assert(pg_synthesis_classifier_input(normalized).checked == value);
	assert(pg_synthesis_classifier_formation_input(&synthesis, formation).checked == value);
	struct pg_typed_query *query = pg_classifier_request(typing, context, value);
	assert(pg_pending_query(formation) == query);
	uint64_t steps = pg_typed_query_steps(query);
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && pg_typed_query_steps(query) == steps && !pg_synthesis_result(normalized));
	while (pg_synthesis_status(normalized) == PG_SYNTHESIS_PENDING) {
		steps = pg_typed_query_steps(query);
		pg_synthesis_advance(&synthesis, 1);
		assert(pg_typed_query_steps(query) <= steps + 1 && synthesis.steps < 1000);
	}
	assert(pg_synthesis_result(normalized) == value);
	assert(complete_pending(&synthesis, formation, PG_SYNTHESIS_DONE) == pg_typed_query_result(query));
	assert(query == pg_classifier_request(typing, context, value));
	/* Normalization borrows the existing query and never creates another
	 * classifier-formation or Evidence-adapter Job. */
	assert(synthesis.jobs.count == 2);
	struct pg_synthesis_structure shape = pg_synthesis_type_structure_input(&synthesis, (struct pg_synthesis_input){.pending = formation});
	assert(!shape.pending && shape.term == pg_evidence_classifier(value) && synthesis.jobs.count == 2);
	complete_structure(&synthesis, shape, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_type_structure_result(shape) == pg_evidence_classifier(value));
	const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis, pg_synthesis_root(&synthesis),
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "x", .length = 1}, x, checked_input(context));
	struct pg_synthesis_job *first = request(&synthesis, scope, "a := x;");
	struct pg_synthesis_job *second = request(&synthesis, scope, "b := x;");
	struct pg_synthesis_job *first_normal = pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, c, pending_input(first)).pending);
	struct pg_synthesis_job *second_normal = pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, c, pending_input(second)).pending);
	assert(first_normal != second_normal && first != second);
	assert(complete(&synthesis, first_normal, PG_SYNTHESIS_DONE) == value);
	assert(complete(&synthesis, second_normal, PG_SYNTHESIS_DONE) == value);
	size_t jobs = synthesis.jobs.count;
	assert(pg_synthesis_normalize_classifier(&synthesis, c, pending_input(first)).pending == pg_synthesis_pending(first_normal));
	assert(pg_synthesis_normalize_classifier(&synthesis, checked_input(context), checked_input(value)).pending == pg_synthesis_pending(normalized));
	assert(synthesis.jobs.count == jobs);
	struct pg_synthesis_job *foreign = pg_synthesis_plain_rule_inputs(&other, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){checked_input(context), checked_input(value)});
	jobs = synthesis.jobs.count;
	assert(!pg_synthesis_normalize_classifier(&synthesis, c, pending_input(foreign)).pending);
	assert(!pg_synthesis_classifier_in(&synthesis, c, pending_input(foreign)));
	struct pg_synthesis_input invalid = {.checked = value, .pending = pg_synthesis_pending(normalized)};
	assert(!pg_synthesis_normalize_classifier(&synthesis, c, invalid).pending);
	assert(!pg_synthesis_classifier_in(&synthesis, c, invalid));
	assert(synthesis.jobs.count == jobs);
	/* Input discovery finishes without publishing a second classifier answer.
	 * Two source producers converge on the same typing-owned query. */
	const struct pg_object *y = pg_binder(typing->graph);
	const struct pg_evidence *probe_context = pg_prove_context_extension(typing, empty, y,
		pg_prove_universe(typing, empty, 0));
	const struct pg_source_scope *probe_scope = pg_synthesis_bind(&synthesis, pg_synthesis_root(&synthesis),
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "y", .length = 1}, y, checked_input(probe_context));
	struct pg_synthesis_job *probe = request(&synthesis, probe_scope, "v := y;");
	struct pg_pending *discovery = pg_synthesis_classifier_in(&synthesis, checked_input(probe_context), pending_input(probe));
	struct pg_synthesis_job *owner = pg_pending_job(discovery);
	assert(owner && !pg_pending_query(discovery) && !owner->result);
	steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == steps && !pg_pending_query(discovery));
	while (!pg_pending_query(discovery)) {
		assert(synthesis.steps < steps + 1000);
		pg_synthesis_advance(&synthesis, 1);
	}
	struct pg_typed_query *discovered = pg_pending_query(discovery);
	assert(owner->status == PG_SYNTHESIS_DONE && !owner->result && !discovered->status);
	assert(pg_synthesis_pending_status(discovery) == PG_SYNTHESIS_PENDING);
	assert(!pg_pending_result(discovery));
	assert(pg_synthesis_classifier_in(&synthesis, checked_input(probe_context), pending_input(probe)) == discovery);
	struct pg_pending *known = pg_synthesis_classifier_in(&synthesis, checked_input(probe_context),
		checked_input(pg_synthesis_result(probe)));
	assert(!pg_pending_job(known) && pg_pending_query(known) == discovered);
	struct pg_graph storage;
	struct pg_effect_inference effects;
	struct pg_synthesis_input exports[] = {{.pending = discovery}, {.pending = known}};
	const void *export_keys[] = {pg_typed_query_result(discovered), pg_typed_query_result(discovered), NULL};
	assert(!pg_graph_init(&storage) && !pg_effect_inference_init(&effects, &storage));
	steps = synthesis.steps;
	uint64_t query_steps = pg_typed_query_steps(discovered);
	jobs = synthesis.jobs.count;
	assert(pg_synthesis_export_rules(&synthesis, 2, exports, &storage, &effects, 1, export_keys, inspect_root_keys) == 1);
	assert(synthesis.steps == steps && pg_typed_query_steps(discovered) == query_steps);
	assert(synthesis.jobs.count == jobs && !discovered->status && !owner->result);
	pg_effect_inference_destroy(&effects);
	pg_graph_destroy(&storage);
	struct pg_synthesis_input proof_input = {.pending = discovery};
	struct pg_synthesis_job *consumer = pg_synthesis_plain_rule_inputs(&synthesis, PG_VALUE_FROM_TYPE, NULL, 1, &proof_input);
	assert(complete(&synthesis, consumer, PG_SYNTHESIS_DONE));
	assert(!owner->result && pg_synthesis_result(owner) == pg_typed_query_result(discovered));
	assert(pg_synthesis_pending_status(discovery) == PG_SYNTHESIS_DONE);
	assert(!pg_graph_init(&storage) && !pg_effect_inference_init(&effects, &storage));
	steps = synthesis.steps;
	query_steps = pg_typed_query_steps(discovered);
	jobs = synthesis.jobs.count;
	size_t proofs = typing->proofs.count, terms = typing->graph->terms.count;
	export_keys[0] = export_keys[1] = pg_typed_query_result(discovered);
	assert(!pg_synthesis_export_rules(&synthesis, 2, exports, &storage, &effects, 1, export_keys, inspect_root_keys));
	assert(synthesis.steps == steps && pg_typed_query_steps(discovered) == query_steps);
	assert(synthesis.jobs.count == jobs && typing->proofs.count == proofs && typing->graph->terms.count == terms);
	assert(!owner->result);
	pg_effect_inference_destroy(&effects);
	pg_graph_destroy(&storage);
	assert(!pg_synthesis_classifier_in(&other, checked_input(probe_context), proof_input));
	assert(pg_synthesis_input_owned(&other, (struct pg_synthesis_input){.pending = known}));
	struct pg_synthesis_job *alias = request(&synthesis, probe_scope, "w := y;");
	struct pg_pending *alias_query = pg_synthesis_classifier_in(&synthesis, checked_input(probe_context), pending_input(alias));
	assert(complete_pending(&synthesis, alias_query, PG_SYNTHESIS_DONE) == pg_typed_query_result(discovered));
	assert(pg_pending_query(alias_query) == discovered && !pg_pending_job(alias_query)->result);
	complete(&synthesis, pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, checked_input(empty), v).pending), PG_SYNTHESIS_REJECTED);
	struct pg_pending *invalid_formation = pg_synthesis_classifier_in(&synthesis, checked_input(empty), v);
	shape = pg_synthesis_type_structure_input(&synthesis, (struct pg_synthesis_input){.pending = invalid_formation});
	assert(!shape.pending && shape.term == pg_evidence_classifier(value) && !pg_pending_result(invalid_formation));
	complete_pending(&synthesis, invalid_formation, PG_SYNTHESIS_UNSUPPORTED);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	assert(pg_pending_result(known) == pg_typed_query_result(discovered));
	pg_whnf_work_destroy(&work);
}

static void classifier_query_lifetime(void)
{
	for (int completed = 0; completed < 2; ++completed) {
		struct pg_graph graph, storage;
		struct pg_typing typing, foreign;
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_graph_init(&graph) && !pg_graph_init(&storage));
		assert(!pg_typing_init(&typing, &graph) && !pg_typing_init(&foreign, &graph));
		assert(!pg_whnf_work_init(&work, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_evidence *context = pg_prove_empty_context(&typing);
		const struct pg_evidence *value = pg_prove_type_value(&typing, pg_prove_universe(&typing, context, 0));
		struct pg_pending *pending = pg_synthesis_classifier_in(&synthesis, checked_input(context), checked_input(value));
		assert(pending && !pg_pending_job(pending));
		assert(pg_synthesis_advance_pending(&synthesis, pending, 0) == PG_SYNTHESIS_PENDING && !synthesis.steps);
		if (completed) assert(complete_pending(&synthesis, pending, PG_SYNTHESIS_DONE));
		const struct pg_evidence *foreign_context = pg_prove_empty_context(&foreign);
		const struct pg_evidence *foreign_value = pg_prove_type_value(&foreign, pg_prove_universe(&foreign, foreign_context, 0));
		assert(!pg_prove_classifier(&typing, context, foreign_value));
		assert(!pg_prove_classifier(&typing, foreign_context, value));
		struct pg_typed_query *outside = pg_classifier_request(&foreign, foreign_context, foreign_value);
		uint64_t steps = synthesis.steps;
		assert(pg_synthesis_advance_pending(&synthesis, &outside->pending, 1) == PG_SYNTHESIS_ERROR);
		assert(synthesis.steps == steps && !pg_typed_query_steps(outside));
		pg_synthesis_destroy(&synthesis);
		pg_typing_destroy(&typing);
		assert(!pg_typing_init(&typing, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_synthesis_input_owned(&synthesis, (struct pg_synthesis_input){.pending = pending}));
		assert(pg_synthesis_advance_pending(&synthesis, pending, 0) == PG_SYNTHESIS_ERROR && !synthesis.steps);
		struct pg_effect_inference effects;
		assert(!pg_effect_inference_init(&effects, &storage));
		assert(pg_synthesis_export_rules(&synthesis, 1, &(struct pg_synthesis_input){.pending = pending},
			&storage, &effects, 1, NULL, inspect_root_keys) == -1);
		assert(!synthesis.steps);
		pg_effect_inference_destroy(&effects);
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
		pg_typing_destroy(&foreign); pg_typing_destroy(&typing);
		pg_graph_destroy(&storage); pg_graph_destroy(&graph);
	}
}

static void direct_inductive_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis source, first, second;
	struct pg_typing foreign;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_typing_init(&foreign, typing->graph));
	assert(!pg_synthesis_init(&source, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&first, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&second, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *type = complete(&source,
		request(&source, pg_synthesis_root(&source), "D:=@{nil:*; cons:*->*;};"), PG_SYNTHESIS_DONE);
	struct pg_typed_query *query = pg_inductive_request(typing, type);
	assert(query && !pg_typed_query_steps(query));
	struct pg_synthesis_input input = checked_input(type);
	struct pg_pending *left = pg_synthesis_inductive_instance(&first, input);
	struct pg_pending *right = pg_synthesis_inductive_instance(&second, input);
	assert(left && right && left != right && first.jobs.count == 1 && second.jobs.count == 1);
	struct pg_inductive_instance result = {0};
	assert(!pg_synthesis_inductive_instance_result(left, &result) && !result.formation);
	pg_synthesis_advance(&first, 0);
	assert(!first.steps && !pg_typed_query_steps(query) && !pg_pending_result(left));
	while (!pg_pending_query(left)) {
		pg_synthesis_advance_pending(&first, left, 1);
		assert(!pg_pending_result(left) && first.steps < 1000);
	}
	assert(pg_pending_job(left)->status == PG_SYNTHESIS_DONE && !pg_pending_job(left)->result);
	assert(pg_synthesis_pending_status(left) == PG_SYNTHESIS_PENDING && !pg_typed_query_steps(query));
	uint64_t before = first.steps;
	assert(pg_synthesis_advance_pending(&first, left, 0) == PG_SYNTHESIS_PENDING && first.steps == before);
	while (pg_synthesis_pending_status(left) == PG_SYNTHESIS_PENDING || pg_synthesis_pending_status(right) == PG_SYNTHESIS_PENDING) {
		struct pg_synthesis *next = (first.steps + second.steps) % 2 ? &first : &second;
		if (pg_synthesis_pending_status(left) != PG_SYNTHESIS_PENDING) next = &second;
		if (pg_synthesis_pending_status(right) != PG_SYNTHESIS_PENDING) next = &first;
		uint64_t steps = pg_typed_query_steps(query);
		pg_synthesis_advance_pending(next, next == &first ? left : right, 1);
		assert(pg_typed_query_steps(query) <= steps + 1 && first.steps + second.steps < 1000);
	}
	assert(pg_synthesis_inductive_instance_result(left, &result));
	const struct pg_inductive_instance *shared = pg_inductive_query_result(query);
	assert(shared && shared->schema == result.schema && shared->formation == result.formation);
	assert(pg_pending_result(left) == pg_typed_query_result(query) && pg_pending_result(left) == pg_pending_result(right));
	assert(!pg_pending_job(left)->result && !pg_pending_job(right)->result);
	assert(first.jobs.count == 1 && second.jobs.count == 1);
	uint64_t steps = pg_typed_query_steps(query);
	size_t proofs = typing->proofs.count, queries = typing->typed_queries.count;
	assert(left == pg_synthesis_inductive_instance(&first, input));
	assert(query == pg_inductive_request(typing, type));
	pg_synthesis_advance(&first, 100);
	assert(pg_typed_query_steps(query) == steps && typing->proofs.count == proofs && typing->typed_queries.count == queries);
	assert(!pg_synthesis_inductive_instance(&first, (struct pg_synthesis_input){0}));
	assert(!pg_synthesis_inductive_instance(&first, (struct pg_synthesis_input){.pending = right}));
	assert(!pg_synthesis_inductive_instance(&first, (struct pg_synthesis_input){.checked = type, .pending = left}));
	assert(!pg_synthesis_inductive_instance(&first, checked_input(pg_prove_empty_context(&foreign))));
	assert(first.jobs.count == 1);
	pg_synthesis_destroy(&first);
	assert(pg_synthesis_inductive_instance_result(right, &result) && result.parameters == shared->parameters);
	pg_synthesis_destroy(&second);
	pg_synthesis_destroy(&source);
	pg_whnf_work_destroy(&work);
	pg_typing_destroy(&foreign);
}

static void direct_application_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	struct pg_typing foreign;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_typing_init(&foreign, typing->graph));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *functions[2], *arguments[2], *contexts[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *domain = pg_prove_universe(typing, empty, i + 1);
		contexts[i] = pg_prove_context_extension(typing, empty, binder, domain);
		const struct pg_evidence *body = pg_prove_return(typing,
			pg_prove_variable(typing, contexts[i], binder));
		functions[i] = pg_prove_lambda(typing, pg_prove_pi(typing, contexts[i],
			pg_prove_classifier(typing, contexts[i], body)), body);
		arguments[i] = pg_prove_type_value(typing, pg_prove_universe(typing, empty, i));
		assert(functions[i] && arguments[i]);
	}
	assert(pg_evidence_subject(functions[0])->core == pg_evidence_subject(functions[1])->core);
	assert(pg_evidence_subject(functions[0]) != pg_evidence_subject(functions[1]));
	struct pg_synthesis_input context = checked_input(empty);
	struct pg_synthesis_input function = checked_input(functions[0]), argument = checked_input(arguments[0]);
	struct pg_synthesis_job *call = pg_synthesis_application(&synthesis, context, function, argument);
	assert(call && !pg_synthesis_result(call));
	size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
	size_t terms = typing->graph->terms.count, occurrences = typing->occurrences.count;
	assert(call == pg_synthesis_application(&synthesis, context, function, argument));
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && synthesis.jobs.count == jobs && typing->proofs.count == proofs);
	assert(typing->graph->terms.count == terms && typing->occurrences.count == occurrences);
	const struct pg_evidence *result = complete(&synthesis, call, PG_SYNTHESIS_DONE);
	same_judgement(result, pg_prove_application(typing, functions[0], arguments[0]));
	struct pg_synthesis_job *larger = pg_synthesis_application(&synthesis, context,
		checked_input(functions[1]), checked_input(arguments[1]));
	assert(larger && larger != call);
	same_judgement(complete(&synthesis, larger, PG_SYNTHESIS_DONE),
		pg_prove_application(typing, functions[1], arguments[1]));
	complete(&synthesis, pg_synthesis_application(&synthesis, context, function,
		checked_input(arguments[1])), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, context, argument, argument), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, context,
		checked_input(pg_prove_thunk(typing, functions[0])), argument), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, context, function,
		checked_input(pg_prove_return(typing, arguments[0]))), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_application(&synthesis, checked_input(contexts[0]),
		function, argument), PG_SYNTHESIS_REJECTED);

	struct pg_synthesis_job *producer = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){context, function});
	struct pg_synthesis_job *input = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){context, argument});
	struct pg_synthesis_job *pending = pg_synthesis_application(&synthesis, context,
		pending_input(producer), pending_input(input));
	assert(pending && pending != call);
	assert(complete(&synthesis, pending, PG_SYNTHESIS_DONE) == result);
	assert(pending == pg_synthesis_application(&synthesis, context, pending_input(producer), pending_input(input)));
	jobs = synthesis.jobs.count;
	uint64_t steps = synthesis.steps;
	assert(call == pg_synthesis_application(&synthesis, context, function, argument));
	assert(jobs == synthesis.jobs.count && steps == synthesis.steps);
	struct pg_synthesis_input invalid[] = {
		{0}, {functions[0], pg_synthesis_pending(producer)},
		pending_input(pg_synthesis_plain_rule_inputs(&other, PG_CONTEXT_EMPTY, NULL, 0, NULL)),
		checked_input(pg_prove_empty_context(&foreign))
	};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
		assert(!pg_synthesis_application(&synthesis, context, invalid[i], argument));
		assert(!pg_synthesis_application(&synthesis, context, function, invalid[i]));
	}
	assert(jobs == synthesis.jobs.count);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	pg_typing_destroy(&foreign);
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_evidence *boolean = complete(&synthesis,
		request(&synthesis, root, "B:=@{t:*; f:*;};"), PG_SYNTHESIS_DONE);
	const struct pg_source_scope *named = pg_synthesis_name(&synthesis, root,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "B", .length = 1}, checked_input(boolean));
	struct pg_synthesis_job *match = request(&synthesis, named,
		"main:=B.t @t=>B.t @f=>B.f;");
	result = complete(&synthesis, match, PG_SYNTHESIS_DONE);
	assert(result);
	steps = synthesis.steps;
	jobs = synthesis.jobs.count;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == steps && synthesis.jobs.count == jobs);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void direct_context_consumers(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, foreign;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *x = pg_binder(typing->graph), *result = pg_binder(typing->graph);
	const struct pg_object *payload = pg_binder(typing->graph), *resume = pg_binder(typing->graph);
	const struct pg_object *response = pg_binder(typing->graph);
	const struct pg_evidence *domain = pg_prove_universe(typing, empty, 1);
	const struct pg_evidence *inner = pg_prove_context_extension(typing, empty, x, domain);
	struct pg_synthesis_input c = checked_input(empty), v = checked_input(pg_prove_variable(typing, inner, x));
	struct pg_synthesis_job *variable = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){checked_input(inner), v});
	struct pg_synthesis_job *function = pg_synthesis_lambda_body(&synthesis, checked_input(inner), (struct pg_synthesis_input){.pending = pg_synthesis_pending(variable)});
	struct pg_synthesis_job *argument = pg_synthesis_plain_rule_inputs(&synthesis, PG_VALUE_FROM_TYPE, NULL, 1,
		&(struct pg_synthesis_input){.checked = pg_prove_universe(typing, empty, 0)});
	struct pg_synthesis_job *returned = pg_pending_job(pg_synthesis_body(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(argument)}, c).pending);
	struct pg_synthesis_job *type = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
		(struct pg_synthesis_input[]){c, checked_input(domain)});
	struct pg_synthesis_job *call = pg_synthesis_application(&synthesis, c, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(argument)});
	struct pg_synthesis_job *sequence = pg_synthesis_sequence(&synthesis, c, (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)});
	struct pg_synthesis_job *extended = pg_synthesis_result_context(&synthesis, c, (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, result);
	struct pg_pending *carrier = pg_synthesis_constant_result(&synthesis, c, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 1);
	struct pg_synthesis_job *clause = pg_synthesis_handler_context(&synthesis, c, (struct pg_synthesis_input){.pending = carrier}, pending_input(type), pending_input(type), payload, resume, response);
	struct pg_synthesis_job *requests[] = {call, sequence, extended, pg_pending_job(carrier), clause};
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps);
	for (size_t i = 0; i < 5; ++i) assert(requests[i] && !pg_synthesis_result(requests[i]));
	for (size_t i = 0; i < 5; ++i) complete(&synthesis, requests[i], PG_SYNTHESIS_DONE);
	same_judgement(normalize(&synthesis, empty, pg_synthesis_result(call)),
		normalize(&synthesis, empty, pg_synthesis_result(sequence)));
	struct pg_synthesis_input ready = checked_input(pg_synthesis_result(returned));
	struct pg_synthesis_input callable = checked_input(pg_synthesis_result(function));
	struct pg_synthesis_input output_type = checked_input(pg_pending_result(carrier));
	struct pg_synthesis_job *known_sequence = pg_synthesis_sequence(&synthesis, c, ready, callable);
	struct pg_synthesis_input normalized_ready = pg_synthesis_normalize_classifier(&synthesis, c, ready);
	struct pg_synthesis_job *known_fold = pg_synthesis_plain_rule_inputs(&synthesis,
		PG_FOLD_ELIM, NULL, 2, (struct pg_synthesis_input[]){normalized_ready, callable});
	assert(known_fold);
	assert(pg_synthesis_rule_input(&synthesis, known_fold, 0).checked == normalized_ready.checked);
	assert(pg_synthesis_rule_input(&synthesis, known_fold, 0).pending == normalized_ready.pending);
	struct pg_synthesis_job *known_context = pg_synthesis_result_context(&synthesis, c, ready, result);
	struct pg_pending *known_result = pg_synthesis_constant_result(&synthesis, c, callable, 1);
	struct pg_synthesis_job *known_clause = pg_synthesis_handler_context(&synthesis, c, output_type,
		checked_input(domain), checked_input(domain), payload, resume, response);
	size_t direct_steps = synthesis.steps, direct_jobs = synthesis.jobs.count;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == direct_steps && synthesis.jobs.count == direct_jobs);
	assert(!pg_synthesis_result(known_sequence) && !pg_synthesis_result(known_context));
	assert(!pg_pending_result(known_result) && !pg_synthesis_result(known_clause));
	assert(pg_synthesis_work_dependency(known_sequence, 2).checked == ready.checked);
	assert(pg_synthesis_work_dependency(known_sequence, 4).checked == callable.checked);
	same_judgement(complete(&synthesis, known_sequence, PG_SYNTHESIS_DONE), pg_synthesis_result(sequence));
	assert(complete(&synthesis, known_fold, PG_SYNTHESIS_DONE) == pg_synthesis_result(known_sequence));
	assert(pg_synthesis_rule_input(&synthesis, known_fold, 0).pending == normalized_ready.pending);
	const struct pg_evidence *known_scope = complete(&synthesis, known_context, PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(known_scope) == PG_JUDGEMENT_CONTEXT);
	assert(pg_evidence_context(known_scope) == pg_evidence_context(pg_synthesis_result(extended)));
	same_judgement(complete_pending(&synthesis, known_result, PG_SYNTHESIS_DONE), output_type.checked);
	known_scope = complete(&synthesis, known_clause, PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(known_scope) == PG_JUDGEMENT_CONTEXT);
	assert(pg_evidence_context(known_scope) == pg_evidence_context(pg_synthesis_result(clause)));
	assert(known_sequence == pg_synthesis_sequence(&synthesis, c, ready, callable));
	assert(known_context == pg_synthesis_result_context(&synthesis, c, ready, result));
	assert(known_result == pg_synthesis_constant_result(&synthesis, c, callable, 1));
	assert(known_clause == pg_synthesis_handler_context(&synthesis, c, output_type,
		checked_input(domain), checked_input(domain), payload, resume, response));

	struct pg_synthesis_job *checked_clause = pg_synthesis_handler_context(&synthesis, c, (struct pg_synthesis_input){.pending = carrier},
		checked_input(domain), checked_input(domain), payload, resume, response);
	assert(checked_clause);
	const struct pg_evidence *checked_context = complete(&synthesis, checked_clause, PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(checked_context) == PG_JUDGEMENT_CONTEXT);
	assert(pg_evidence_context(checked_context) == pg_evidence_context(pg_synthesis_result(clause)));
	size_t jobs = synthesis.jobs.count;
	struct pg_synthesis_job *other = pg_synthesis_plain_rule_inputs(&foreign, PG_CONTEXT_EMPTY, NULL, 0, NULL);
	struct pg_synthesis_input invalid[] = {{0}, {empty, pg_synthesis_pending(function)}, {.pending = pg_synthesis_pending(other)}};
	for (size_t i = 0; i < 3; ++i) {
		assert(!pg_synthesis_sequence(&synthesis, c, invalid[i], callable));
		assert(!pg_synthesis_sequence(&synthesis, c, ready, invalid[i]));
		assert(!pg_synthesis_result_context(&synthesis, c, invalid[i], result));
		assert(!pg_synthesis_constant_result(&synthesis, c, invalid[i], 1));
		assert(!pg_synthesis_handler_context(&synthesis, c, invalid[i],
			checked_input(domain), checked_input(domain), payload, resume, response));
		assert(!pg_synthesis_application(&synthesis, invalid[i], (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(argument)}));
		assert(!pg_synthesis_sequence(&synthesis, invalid[i], (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}));
		assert(!pg_synthesis_result_context(&synthesis, invalid[i], (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, result));
		assert(!pg_synthesis_constant_result(&synthesis, invalid[i], (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}, 1));
		assert(!pg_synthesis_handler_context(&synthesis, invalid[i], (struct pg_synthesis_input){.pending = carrier}, pending_input(type), pending_input(type), payload, resume, response));
		assert(!pg_synthesis_handler_context(&synthesis, c, (struct pg_synthesis_input){.pending = carrier}, invalid[i], checked_input(domain), payload, resume, response));
		assert(!pg_synthesis_handler_context(&synthesis, c, (struct pg_synthesis_input){.pending = carrier}, checked_input(domain), invalid[i], payload, resume, response));
	}
	assert(synthesis.jobs.count == jobs);
	struct pg_synthesis_input pending = pending_input(pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL));
	struct pg_synthesis_job *open = pg_synthesis_sequence(&synthesis, pending, (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)});
	assert(open && open != sequence);
	same_judgement(complete(&synthesis, open, PG_SYNTHESIS_DONE), pg_synthesis_result(sequence));
	assert(open == pg_synthesis_sequence(&synthesis, pending, (struct pg_synthesis_input){.pending = pg_synthesis_pending(returned)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(function)}));
	assert(pg_synthesis_work_dependency(open, 0).pending == pending.pending);
	struct pg_derivation_input return_input = {.rule = PG_RETURN_INTRO, .count = 1,
		.parameters.totality = PG_TOTALITY_TOTAL};
	struct pg_synthesis_input delayed = pending_input(pg_synthesis_rule_inputs(&synthesis,
		&return_input, &(struct pg_synthesis_input){.checked = pg_synthesis_result(argument)}, NULL, NULL));
	struct pg_synthesis_job *waiting = pg_synthesis_sequence(&synthesis, c, delayed, callable);
	assert(waiting && waiting != known_sequence);
	assert(pg_synthesis_work_dependency(waiting, 2).pending == delayed.pending);
	same_judgement(complete(&synthesis, waiting, PG_SYNTHESIS_DONE), pg_synthesis_result(sequence));
	assert(waiting == pg_synthesis_sequence(&synthesis, c, delayed, callable));
	assert(pg_synthesis_work_dependency(waiting, 2).pending == delayed.pending);
	pg_synthesis_destroy(&foreign);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void direct_rule_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, imported;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&imported, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	struct pg_synthesis_input context = {.checked = empty};
	size_t jobs = synthesis.jobs.count, terms = typing->graph->terms.count, proofs = typing->proofs.count;
	struct pg_synthesis_job *type = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &context);
	assert(type && synthesis.jobs.count == jobs + 1 && !synthesis.steps);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	struct pg_synthesis_input premise = pg_synthesis_rule_input(&synthesis, type, 0);
	assert(premise.checked == empty && !premise.pending);
	assert(pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, &context) == type);
	assert(synthesis.jobs.count == jobs + 1);
	struct pg_synthesis_job *foreign = pg_synthesis_plain_rule_inputs(&imported, PG_CONTEXT_EMPTY, NULL, 0, NULL);
	assert(!pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1,
		&(struct pg_synthesis_input){.pending = pg_synthesis_pending(foreign)}));
	assert(!pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1,
		&(struct pg_synthesis_input){0}));
	assert(!pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1, NULL));
	struct pg_derivation_input oversized = {.rule = PG_UNIVERSE_FORM, .count = SIZE_MAX};
	assert(!pg_synthesis_rule_inputs(&synthesis, &oversized, &context, NULL, NULL));
	assert(synthesis.jobs.count == jobs + 1 && !synthesis.steps);
	struct pg_synthesis_job *value = pg_synthesis_plain_rule_inputs(&synthesis, PG_VALUE_FROM_TYPE, NULL, 1,
		&(struct pg_synthesis_input){.pending = pg_synthesis_pending(type)});
	struct pg_synthesis_input inputs[] = {context, {.pending = pg_synthesis_pending(value)}};
	struct pg_synthesis_job *projected = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, inputs);
	assert(projected && pg_synthesis_rule_input(&synthesis, projected, 1).pending == pg_synthesis_pending(value));
	/* The canonical request copies its key once; it never retains this array. */
	inputs[0] = (struct pg_synthesis_input){empty, pg_synthesis_pending(foreign)};
	jobs = synthesis.jobs.count;
	assert(!pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, inputs));
	assert(synthesis.jobs.count == jobs && !synthesis.steps);
	assert(pg_synthesis_rule_input(&synthesis, projected, 0).checked == empty);
	inputs[0] = context;
	assert(pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, inputs) == projected);
	assert(pg_synthesis_rule_resume(&synthesis, projected, 2));
	struct pg_graph storage = {0};
	struct pg_effect_inference effects;
	assert(!pg_effect_inference_init(&effects, &storage));
	jobs = synthesis.jobs.count;
	const void *export_keys[] = {pg_synthesis_pending(projected), NULL};
	assert(!pg_synthesis_export_rules(&synthesis, 1, (struct pg_synthesis_input[]){
		{.pending = pg_synthesis_pending(projected)}
		}, &storage, &effects, 1, export_keys, inspect_root_keys));
	assert(synthesis.jobs.count == jobs && !synthesis.steps && typing->proofs.count == proofs);
	struct pg_synthesis_job *restored[3];
	const struct pg_derivation_input *raw_context = stored_rule(&storage, PG_CONTEXT_EMPTY, 0, NULL);
	const struct pg_derivation_input *raw_type = stored_rule(&storage, PG_UNIVERSE_FORM, 1, &raw_context);
	const struct pg_derivation_input *raw_value = stored_rule(&storage, PG_VALUE_FROM_TYPE, 1, &raw_type);
	const struct pg_derivation_input *raw_projected = stored_rule(&storage, PG_CONTEXT_PROJECTION, 2,
		(const struct pg_derivation_input *[]){raw_context, raw_value});
	const struct pg_derivation_input *roots[] = {raw_projected, raw_projected, raw_context};
	assert(!pg_synthesis_import_rules(&imported, 3, roots, NULL, restored));
	assert(restored[0] == restored[1]);
	assert(pg_synthesis_rule_input(&imported, restored[0], 0).pending == pg_synthesis_pending(restored[2]));
	size_t imported_jobs = imported.jobs.count;
	struct pg_synthesis_job *again[3];
	assert(!pg_synthesis_import_rules(&imported, 3, roots, NULL, again));
	assert(imported.jobs.count == imported_jobs && again[0] == restored[0]);
	const struct pg_derivation_input *missing_child = NULL;
	struct pg_derivation_input *malformed = stored_rule(&storage, PG_UNIVERSE_FORM, 1, &missing_child);
	assert(pg_synthesis_import_rules(&imported, 1, (const struct pg_derivation_input *[]){malformed}, NULL, again));
	assert(again[0] == restored[0]);
	malformed->premises[0] = malformed;
	assert(pg_synthesis_import_rules(&imported, 1, (const struct pg_derivation_input *[]){malformed}, NULL, again));
	assert(again[0] == restored[0]);
	assert(!pg_synthesis_import_rules(&imported, 0, NULL, NULL, NULL));
	assert(imported.jobs.count == imported_jobs && !imported.steps);
	pg_synthesis_advance(&imported, 0);
	assert(!imported.steps && !pg_synthesis_result(restored[0]));
	const struct pg_evidence *result = complete(&synthesis, projected, PG_SYNTHESIS_DONE);
	same_judgement(complete(&imported, restored[0], PG_SYNTHESIS_DONE), result);
	assert(pg_synthesis_rule_input(&synthesis, projected, 1).pending == pg_synthesis_pending(value));
	assert(pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, inputs) == projected);
	assert(!pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM, NULL, 1,
		&(struct pg_synthesis_input){empty, pg_synthesis_pending(type)}));
	struct pg_synthesis_input known = {.checked = result};
	jobs = synthesis.jobs.count;
	proofs = typing->proofs.count;
	terms = typing->graph->terms.count;
	uint64_t steps = synthesis.steps;
	struct pg_synthesis_structure shape = pg_synthesis_term_structure_input(&synthesis, known);
	assert(shape.term == pg_evidence_subject(result)->core && !shape.pending);
	assert(structure_same(pg_synthesis_term_structure_input(&synthesis, known), shape));
	struct pg_synthesis_input invalid[] = {{0}, {.pending = pg_synthesis_pending(foreign)},
		{.checked = result, .pending = pg_synthesis_pending(projected)}};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
		assert(!pg_synthesis_structure_valid(pg_synthesis_term_structure_input(&synthesis, invalid[i])));
		assert(!pg_synthesis_structure_valid(pg_synthesis_type_structure_input(&synthesis, invalid[i])));
		assert(!pg_synthesis_structure_valid(pg_synthesis_classifier_structure_input(&synthesis, invalid[i])));
	}
	pg_synthesis_advance(&synthesis, 0);
	complete_structure(&synthesis, shape, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_type_structure_result(shape) == pg_evidence_subject(result)->core);
	assert(synthesis.jobs.count == jobs && synthesis.steps == steps);
	assert(typing->proofs.count == proofs && typing->graph->terms.count == terms);
	while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
	const struct pg_object *binder = pg_binder(typing->graph);
	struct pg_synthesis_input ready[] = {context, checked_input(pg_synthesis_result(type))};
	struct pg_synthesis_job *extension = pg_synthesis_plain_rule_inputs(&synthesis,
		PG_CONTEXT_EXTEND, binder, 2, ready);
	steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == steps && !pg_synthesis_result(extension));
	pg_synthesis_advance(&synthesis, 1);
	assert(synthesis.steps == steps + 1 && !synthesis.ready);
	assert(pg_synthesis_result(extension) == pg_prove_context_extension(typing,
		empty, binder, pg_synthesis_result(type)));
	struct pg_synthesis_input wrong[] = {ready[1], ready[0]};
	struct pg_synthesis_job *invalid_rule = pg_synthesis_plain_rule_inputs(&synthesis,
		PG_CONTEXT_EXTEND, binder, 2, wrong);
	pg_synthesis_advance(&synthesis, 1);
	assert(synthesis.steps == steps + 2 && !synthesis.ready);
	assert(pg_synthesis_status(invalid_rule) == PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&imported);
	pg_effect_inference_destroy(&effects);
	pg_graph_destroy(&storage);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

struct borrowed_export {
	const struct pg_evidence *type, *empty;
	struct pg_pending *pending;
	struct pg_pending *raw;
	size_t count;
	int seen, fail;
};

static int inspect_export(void *owner, const struct pg_derivation_view *view)
{
	struct borrowed_export *expected = owner;
	assert(view->count == expected->count);
	const void *keys[] = {expected->type, expected->pending, expected->raw, expected->type};
	for (size_t i = 0; i < view->count; ++i) {
		const void *key = view->root(view->owner, i), *child;
		assert(key == keys[i]);
		struct pg_derivation_input header;
		assert(!view->header(view->owner, key, &header));
		assert(header.rule == PG_UNIVERSE_FORM && header.count == 1);
		assert(view->child(view->owner, key, 0, &child) == 1);
		assert(child == (i == 2 ? (const void *)pg_synthesis_work_dependency(pg_pending_job(expected->raw), 3).pending : expected->empty));
		assert(view->child(view->owner, key, 1, &child) == 0);
	}
	++expected->seen;
	return expected->fail ? -1 : 0;
}

static void direct_export_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, other;
	struct pg_graph storage, foreign_graph;
	struct pg_typing foreign;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_graph_init(&storage) && !pg_graph_init(&foreign_graph));
	assert(!pg_typing_init(&foreign, &foreign_graph));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *type = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *outside = pg_prove_empty_context(&foreign);
	struct pg_synthesis_job *pending = pg_synthesis_plain_rule_inputs(&synthesis,
		PG_UNIVERSE_FORM, NULL, 1, &(struct pg_synthesis_input){.checked = empty});
	struct pg_synthesis_job *wrong_owner = pg_synthesis_plain_rule_inputs(&other,
		PG_UNIVERSE_FORM, NULL, 1, &(struct pg_synthesis_input){.checked = empty});
	assert(pending && wrong_owner);
	const struct pg_derivation_input *raw_empty = stored_rule(typing->graph, PG_CONTEXT_EMPTY, 0, NULL);
	const struct pg_derivation_input *raw_type = stored_rule(typing->graph, PG_UNIVERSE_FORM, 1, &raw_empty);
	struct pg_synthesis_job *raw = pg_synthesis_derivation(&synthesis, raw_type);
	assert(raw);
	struct pg_synthesis_input roots[] = {checked_input(type), pending_input(pending), pending_input(raw), checked_input(type)};
	struct pg_synthesis_input bad[] = {{0}, {type, pg_synthesis_pending(pending)}, checked_input(outside), pending_input(wrong_owner)};
	size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count, terms = typing->graph->terms.count;
	struct pg_dag selected = {0}, checked = {0};
	assert(!pg_dag_init(&selected, NULL, NULL) && !pg_dag_init(&checked, NULL, NULL));
	assert(!pg_dag_add(&selected, type) && !pg_dag_add(&checked, type));
	assert(!pg_dag_add(&selected, pg_synthesis_pending(pending)));
	assert(!pg_dag_add(&selected, pg_synthesis_pending(raw)) && !pg_dag_add(&selected, type));
	struct borrowed_export expected = {type, empty, pg_synthesis_pending(pending), pg_synthesis_pending(raw), 3, 0, 0};
	for (size_t i = 0; i < 2; ++i) {
		struct pg_effect_inference effects;
		assert(!pg_effect_inference_init(&effects, &storage));
		expected.fail = (int)i;
		int status = pg_synthesis_export_rule_closure(&synthesis, &selected, &checked,
			&storage, &effects, 1, NULL, &expected, inspect_export);
		assert(status == (i ? -1 : 0) && effects.failed == (int)i);
		assert(!storage.blocks);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && !pg_synthesis_result(pending) && !pg_synthesis_result(raw));
		pg_effect_inference_destroy(&effects);
	}
	assert(expected.seen == 2);
	pg_dag_destroy(&selected); pg_dag_destroy(&checked);
	expected.count = 4; expected.fail = 0;
	for (size_t i = 0; i < 2; ++i) {
		struct pg_effect_inference effects;
		assert(!pg_effect_inference_init(&effects, &storage));
		assert(!pg_synthesis_export_rules(&synthesis, 4, roots, &storage, &effects, 1, &expected, inspect_export));
		assert(!storage.blocks);
		assert(!pg_synthesis_result(pending) && !synthesis.steps);
		pg_effect_inference_destroy(&effects);
	}
	assert(expected.seen == 4);
	struct pg_effect_inference empty_effects;
	const void *no_keys[] = {NULL};
	assert(!pg_effect_inference_init(&empty_effects, &storage));
	assert(!pg_synthesis_export_rules(&synthesis, 0, NULL, &storage, &empty_effects, 1, no_keys, inspect_root_keys));
	assert(!storage.blocks);
	pg_effect_inference_destroy(&empty_effects);
	assert(!pg_effect_inference_init(&empty_effects, &storage));
	assert(pg_synthesis_export_rules(&synthesis, 0, NULL, &storage, &empty_effects, 1, NULL, NULL) == -1);
	assert(empty_effects.failed);
	pg_effect_inference_destroy(&empty_effects);
	for (size_t i = 0; i < 6; ++i) {
		struct pg_effect_inference effects;
		assert(!pg_effect_inference_init(&effects, &storage));
		const struct pg_synthesis_input *input = i < 4 ? &bad[i] : i == 4 ? NULL : roots;
		size_t count = i == 5 ? SIZE_MAX / sizeof(*roots) + 1 : 1;
		assert(pg_synthesis_export_rules(&synthesis, count, input, &storage, &effects, 1, NULL, inspect_root_keys) == -1);
		assert(effects.failed && !synthesis.steps);
		pg_effect_inference_destroy(&effects);
	}
	assert(jobs == synthesis.jobs.count && proofs == typing->proofs.count && terms == typing->graph->terms.count);
	while (pg_synthesis_status(raw) == PG_SYNTHESIS_PENDING || pg_synthesis_status(pending) == PG_SYNTHESIS_PENDING) {
		assert(synthesis.steps < 1000);
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(pg_synthesis_result(raw) == type && pg_synthesis_result(pending) == type);
	const struct pg_effect_row *row = pg_effect_row(typing->graph, 0, NULL);
	struct pg_effect_inference workers[2];
	struct pg_effect_equation *equations[2];
	struct pg_derivation_input header = {.rule = PG_RETURN_TYPE_FORM, .count = 1};
	struct pg_synthesis_job *carriers[2];
	for (size_t i = 0; i < 2; ++i) {
		assert(!pg_effect_inference_init(&workers[i], typing->graph));
		equations[i] = i ? pg_effect_equation_at(&workers[i], pg_effect_equation_parameter(&workers[0], equations[0]), row)
			: pg_effect_equation(&workers[i], row);
		carriers[i] = pg_synthesis_rule_inputs(&synthesis, &header, &(struct pg_synthesis_input){.checked = type}, &workers[i], equations[i]);
		assert(carriers[i]);
		pg_effect_inference_seal(&workers[i]);
	}
	while (pg_synthesis_status(carriers[0]) == PG_SYNTHESIS_PENDING || pg_synthesis_status(carriers[1]) == PG_SYNTHESIS_PENDING) {
		assert(synthesis.steps < 1000);
		pg_synthesis_advance(&synthesis, 1);
	}
	const struct pg_evidence *carrier = pg_synthesis_result(carriers[0]);
	assert(carrier && pg_synthesis_result(carriers[1]) == carrier);
	struct pg_synthesis_input completed[] = {pending_input(raw), pending_input(carriers[0]), checked_input(type),
		pending_input(carriers[1]), pending_input(pending), checked_input(carrier)};
	const void *keys[] = {type, carrier, type, carrier, type, carrier, NULL};
	jobs = synthesis.jobs.count; proofs = typing->proofs.count; terms = typing->graph->terms.count;
	uint64_t steps = synthesis.steps;
	for (unsigned i = 0; i < 2; ++i) {
		struct pg_effect_inference effects;
		assert(!pg_effect_inference_init(&effects, &storage));
		assert(!pg_synthesis_export_rules(&synthesis, 6, completed, &storage, &effects, 1, keys, inspect_root_keys));
		assert(!effects.row_sources.count && !storage.blocks);
		pg_effect_inference_destroy(&effects);
	}
	assert(steps == synthesis.steps && jobs == synthesis.jobs.count && proofs == typing->proofs.count && terms == typing->graph->terms.count);
	for (size_t i = 0; i < 2; ++i) pg_effect_inference_destroy(&workers[i]);
	pg_typing_destroy(&foreign); pg_graph_destroy(&foreign_graph);
	pg_graph_destroy(&storage);
	pg_synthesis_destroy(&other); pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void receipt_producer_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	job->result = job->inputs[0];
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
}

/* Test-only discovery boundary: the real output owner is already allocated. */
static void output_discovery_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
}

static struct pg_synthesis_input discovered_output(const struct pg_synthesis_job *job)
{
	size_t *reads = (void *)pg_synthesis_work_input(job, 2);
	if (reads) ++*reads;
	return pg_synthesis_work_dependency(job, 0);
}

static int output_query_step(struct pg_typed_query *query)
{
	query->result = query->inputs[0];
	return 1;
}

static void hold_receipt(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	(void)synthesis;
	(void)job;
}

static void borrowed_outputs(struct pg_typing *typing)
{
	static const struct pg_synthesis_work_class discovery = {
		.pending = PG_PENDING_SYNTHESIS, .advance = output_discovery_step,
		.output = discovered_output};
	static const struct pg_typed_query_class failure = {
		.advance = failing_query_step};
	static const struct pg_typed_query_class success = {
		.input_count = 1, .advance = output_query_step};
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const void *query_inputs[] = {pg_prove_universe(typing, context, 77)};
	struct pg_typed_query *queries[] = {
		pg_typed_query_request(typing, &success, 0, query_inputs, NULL),
		pg_typed_query_request(typing, &failure, 0, NULL, NULL)};
	for (size_t i = 0; i < 2; ++i) {
		assert(queries[i] && !queries[i]->status);
		const void *inputs[] = {NULL, &queries[i]->pending};
		struct pg_synthesis_job *inner = pg_synthesis_work_request(&synthesis, &discovery, 2, inputs);
		const void *outer_inputs[] = {NULL, pg_synthesis_pending(inner)};
		struct pg_synthesis_job *outer = pg_synthesis_work_request(&synthesis, &discovery, 2, outer_inputs);
		assert(inner && outer && !forwarded_output(inner).pending);
		uint64_t before = synthesis.steps, query_steps = pg_typed_query_steps(queries[i]);
		pg_synthesis_advance_pending(&synthesis, pg_synthesis_pending(outer), 0);
		assert(before == synthesis.steps && query_steps == pg_typed_query_steps(queries[i]));
		pg_synthesis_advance(&synthesis, 2);
		assert(inner->status == PG_SYNTHESIS_DONE && outer->status == PG_SYNTHESIS_DONE);
		assert(!inner->result && !outer->result && !queries[i]->status);
		assert(pg_synthesis_status(outer) == PG_SYNTHESIS_PENDING);
		assert(pg_pending_query(pg_synthesis_pending(outer)) == queries[i]);
		assert(!pg_synthesis_result(outer) && query_steps == pg_typed_query_steps(queries[i]));
		struct pg_synthesis_structure structure[] = {
			pg_synthesis_term_structure(&synthesis, outer),
			pg_synthesis_type_structure(&synthesis, outer),
			pg_synthesis_classifier_structure(&synthesis, outer)};
		for (size_t k = 0; k < 3; ++k) {
			assert(pg_synthesis_structure_valid(structure[k]));
			complete_structure(&synthesis, structure[k], i ? PG_SYNTHESIS_UNSUPPORTED : PG_SYNTHESIS_DONE);
			if (!i) assert(pg_synthesis_type_structure_result(structure[k]) ==
				(k == 2 ? pg_evidence_classifier(query_inputs[0]) : pg_evidence_subject(query_inputs[0])->core));
		}
		struct pg_synthesis_job *consumer = pg_synthesis_plain_rule_inputs(&synthesis,
			PG_VALUE_FROM_TYPE, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(outer)});
		assert(consumer);
		complete(&synthesis, consumer, i ? PG_SYNTHESIS_UNSUPPORTED : PG_SYNTHESIS_DONE);
		assert(pg_synthesis_status(outer) == (i ? PG_SYNTHESIS_UNSUPPORTED : PG_SYNTHESIS_DONE));
		assert(pg_synthesis_result(outer) == pg_typed_query_result(queries[i]));
		assert(!inner->result && !outer->result);
		before = synthesis.steps;
		pg_synthesis_advance_pending(&synthesis, pg_synthesis_pending(outer), 100);
		assert(before == synthesis.steps);
	}
	static const struct pg_synthesis_work_class producer = {
		.pending = PG_PENDING_SYNTHESIS, .advance = receipt_producer_step};
	static const struct pg_synthesis_work_class held_producer = {
		.pending = PG_PENDING_SYNTHESIS, .start = hold_receipt, .advance = receipt_producer_step};
	struct pg_synthesis_job *proof = pg_synthesis_work_request(&synthesis, &producer, 1, query_inputs);
	struct pg_synthesis_job *held = pg_synthesis_work_request(&synthesis, &held_producer, 1, query_inputs);
	struct pg_typed_query *deferred = pg_typed_query_request(typing, &success, 1, query_inputs, NULL);
	assert(proof && held && deferred);
	pg_synthesis_advance(&synthesis, 1);
	struct pg_pending *endpoints[] = {pg_synthesis_pending(proof), &queries[0]->pending,
		&queries[1]->pending, pg_synthesis_pending(held), &deferred->pending};
	for (size_t i = 0; i < sizeof(endpoints) / sizeof(*endpoints); ++i) {
		struct pg_pending *head = endpoints[i];
		enum pg_synthesis_status expected = i < 2 ? PG_SYNTHESIS_DONE : i == 2 ? PG_SYNTHESIS_UNSUPPORTED : PG_SYNTHESIS_PENDING;
		size_t reads = 0;
		for (size_t depth = 0; depth <= 128; ++depth) {
			if (depth) {
				const void *inputs[] = {NULL, head, &reads};
				struct pg_synthesis_job *alias = pg_synthesis_work_request(&synthesis, &discovery, 3, inputs);
				assert(alias);
				pg_synthesis_advance(&synthesis, 1);
				head = pg_synthesis_pending(alias);
			}
			if (depth != 0 && depth != 4 && depth != 16 && depth != 64 && depth != 128) continue;
			uint64_t before = synthesis.steps;
			reads = 0;
			assert(pg_synthesis_pending_status(head) == expected && reads == depth);
			reads = 0;
			assert(pg_pending_result(head) == (i < 2 ? query_inputs[0] : NULL) && reads == depth);
			reads = 0;
			assert(pg_synthesis_advance_pending(&synthesis, head, 0) == expected && reads == depth);
			assert(synthesis.steps == before);
		}
		if (endpoints[i] == pg_synthesis_pending(held)) {
			const void *left_key[] = {query_inputs[0], head}, *right_key[] = {query_inputs[0], held};
			struct pg_synthesis_job *left = pg_synthesis_work_request(&synthesis, &held_producer, 2, left_key);
			struct pg_synthesis_job *right = pg_synthesis_work_request(&synthesis, &held_producer, 2, right_key);
			assert(left && right && !synthesis.ready);
			reads = 0;
			assert(pg_synthesis_await_pending(&synthesis, left, head) && reads == 128);
			reads = 0;
			assert(pg_synthesis_await_pending(&synthesis, right, head) && reads == 128);
			assert(pg_synthesis_dependency(left) == held && pg_synthesis_dependency(right) == held);
			pg_synthesis_enqueue(&synthesis, held);
			pg_synthesis_advance(&synthesis, 1);
			assert(synthesis.ready == right && right->next == left && synthesis.ready_tail == left);
			pg_synthesis_advance(&synthesis, 2);
		}
		if (endpoints[i] == &deferred->pending) {
			assert(!pg_typed_query_steps(deferred));
			assert(pg_synthesis_advance_pending(&synthesis, head, 1) == PG_SYNTHESIS_DONE);
			assert(pg_typed_query_steps(deferred) == 1 && pg_pending_result(head) == query_inputs[0]);
		}
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("borrowed outputs: preparation is not output completion; canonical queries, zero fuel and failure propagation passed");
}

static void derivation_preparation_outputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_derivation_input context = {.rule = PG_CONTEXT_EMPTY};
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
	struct pg_derivation_input *universe = pg_alloc(typing->graph, sizeof(*universe) + sizeof(*universe->premises));
	assert(universe);
	*universe = (struct pg_derivation_input){.rule = PG_UNIVERSE_FORM, .count = 1};
	universe->premises[0] = &context;
	for (size_t i = 0; i < 3; ++i) {
		struct pg_derivation_input *input = pg_alloc(typing->graph, sizeof(*input) + sizeof(*input->premises));
		assert(input);
		*input = (struct pg_derivation_input){.rule = i == 2 ? PG_RETURN_TYPE_FORM : i ? PG_RETURN_INTRO : PG_UNIVERSE_FORM, .count = 1};
		input->premises[0] = i == 2 ? universe : &context;
		if (i == 2) input->parameters.effects = pg_effect_row(typing->graph, 0, NULL);
		struct pg_synthesis_job *prepared = pg_synthesis_derivation(&synthesis, input);
		assert(prepared && pg_synthesis_derivation(&synthesis, input) == prepared);
		assert(pg_synthesis_plain_derivation(prepared));
		assert(!forwarded_output(prepared).pending);
		assert(pg_synthesis_status(prepared) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(prepared));
		uint64_t steps = synthesis.steps;
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
		pg_synthesis_advance_pending(&synthesis, pg_synthesis_pending(prepared), 0);
		assert(synthesis.steps == steps && synthesis.jobs.count == jobs && typing->proofs.count == proofs);
		struct pg_synthesis_job *consumer = NULL;
		if (i == 2) consumer = request(&synthesis, pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "loaded", .length = 6}, pending_input(prepared)), "copy:=loaded;");
		const struct pg_evidence *proof = complete(&synthesis, prepared,
			i == 1 ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
		assert(proof == prepared->result && !forwarded_output(prepared).pending);
		if (consumer) assert(complete(&synthesis, consumer, PG_SYNTHESIS_DONE) == proof);
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void resolved_inductive_requests(struct pg_typing *typing)
{
	static const struct pg_synthesis_work_class producer = {
		.pending = PG_PENDING_SYNTHESIS, .advance = receipt_producer_step};
	struct pg_whnf_work work;
	struct pg_synthesis source, synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&source, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *type = complete(&source,
		request(&source, pg_synthesis_root(&source), "D:=@{nil:*; cons:*->*;};"), PG_SYNTHESIS_DONE);
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const void *first_key[] = {type, &first_key}, *second_key[] = {type, &second_key};
	struct pg_synthesis_job *first = pg_synthesis_work_request(&synthesis, &producer, 2, first_key);
	struct pg_synthesis_job *second = pg_synthesis_work_request(&synthesis, &producer, 2, second_key);
	struct pg_pending *owner = pg_synthesis_inductive_instance(&synthesis, pending_input(first));
	struct pg_pending *other = pg_synthesis_inductive_instance(&synthesis, pending_input(second));
	assert(owner && other && owner != other && synthesis.jobs.count == 4);
	assert(pg_synthesis_advance_pending(&synthesis, owner, 0) == PG_SYNTHESIS_PENDING && !synthesis.steps);
	assert(!synthesis.resolved_requests.count);
	while (!synthesis.resolved_requests.count) {
		pg_synthesis_advance_pending(&synthesis, owner, 1);
		assert(synthesis.steps < 1000);
	}
	size_t jobs = synthesis.jobs.count;
	uint64_t steps = synthesis.steps;
	struct pg_pending *checked = pg_synthesis_inductive_instance(&synthesis, checked_input(type));
	assert(checked == owner && synthesis.jobs.count == jobs && synthesis.steps == steps);
	const struct pg_evidence *result = complete_pending(&synthesis, owner, PG_SYNTHESIS_DONE);
	assert(result && complete_pending(&synthesis, other, PG_SYNTHESIS_DONE) == result);
	assert(pg_pending_query(owner) == pg_pending_query(other));
	assert(pg_pending_job(owner)->status == PG_SYNTHESIS_DONE && !pg_pending_job(owner)->result);
	assert(pg_pending_job(other)->status == PG_SYNTHESIS_DONE && !pg_pending_job(other)->result);
	assert(synthesis.resolved_requests.count == 1 && synthesis.jobs.count == jobs);
	assert(owner == pg_synthesis_inductive_instance(&synthesis, pending_input(first)));
	assert(other == pg_synthesis_inductive_instance(&synthesis, pending_input(second)));
	struct pg_inductive_instance instance;
	assert(pg_synthesis_inductive_instance_result(owner, &instance));
	assert(instance.formation == type && instance.parameters);
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const struct pg_evidence *extended = pg_prove_context_extension(typing, context,
		pg_binder(typing->graph), pg_prove_universe(typing, context, 0));
	const struct pg_evidence *scoped = pg_prove_reindex(typing,
		pg_prove_substitution_projection(typing, context, extended), type);
	assert(scoped && pg_evidence_subject(scoped)->core == pg_evidence_subject(type)->core);
	checked = pg_synthesis_inductive_instance(&synthesis, checked_input(scoped));
	assert(checked && checked != owner && synthesis.jobs.count == jobs + 1);
	complete_pending(&synthesis, checked, PG_SYNTHESIS_DONE);
	assert(pg_pending_query(checked) != pg_pending_query(owner));
	assert(pg_synthesis_inductive_instance_result(checked, &instance));
	assert(pg_evidence_context(instance.parameters) == pg_evidence_context(extended));
	steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 100);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_synthesis_destroy(&source);
	pg_whnf_work_destroy(&work);
	puts("resolved IADT requests: one preparation owner, canonical query, exact scopes and no copied result passed");
}

static void resolved_conversion_requests(struct pg_typing *typing)
{
	static const struct pg_synthesis_work_class producer = {
	.pending = PG_PENDING_SYNTHESIS,.advance = receipt_producer_step};
	for (int classifier = 0; classifier < 2; ++classifier) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&work, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_evidence *context = pg_prove_empty_context(typing);
		const struct pg_evidence *type = pg_prove_universe(typing, context, 1);
		const struct pg_evidence *value = pg_prove_type_value(typing, pg_prove_universe(typing, context, 0));
		const struct pg_evidence *receipt = classifier ? value : type;
		const void *first_inputs[] = {receipt, &first_inputs};
		const void *second_inputs[] = {receipt, &second_inputs};
		struct pg_synthesis_job *first = pg_synthesis_work_request(&synthesis, &producer, 2, first_inputs);
		struct pg_synthesis_job *second = pg_synthesis_work_request(&synthesis, &producer, 2, second_inputs);
		struct pg_synthesis_input left = checked_input(classifier ? context : value);
		struct pg_synthesis_job *owner = classifier
			? pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, left, pending_input(first)).pending)
			: pg_synthesis_expect_inputs(&synthesis, left, pending_input(first));
		struct pg_synthesis_job *other = classifier
			? pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, left, pending_input(second)).pending)
			: pg_synthesis_expect_inputs(&synthesis, left, pending_input(second));
		assert(owner && other && owner != other && !synthesis.resolved_requests.count);
		size_t count = synthesis.jobs.count;
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && synthesis.jobs.count == count && !synthesis.resolved_requests.count);
		while (!synthesis.resolved_requests.count) {
			pg_synthesis_advance(&synthesis, 1);
			assert(synthesis.steps < 32 && owner->status == PG_SYNTHESIS_PENDING);
		}
		count = synthesis.jobs.count;
		uint64_t steps = synthesis.steps;
		struct pg_synthesis_job *checked = classifier
			? pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, left, checked_input(receipt)).pending)
			: pg_synthesis_expect_inputs(&synthesis, left, checked_input(receipt));
		assert(checked == owner && synthesis.jobs.count == count && synthesis.steps == steps);
		const struct pg_evidence *result = complete(&synthesis, owner, PG_SYNTHESIS_DONE);
		assert(complete(&synthesis, other, PG_SYNTHESIS_DONE) == result);
		assert(synthesis.resolved_requests.count == 1);
		count = synthesis.jobs.count;
		checked = classifier
			? pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, left, checked_input(receipt)).pending)
			: pg_synthesis_expect_inputs(&synthesis, left, checked_input(receipt));
		assert(checked == owner && pg_synthesis_result(checked) == result && synthesis.jobs.count == count);
		const struct pg_evidence *extended = pg_prove_context_extension(typing, context,
			pg_binder(typing->graph), pg_prove_universe(typing, context, 0));
		const struct pg_evidence *scoped_type = pg_prove_universe(typing, extended, 1);
		const struct pg_evidence *scoped_value = pg_prove_type_value(typing, pg_prove_universe(typing, extended, 0));
		assert(pg_evidence_subject(scoped_value)->core == pg_evidence_subject(value)->core);
		checked = classifier
			? pg_pending_job(pg_synthesis_normalize_classifier(&synthesis, checked_input(extended), checked_input(scoped_value)).pending)
			: pg_synthesis_expect_inputs(&synthesis, checked_input(scoped_value), checked_input(scoped_type));
		assert(checked && checked != owner);
		complete(&synthesis, checked, PG_SYNTHESIS_DONE);
		assert(pg_evidence_context(pg_synthesis_result(checked)) == pg_evidence_context(extended));
		steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 100);
		assert(synthesis.steps == steps);
		pg_synthesis_destroy(&synthesis);
		assert(!synthesis.resolved_requests.capacity);
		pg_whnf_work_destroy(&work);
	}
	puts("resolved conversion requests: pending/checked sharing, zero fuel, exact scopes and lookup-only keys passed");
}

static void resolved_normalization_requests(struct pg_typing *typing)
{
	static const struct pg_synthesis_work_class producer = {
		.pending = PG_PENDING_SYNTHESIS, .advance = receipt_producer_step};
	for (int kind = 0; kind < 2; ++kind) for (int force = 0; force < 2; ++force) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&work, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_evidence *context = pg_prove_empty_context(typing);
		const struct pg_evidence *value = pg_prove_type_value(typing, pg_prove_universe(typing, context, 0));
		const struct pg_evidence *term = pg_prove_thunk(typing, pg_prove_return(typing, value));
		struct pg_synthesis_job *contexts[2], *terms[2], *requests[2];
		enum pg_reduction_kind reduction = kind ? PG_REDUCTION_NF : PG_REDUCTION_WHNF;
		for (size_t i = 0; i < 2; ++i) {
			contexts[i] = pg_synthesis_work_request(&synthesis, &producer, 2,
				(const void *[]){context, &contexts[i]});
			terms[i] = pg_synthesis_work_request(&synthesis, &producer, 2,
				(const void *[]){term, &terms[i]});
			requests[i] = pg_synthesis_reduction_request(&synthesis,
				pending_input(contexts[i]), pending_input(terms[i]), reduction, force);
		}
		assert(requests[0] && requests[1] && requests[0] != requests[1]);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && !synthesis.resolved_requests.count && !work.jobs.count && !work.normal_forms.count);
		while (!synthesis.resolved_requests.count) {
			pg_synthesis_advance(&synthesis, 1);
			assert(synthesis.steps < 32);
		}
		size_t jobs = synthesis.jobs.count;
		uint64_t steps = synthesis.steps;
		struct pg_synthesis_job *canonical = pg_synthesis_reduction_request(&synthesis,
			checked_input(context), checked_input(term), reduction, force);
		assert(canonical == requests[0] || canonical == requests[1]);
		assert(synthesis.jobs.count == jobs && synthesis.steps == steps);
		const struct pg_evidence *result = complete(&synthesis, canonical, PG_SYNTHESIS_DONE);
		for (size_t i = 0; i < 2; ++i) {
			assert(complete(&synthesis, requests[i], PG_SYNTHESIS_DONE) == result);
			assert(pg_synthesis_reduction_request(&synthesis,
				pending_input(contexts[i]), pending_input(terms[i]), reduction, force) == requests[i]);
		}
		assert(synthesis.resolved_requests.count == 1);
		struct pg_synthesis_job *unforced = pg_synthesis_reduction_request(&synthesis,
			checked_input(context), checked_input(term), reduction, !force);
		assert(unforced && unforced != canonical);
		const struct pg_evidence *other = complete(&synthesis, unforced, PG_SYNTHESIS_DONE);
		assert(pg_evidence_judgement(result) != pg_evidence_judgement(other));
		assert(pg_synthesis_reduction_request(&synthesis, checked_input(context), checked_input(term),
			kind ? PG_REDUCTION_WHNF : PG_REDUCTION_NF, force) != canonical);
		const struct pg_evidence *extended = pg_prove_context_extension(typing, context,
			pg_binder(typing->graph), pg_prove_universe(typing, context, 0));
		const struct pg_evidence *projected = pg_prove_projection(typing, extended, term);
		assert(pg_evidence_subject(projected)->core == pg_evidence_subject(term)->core);
		struct pg_synthesis_job *scoped = pg_synthesis_reduction_request(&synthesis,
			checked_input(extended), checked_input(projected), reduction, 0);
		assert(scoped && scoped != canonical);
		assert(pg_evidence_context(complete(&synthesis, scoped, PG_SYNTHESIS_DONE)) == pg_evidence_context(extended));
		struct pg_synthesis_job *invalid = pg_synthesis_reduction_request(&synthesis,
			checked_input(context), checked_input(projected), reduction, 0);
		complete(&synthesis, invalid, PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_result(invalid));
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
	}
	puts("resolved normalization: one checked owner, stable pending keys, exact scope/kind/force boundaries passed");
}

static void shared_conversion_jobs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_evidence *context = pg_prove_empty_context(typing);
	const struct pg_object *a = pg_binder(typing->graph), *x = pg_binder(typing->graph), *y = pg_binder(typing->graph);
	context = pg_prove_context_extension(typing, context, a, pg_prove_universe(typing, context, 0));
	context = pg_prove_context_extension(typing, context, x,
		pg_prove_value_type(typing, pg_prove_variable(typing, context, a)));
	context = pg_prove_context_extension(typing, context, y,
		pg_prove_value_type(typing, pg_prove_variable(typing, context, a)));
	size_t before = synthesis.jobs.count;
	const struct pg_evidence *type = pg_prove_value_type(typing, pg_prove_variable(typing, context, a));
	struct pg_synthesis_job *left = pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = pg_prove_variable(typing, context, x)}, (struct pg_synthesis_input){.checked = type});
	struct pg_synthesis_job *right = pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = pg_prove_variable(typing, context, y)}, (struct pg_synthesis_input){.checked = type});
	assert(pg_synthesis_work_role(left)->size == sizeof(void *) && pg_synthesis_work_role(right)->size == sizeof(void *));
	assert(pg_synthesis_expect_target(left).checked == type);
	assert(pg_synthesis_expect_input(left).checked == pg_synthesis_work_input(left, 0));
	struct pg_synthesis_job *comparison = pg_synthesis_compare_terms(&synthesis,
		pg_reference(typing->graph, a), pg_reference(typing->graph, a));
	assert(comparison && pg_synthesis_work_role(comparison)->size == 2 * sizeof(void *));
	assert(!pg_synthesis_comparison_certificate(comparison) && !pg_synthesis_comparison_certificate(left));
	assert(!pg_synthesis_expect_target(comparison).checked && !pg_synthesis_expect_target(comparison).pending);
	assert(synthesis.jobs.count == before + 3);
	const struct pg_evidence *left_result = complete(&synthesis, left, PG_SYNTHESIS_DONE);
	const struct pg_evidence *right_result = complete(&synthesis, right, PG_SYNTHESIS_DONE);
	/* Two typed checks share one Core comparison; checked inputs need no Jobs. */
	assert(synthesis.jobs.count == before + 3);
	assert(pg_synthesis_comparison_certificate(comparison));
	assert(left_result != right_result);
	assert(pg_evidence_subject(left_result)->core == pg_reference(typing->graph, x));
	assert(pg_evidence_subject(right_result)->core == pg_reference(typing->graph, y));
	before = synthesis.jobs.count;
	const struct pg_evidence *wrong_type = pg_prove_universe(typing, context, 0);
	struct pg_synthesis_job *wrong_left = pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = pg_prove_variable(typing, context, x)}, (struct pg_synthesis_input){.checked = wrong_type});
	struct pg_synthesis_job *wrong_right = pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = pg_prove_variable(typing, context, y)}, (struct pg_synthesis_input){.checked = wrong_type});
	assert(synthesis.jobs.count == before + 2);
	pg_synthesis_advance(&synthesis, 0);
	assert(pg_synthesis_status(wrong_left) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_status(wrong_right) == PG_SYNTHESIS_PENDING);
	assert(!complete(&synthesis, wrong_left, PG_SYNTHESIS_REJECTED));
	assert(!complete(&synthesis, wrong_right, PG_SYNTHESIS_REJECTED));
	/* A failed comparison is also shared, but cannot retract accepted proofs. */
	assert(synthesis.jobs.count == before + 3);
	assert(pg_synthesis_result(left) == left_result);
	assert(pg_synthesis_result(right) == right_result);
	uint64_t steps = synthesis.steps;
	assert(pg_synthesis_expect_inputs(&synthesis,
		(struct pg_synthesis_input){.checked = pg_prove_variable(typing, context, x)}, (struct pg_synthesis_input){.checked = wrong_type}) == wrong_left);
	pg_synthesis_advance(&synthesis, 100);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void conversion_owner_cancellation(void)
{
	for (uint64_t cutoff = 0; ; ++cutoff) {
		struct pg_graph graph;
		struct pg_typing typing;
		struct pg_whnf_work work;
		struct pg_synthesis first, second;
		assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
		assert(!pg_whnf_work_init(&work, &graph));
		assert(!pg_synthesis_init(&first, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_synthesis_init(&second, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_object *x = pg_binder(&graph);
		const struct pg_term *value = pg_reference(&graph, x);
		const struct pg_term *identity = pg_lambda(&graph, x, value), *input = value;
		for (size_t i = 0; i < 16; ++i) input = pg_application(&graph, identity, input);
		struct pg_whnf_job *reduction = pg_whnf_request(&work, &pg_pure_policy, input);
		struct pg_synthesis_job *left = pg_synthesis_compare_terms(&first, input, value);
		struct pg_synthesis_job *right = pg_synthesis_compare_terms(&second, input, value);
		assert(left && right && !pg_synthesis_comparison_certificate(left));
		pg_synthesis_advance(&first, cutoff);
		int done = pg_synthesis_status(left) == PG_SYNTHESIS_DONE;
		assert(done || pg_synthesis_status(left) == PG_SYNTHESIS_PENDING);
		assert(!!pg_synthesis_comparison_certificate(left) == done);
		uint64_t steps = pg_whnf_steps(reduction);
		/* The comparison owns scratch; the shared reducer outlives its borrower. */
		pg_synthesis_destroy(&first);
		assert(pg_whnf_request(&work, &pg_pure_policy, input) == reduction);
		assert(pg_whnf_steps(reduction) == steps);
		complete(&second, right, PG_SYNTHESIS_DONE);
		assert(pg_synthesis_comparison_certificate(right) && !pg_synthesis_result(right));
		assert(pg_synthesis_compare_terms(&second, input, value) == right);
		steps = second.steps;
		pg_synthesis_advance(&second, 64);
		assert(second.steps == steps);
		struct pg_synthesis_job *wrong = pg_synthesis_compare_terms(&second,
			input, pg_reference(&graph, pg_binder(&graph)));
		complete(&second, wrong, PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_comparison_certificate(wrong));
		pg_synthesis_destroy(&second);
		pg_whnf_work_destroy(&work);
		pg_typing_destroy(&typing);
		pg_graph_destroy(&graph);
		assert(cutoff < 10000);
		if (done) {
			printf("conversion owner cancellation: %llu boundaries, shared reduction and certificate gating passed\n",
				(unsigned long long)(cutoff + 1));
			break;
		}
	}
}

static int arbitrary_policy(struct pg_eval *machine)
{
	const struct pg_closure *argument = pg_eval_argument(machine, 0);
	return argument ? pg_eval_enter(machine, *argument, 1) : 1;
}

static void function_eta(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *identity = complete(&synthesis,
		request(&synthesis, pg_synthesis_root(&synthesis), "id := \\x : @ => x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *pi = pg_prove_classifier(typing, empty, identity);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder,
		pg_prove_thunk_type(typing, pi));
	assert(context);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .length = 1, .text = "f"};
	const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis,
		pg_synthesis_root(&synthesis), name, binder, checked_input(context));
	const struct pg_evidence *f = pg_prove_force(typing, pg_prove_variable(typing, context, binder));
	const struct pg_evidence *eta = complete(&synthesis,
		request(&synthesis, scope, "eta := \\x : @ => f x;"), PG_SYNTHESIS_DONE);
	pi = pg_prove_projection(typing, context, pi);
	assert(f && eta && pi);
	struct pg_conversion conversion;
	assert(pg_conversion_init(&conversion, &work, pg_evidence_subject(f)->core, pg_evidence_subject(eta)->core) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_DIFFERENT);
	assert(!pg_conversion_certificate(&conversion));
	pg_conversion_destroy(&conversion);
	const struct pg_evidence *refl = pg_prove_reflexivity(typing, pi, f);
	const struct pg_evidence *target = pg_prove_identity_type(typing, pi, eta, f);
	assert(refl && target);
	assert(pg_conversion_init(&conversion, &work, pg_evidence_classifier(refl), pg_evidence_subject(target)->core) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_EQUAL);
	const struct pg_evidence *witness = pg_prove_conversion(typing, refl, target, pg_conversion_certificate(&conversion));
	assert(witness && pg_prove_classifier(typing, context, witness));
	assert(pg_evidence_classifier(witness) == pg_evidence_subject(target)->core);
	pg_conversion_destroy(&conversion);
	/* Object Identity must not add an equation to Core conversion. */
	assert(pg_conversion_init(&conversion, &work, pg_evidence_subject(f)->core, pg_evidence_subject(eta)->core) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&conversion);
	/* The same witness cannot establish equality with an unrelated function. */
	identity = pg_prove_projection(typing, context, identity);
	const struct pg_evidence *different = pg_prove_identity_type(typing, pi, identity, f);
	assert(different);
	assert(pg_conversion_init(&conversion, &work, pg_evidence_classifier(refl), pg_evidence_subject(different)->core) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_DIFFERENT);
	assert(!pg_prove_conversion(typing, refl, different, pg_conversion_certificate(&conversion)));
	pg_conversion_destroy(&conversion);
	/* A neutral raw callee still satisfies ap f (refl a) = refl (f a). */
	const struct pg_object *argument = pg_binder(typing->graph);
	const struct pg_evidence *domain = pg_prove_universe(typing, context, 0);
	const struct pg_evidence *extended = pg_prove_context_extension(typing, context, argument, domain);
	f = pg_prove_projection(typing, extended, f);
	pi = pg_prove_projection(typing, extended, pi);
	domain = pg_prove_projection(typing, extended, domain);
	const struct pg_evidence *a = pg_prove_variable(typing, extended, argument);
	const struct pg_evidence *pa = pg_prove_reflexivity(typing, domain, a);
	refl = pg_prove_reflexivity(typing, pi, f);
	const struct pg_evidence *expanded = pg_identity_pi_type(typing, extended, pi, f, f,
		pg_binder(typing->graph), pg_binder(typing->graph), pg_binder(typing->graph));
	assert(expanded);
	assert(pg_conversion_init(&conversion, &work, pg_evidence_classifier(refl), pg_evidence_subject(expanded)->core) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_EQUAL);
	const struct pg_evidence *ap = pg_prove_conversion(typing, refl, expanded, pg_conversion_certificate(&conversion));
	pg_conversion_destroy(&conversion);
	const struct pg_evidence *early = normalize(&synthesis, extended, ap);
	early = pg_prove_application(typing, pg_prove_application(typing, pg_prove_application(typing, early, a), a), pa);
	ap = pg_prove_application(typing, pg_prove_application(typing, pg_prove_application(typing, ap, a), a), pa);
	const struct pg_evidence *fa = pg_prove_application(typing, f, a);
	const struct pg_evidence *expected = pg_prove_reflexivity(typing,
		pg_prove_classifier(typing, extended, fa), fa);
	const struct pg_evidence *actual = normalize(&synthesis, extended, ap);
	assert(expected && pg_evidence_subject(actual)->core == pg_evidence_subject(expected)->core);
	same_judgement(actual, normalize(&synthesis, extended, early));
	assert(pg_prove_classifier(typing, extended, actual));
	assert(pg_conversion_init(&conversion, &work, pg_evidence_classifier(actual), pg_evidence_classifier(expected)) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&conversion);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void selected_instances(struct pg_typing *typing)
{
	struct pg_graph *graph = typing->graph;
	struct pg_dimensions dimensions;
	struct pg_whnf_work work;
	struct pg_synthesis split, whole;
	assert(pg_dimensions_init(&dimensions, graph) == 0);
	assert(pg_whnf_work_init(&work, graph) == 0);
	assert(pg_synthesis_init(&split, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	assert(pg_synthesis_init(&whole, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_object *a = pg_binder(graph), *b = pg_binder(graph), *r = pg_binder(graph);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *u = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *ambient = pg_prove_context_extension(typing, empty, a, u);
	ambient = pg_prove_context_extension(typing, ambient, b, pg_prove_projection(typing, ambient, u));
	const struct pg_evidence *rt = pg_prove_identity_type(typing, pg_prove_projection(typing, ambient, u),
		pg_prove_variable(typing, ambient, a), pg_prove_variable(typing, ambient, b));
	ambient = pg_prove_context_extension(typing, ambient, r, rt);
	const struct pg_object *x = pg_binder(graph), *y = pg_binder(graph);
	const struct pg_evidence *source = pg_prove_context_extension(typing, ambient, x,
		pg_prove_value_type(typing, pg_prove_variable(typing, ambient, a)));
	source = pg_prove_context_extension(typing, source, y,
		pg_prove_value_type(typing, pg_prove_variable(typing, source, b)));
	const struct pg_evidence *instance = pg_prove_identity_instance(typing,
		pg_prove_variable(typing, source, r), pg_prove_variable(typing, source, x), pg_prove_variable(typing, source, y));
	const struct pg_evidence *input = pg_prove_type_value(typing, instance);
	const struct pg_binding_face *centers[2];
	for (size_t i = 0; i < 2; ++i) centers[i] = pg_binding_face(&dimensions,
		pg_binding_cube(&dimensions, 1), pg_dimension_identity(&dimensions, 1));
	const struct pg_evidence *ls, *rs, *paths[2];
	const struct pg_evidence *context = pg_identity_context(typing, &dimensions, source, 2, centers, &ls, &rs, paths);
	assert(input && context);
	struct pg_synthesis_job *producer = pg_synthesis_normalize(&split, source, input);
	struct pg_synthesis_job *other_producer = pg_synthesis_normalize(&whole, source, input);
	struct pg_synthesis_input path_inputs[] = {checked_input(paths[0]), checked_input(paths[1])};
	size_t terms = graph->terms.count, proofs = typing->proofs.count;
	struct pg_synthesis_job *job = pg_synthesis_family_action(&split, pending_input(producer), ls, rs, 2, path_inputs);
	struct pg_synthesis_job *other = pg_synthesis_family_action(&whole, pending_input(other_producer), ls, rs, 2, path_inputs);
	assert(job && other && pg_synthesis_status(job) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_work_role(job)->size <= 8 * sizeof(void *) + 3 * sizeof(size_t));
	assert(pg_synthesis_family_action(&split, pending_input(producer), ls, rs, 2, path_inputs) == job);
	assert(graph->terms.count == terms && typing->proofs.count == proofs);
	wait_on(&split, job, producer);
	assert(pg_synthesis_status(producer) == PG_SYNTHESIS_PENDING);
	const struct pg_evidence *acted = complete(&split, job, PG_SYNTHESIS_DONE);
	pg_synthesis_advance(&whole, 100000);
	assert(pg_synthesis_status(other) == PG_SYNTHESIS_DONE);
	same_judgement(acted, pg_synthesis_result(other));
	const struct pg_evidence *kind = pg_prove_classifier(typing, source, input);
	same_judgement(acted, pg_prove_family_action(typing, kind, input, ls, rs, 2, paths));
	/* Instantiation action exposes the selected R, never replaces it by A/B. */
	const struct pg_term *expected = pg_identity_action(graph, pg_reference(graph, r));
	for (size_t i = 0; i < 2; ++i) expected = pg_application(graph,
		pg_identity_instance(graph, expected, pg_evidence_subject(pg_substitution_image_at(typing, ls, i + 3))->core,
			pg_evidence_subject(pg_substitution_image_at(typing, rs, i + 3))->core), pg_evidence_subject(paths[i])->core);
	const struct pg_evidence *normalized = normalize(&split, context, acted);
	/* WHNF can retain beta/action redexes in neutral argument positions. */
	struct pg_conversion comparison;
	assert(pg_conversion_init(&comparison, &work, pg_evidence_subject(normalized)->core, expected) == 0);
	assert(pg_conversion_advance(&comparison, 100000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&comparison);
	const struct pg_evidence *family = complete(&split,
		pg_pending_job(pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(normalized)).pending), PG_SYNTHESIS_DONE);
	/* Its universe Identity can be instantiated again, forming a square. */
	const struct pg_evidence *lt = pg_prove_reindex(typing, ls, instance);
	const struct pg_evidence *rr = pg_prove_reindex(typing, rs, instance);
	const struct pg_object *w0 = pg_binder(graph), *w1 = pg_binder(graph);
	const struct pg_evidence *square_context = pg_prove_context_extension(typing, context, w0, lt);
	square_context = pg_prove_context_extension(typing, square_context, w1, pg_prove_projection(typing, square_context, rr));
	family = pg_prove_projection(typing, square_context, family);
	const struct pg_evidence *square = pg_prove_identity_instance(typing, family,
		pg_prove_variable(typing, square_context, w0), pg_prove_variable(typing, square_context, w1));
	assert(square && pg_evidence_judgement(square) == PG_JUDGEMENT_VALUE_TYPE);
	assert(pg_evidence_subject(square)->core == pg_identity_instance(graph, pg_evidence_subject(normalized)->core,
		pg_reference(graph, w0), pg_reference(graph, w1)));
	assert(!pg_prove_identity_instance(typing, family,
		pg_prove_variable(typing, square_context, w1), pg_prove_variable(typing, square_context, w0)));
	/* A different path with the same endpoints is a different action request. */
	const struct pg_object *alternative = pg_binder(graph);
	const struct pg_evidence *choices = pg_prove_context_extension(typing, context, alternative,
		pg_prove_classifier(typing, context, paths[0]));
	const struct pg_evidence *li[5], *ri[5];
	for (size_t i = 0; i < 5; ++i) {
		li[i] = pg_prove_projection(typing, choices, pg_substitution_image_at(typing, ls, i));
		ri[i] = pg_prove_projection(typing, choices, pg_substitution_image_at(typing, rs, i));
	}
	const struct pg_evidence *cl = pg_prove_substitution(typing, source, choices, 5, li);
	const struct pg_evidence *cr = pg_prove_substitution(typing, source, choices, 5, ri);
	const struct pg_evidence *selected[] = {pg_prove_projection(typing, choices, paths[0]),
		pg_prove_projection(typing, choices, paths[1])};
	struct pg_synthesis_job *original = pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, (struct pg_synthesis_input[]){checked_input(selected[0]), checked_input(selected[1])});
	selected[0] = pg_prove_variable(typing, choices, alternative);
	assert(!pg_prove_family_action(typing, kind, input, cl, cr, 2, selected));
	struct pg_synthesis_job *unconverted = pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, (struct pg_synthesis_input[]){checked_input(selected[0]), checked_input(selected[1])});
	struct pg_synthesis_job *bulk_unconverted = pg_synthesis_family_action(&whole, pending_input(other_producer), cl, cr, 2, (struct pg_synthesis_input[]){checked_input(selected[0]), checked_input(selected[1])});
	const struct pg_evidence *automatic = complete(&split, unconverted, PG_SYNTHESIS_DONE);
	pg_synthesis_advance(&whole, 100000);
	assert(pg_synthesis_status(bulk_unconverted) == PG_SYNTHESIS_DONE);
	same_judgement(automatic, pg_synthesis_result(bulk_unconverted));
	const struct pg_evidence *converted_path = pg_evidence_premise(pg_evidence_premise(automatic, 0), 4);
	assert(pg_evidence_rule(converted_path) == PG_TYPE_CONVERSION);
	assert(pg_evidence_premise(converted_path, 0) == selected[1]);
	/* Family paths use the same post-check request as an independent caller. */
	size_t requests = split.jobs.count;
	struct pg_synthesis_job *shared_check = pg_synthesis_expect_inputs(&split,
		(struct pg_synthesis_input){.checked = selected[1]},
		(struct pg_synthesis_input){.checked = pg_evidence_premise(converted_path, 1)});
	assert(shared_check && split.jobs.count == requests);
	assert(pg_synthesis_status(shared_check) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(shared_check) == converted_path);
	/* The second path's family still mentions the first chosen path, even for
	 * a constant B. The solver builds the same explicit conversion as below;
	 * the kernel rule itself still requires the converted premise. */
	const struct pg_evidence *prefix = pg_context_parent_input(typing, source);
	const struct pg_evidence *second_type = pg_prove_family_identity_type(typing, pg_context_declared_input(typing, source),
		pg_prove_substitution(typing, prefix, choices, 4, li), pg_prove_substitution(typing, prefix, choices, 4, ri),
		1, (struct pg_evidence_inputs){.owner = selected}, li[4], ri[4]);
	assert(second_type);
	assert(pg_conversion_init(&comparison, &work, pg_evidence_classifier(selected[1]), pg_evidence_subject(second_type)->core) == 0);
	assert(pg_conversion_advance(&comparison, 100000) == PG_CONVERSION_EQUAL);
	selected[1] = pg_prove_conversion(typing, selected[1], second_type, pg_conversion_certificate(&comparison));
	pg_conversion_destroy(&comparison);
	struct pg_synthesis_job *changed = pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, (struct pg_synthesis_input[]){checked_input(selected[0]), checked_input(selected[1])});
	assert(original && changed && original != changed && unconverted != changed);
	assert(pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, (struct pg_synthesis_input[]){checked_input(selected[0]), checked_input(selected[1])}) == changed);
	const struct pg_evidence *p0 = complete(&split, original, PG_SYNTHESIS_DONE);
	const struct pg_evidence *p1 = complete(&split, changed, PG_SYNTHESIS_DONE);
	same_judgement(automatic, p1);
	struct pg_synthesis_job *pending_paths[] = {pg_synthesis_normalize(&split, choices, selected[0]),
		pg_synthesis_normalize(&split, choices, selected[1])};
	struct pg_synthesis_job *pending_action = pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, (struct pg_synthesis_input[]){pending_input(pending_paths[0]), pending_input(pending_paths[1])});
	assert(pg_synthesis_status(pending_action) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(pending_action));
	same_judgement(complete(&split, pending_action, PG_SYNTHESIS_DONE), p1);
	struct pg_synthesis_job *foreign_paths[] = {other_producer, pending_paths[1]};
	assert(!pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, (struct pg_synthesis_input[]){pending_input(foreign_paths[0]), pending_input(foreign_paths[1])}));
	assert(!pg_synthesis_family_action(&split, pending_input(producer), cl, cr, 2, NULL));
	assert(pg_conversion_init(&comparison, &work, pg_evidence_subject(p0)->core, pg_evidence_subject(p1)->core) == 0);
	assert(pg_conversion_advance(&comparison, 100000) == PG_CONVERSION_DIFFERENT);
	pg_conversion_destroy(&comparison);
	assert(!pg_synthesis_family_action(&split, pending_input(other_producer), ls, rs, 2, path_inputs));
	assert(!pg_synthesis_family_action(&split, pending_input(producer), source, rs, 2, path_inputs));
	assert(!pg_synthesis_family_action(&split, pending_input(producer), ls, rs, 2, NULL));
	const struct pg_evidence *missing[] = {paths[0], NULL};
	assert(!pg_synthesis_family_action(&split, pending_input(producer), ls, rs, 2, (struct pg_synthesis_input[]){checked_input(missing[0]), checked_input(missing[1])}));
	struct pg_synthesis_job *wrong = pg_synthesis_family_action(&split, pending_input(producer), rs, ls, 2, path_inputs);
	assert(wrong && wrong != job);
	complete(&split, wrong, PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&split);
	pg_synthesis_destroy(&whole);
	pg_whnf_work_destroy(&work);
	pg_dimensions_destroy(&dimensions);
}

static void family_transport(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis split, whole;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&split, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	assert(pg_synthesis_init(&whole, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing), *context = empty;
	const struct pg_evidence *universe = pg_prove_universe(typing, empty, 0);
	const struct pg_object *parameter = pg_binder(typing->graph);
	context = pg_prove_context_extension(typing, context, parameter, universe);
	const struct pg_evidence *base = pg_prove_value_type(typing, pg_prove_variable(typing, context, parameter));
	const struct pg_object *bindings[5];
	const struct pg_evidence *images[5];
	for (size_t i = 0; i < 5; ++i) {
		bindings[i] = pg_binder(typing->graph);
		const struct pg_evidence *domain = pg_prove_projection(typing, context, base);
		if (i >= 3) domain = pg_prove_identity_type(typing, domain,
			pg_prove_variable(typing, context, bindings[i - 3]), pg_prove_variable(typing, context, bindings[i - 2]));
		context = pg_prove_context_extension(typing, context, bindings[i], domain);
		assert(context);
	}
	for (size_t i = 0; i < 5; ++i) images[i] = pg_prove_variable(typing, context, bindings[i]);
	base = pg_prove_projection(typing, context, base);
	const struct pg_evidence *mapping[] = {pg_prove_variable(typing, context, parameter),
		images[0], images[1], images[2], images[3], images[4]};
	const struct pg_evidence *prefix = pg_prove_substitution(typing, context, context, 6, mapping);
	const struct pg_evidence *refl = pg_prove_reflexivity(typing, base, images[0]);
	for (size_t i = 0; i < 2; ++i) {
		/* Symmetry: transport refl a along p:a=b in t |-> Id t a.
		 * Composition: transport p along q:b=c in t |-> Id a t. */
		const struct pg_object *t = pg_binder(typing->graph);
		const struct pg_evidence *source = pg_prove_context_extension(typing, context, t, base);
		const struct pg_evidence *v = pg_prove_variable(typing, source, t);
		const struct pg_evidence *a = pg_prove_projection(typing, source, images[0]);
		const struct pg_evidence *family = pg_prove_identity_type(typing,
			pg_prove_projection(typing, source, base), i ? a : v, i ? v : a);
		family = pg_prove_type_value(typing, family);
		const struct pg_evidence *kind = pg_prove_classifier(typing, source, family);
		const struct pg_evidence *left = pg_prove_substitution_pair(typing, prefix, source, images[i]);
		const struct pg_evidence *right = pg_prove_substitution_pair(typing, prefix, source, images[i + 1]);
		const struct pg_evidence *path = images[i + 3];
		const struct pg_evidence *action = pg_prove_family_action(typing, kind, family, left, right, 1, &path);
		const struct pg_evidence *input = i ? images[3] : refl;
		assert(action && !pg_prove_identity_transport(typing, action, input, PG_IDENTITY_RIGHT));
		struct pg_whnf_job *untouched = pg_whnf_request(&work, &pg_pure_policy, pg_evidence_subject(action)->core);
		struct pg_synthesis_job *job = pg_pending_job(pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(action)).pending);
		assert(job && pg_synthesis_status(job) == PG_SYNTHESIS_PENDING);
		assert(pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(action)).pending == pg_synthesis_pending(job));
		const struct pg_evidence *r = complete(&split, job, PG_SYNTHESIS_DONE);
		assert(pg_evidence_rule(r) == PG_TYPE_CONVERSION);
		assert(pg_evidence_subject(r)->core == pg_evidence_subject(action)->core);
		assert(pg_whnf_status(untouched) == PG_EVAL_PENDING && pg_whnf_steps(untouched) == 0);
		struct pg_synthesis_job *bulk = pg_pending_job(pg_synthesis_normalize_classifier(&whole, checked_input(context), checked_input(action)).pending);
		pg_synthesis_advance(&whole, 100000);
		assert(pg_synthesis_status(bulk) == PG_SYNTHESIS_DONE);
		same_judgement(pg_synthesis_result(bulk), r);
		const struct pg_evidence *transport = pg_prove_identity_transport(typing, r, input, PG_IDENTITY_RIGHT);
		const struct pg_evidence *expected = pg_prove_identity_type(typing, base,
			i ? images[0] : images[1], i ? images[2] : images[0]);
		assert(transport && pg_evidence_classifier(transport) == pg_evidence_subject(expected)->core);
		assert(pg_prove_classifier(typing, context, transport));
		assert(pg_prove_identity_lift(typing, r, input, PG_IDENTITY_RIGHT));
		/* Symmetry and composition compute on reflexivity, not only typecheck. */
		const struct pg_evidence *diagonal = pg_prove_substitution_pair(typing, prefix, source, images[0]);
		const struct pg_evidence *diagonal_action = pg_prove_family_action(typing, kind, family,
			diagonal, diagonal, 1, &refl);
		const struct pg_evidence *dr = complete(&split,
			pg_pending_job(pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(diagonal_action)).pending), PG_SYNTHESIS_DONE);
		const struct pg_evidence *dt = pg_prove_identity_transport(typing, dr, refl, PG_IDENTITY_RIGHT);
		assert(dt && pg_evidence_subject(normalize(&split, context, dt))->core == pg_evidence_subject(refl)->core);
		const struct pg_evidence *dl = pg_prove_identity_lift(typing, dr, refl, PG_IDENTITY_RIGHT);
		assert(dl && pg_evidence_subject(normalize(&split, context, dl))->core ==
			pg_identity_action(typing->graph, pg_evidence_subject(refl)->core));
		assert(complete(&split, pg_pending_job(pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(r)).pending), PG_SYNTHESIS_DONE) == r);
		size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
		assert(pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(action)).pending == pg_synthesis_pending(job));
		assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
		complete(&split, pg_pending_job(pg_synthesis_normalize_classifier(&split, checked_input(empty), checked_input(action)).pending),
			PG_SYNTHESIS_REJECTED);
	}
	assert(!pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(universe)).pending);
	assert(!pg_synthesis_normalize_classifier(&split, checked_input(context), checked_input(NULL)).pending);
	struct pg_typing foreign;
	assert(pg_typing_init(&foreign, typing->graph) == 0);
	const struct pg_evidence *foreign_context = pg_prove_empty_context(&foreign);
	const struct pg_evidence *foreign_value = pg_prove_type_value(&foreign,
		pg_prove_universe(&foreign, foreign_context, 0));
	assert(foreign_value && !pg_synthesis_normalize_classifier(&split, checked_input(foreign_context), checked_input(foreign_value)).pending);
	pg_typing_destroy(&foreign);
	pg_synthesis_destroy(&split);
	pg_synthesis_destroy(&whole);
	pg_whnf_work_destroy(&work);
}

static void substitution_prefix_rebase(struct pg_typing *typing)
{
	const struct pg_evidence *contexts[4] = {pg_prove_empty_context(typing)};
	const struct pg_object *a = pg_binder(typing->graph);
	contexts[1] = pg_prove_context_extension(typing, contexts[0], a,
		pg_prove_universe(typing, contexts[0], 0));
	for (size_t i = 1; i < 3; ++i)
		contexts[i + 1] = pg_prove_context_extension(typing, contexts[i], pg_binder(typing->graph),
			pg_prove_value_type(typing, pg_prove_variable(typing, contexts[i], a)));
	const struct pg_evidence *full = pg_prove_substitution_projection(typing, contexts[3], contexts[3]);
	assert(full && pg_evidence_context_map(full)->count == 3);
	const struct pg_evidence *images[3];
	for (size_t i = 0; i < 3; ++i) images[i] = pg_substitution_image_at(typing, full, i);
	for (size_t count = 0; count < 3; ++count) {
		const struct pg_evidence *prefix = pg_prove_substitution(typing, contexts[count], contexts[3],
			count, images);
		struct pg_typed_query *query = pg_substitution_rebase_request(typing, contexts[2], prefix);
		assert(query && !pg_typed_query_result(query));
		size_t proofs = typing->proofs.count;
		assert(!pg_typed_query_advance(query, 0) && typing->proofs.count == proofs);
		unsigned steps = 0;
		while (!pg_typed_query_advance(query, 1)) assert(++steps < 1000);
		const struct pg_evidence *result = pg_typed_query_result(query);
		const struct pg_evidence *expected = pg_prove_substitution_projection(typing, contexts[count], contexts[2]);
		assert(result && pg_evidence_context_map(result) == pg_evidence_context_map(expected));
		for (size_t i = 0; i < count; ++i)
			same_judgement(pg_substitution_image_at(typing, result, i), pg_substitution_image_at(typing, expected, i));
		proofs = typing->proofs.count;
		size_t queries = typing->typed_queries.count;
		for (size_t i = 0; i < 20; ++i)
			assert(pg_prove_substitution_rebase(typing, contexts[2], prefix) == result);
		assert(typing->proofs.count == proofs && typing->typed_queries.count == queries);
	}
	/* The discarded image cannot be silently given an arbitrary inhabitant. */
	assert(!pg_prove_substitution_rebase(typing, contexts[2], full));
	puts("substitution prefix: dependent images, zero fuel, shared query and omitted-binder rejection passed");
}

static void source_actions(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis split, whole;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&split, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	assert(pg_synthesis_init(&whole, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *universe = pg_prove_universe(typing, empty, 0);
	const struct pg_object *x = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, x, universe);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .length = 1, .text = "x"};
	const struct pg_source_scope *scope = pg_synthesis_bind(&split, pg_synthesis_root(&split), name, x, checked_input(context));
	const struct pg_source_scope *other_scope = pg_synthesis_bind(&whole, pg_synthesis_root(&whole), name, x, checked_input(context));
	const char *source = "answer := (\\y : @ => y) x;";
	struct pg_synthesis_job *inputs[5] = {request(&split, scope, source)};
	struct pg_synthesis_job *others[5] = {request(&whole, other_scope, source)};
	size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
	for (size_t i = 1; i < 5; ++i) {
		inputs[i] = pg_synthesis_reflexivity(&split, context, pending_input(inputs[i - 1]));
		others[i] = pg_synthesis_reflexivity(&whole, context, pending_input(others[i - 1]));
		assert(inputs[i] && others[i]);
		assert(pg_synthesis_work_role(inputs[i])->size == sizeof(void *));
		assert(pg_synthesis_reflexivity(&split, context, pending_input(inputs[i - 1])) == inputs[i]);
		assert(pg_synthesis_status(inputs[i]) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(inputs[i]));
	}
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	wait_on(&split, inputs[4], inputs[3]);
	assert(pg_synthesis_status(inputs[0]) == PG_SYNTHESIS_PENDING);
	complete(&split, inputs[4], PG_SYNTHESIS_DONE);
	pg_synthesis_advance(&whole, 100000);
	const struct pg_term *expected = pg_reference(typing->graph, x);
	for (size_t i = 1; i < 5; ++i) {
		const struct pg_evidence *acted = pg_synthesis_result(inputs[i]);
		assert(pg_evidence_rule(acted) == PG_REFLEXIVITY);
		assert(pg_evidence_subject(acted)->operands[0] == pg_evidence_subject(pg_synthesis_result(inputs[i - 1])));
		same_judgement(acted, pg_synthesis_result(others[i]));
		expected = pg_identity_action(typing->graph, expected);
		const struct pg_evidence *result = complete(&split, pg_synthesis_return(&split, context, acted), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(result)->core == expected);
		assert(pg_prove_classifier(typing, context, result));
	}
	/* Source Lambda action consumes the same checked triple as its Pi type. */
	struct pg_synthesis_job *function = request(&split, scope, "f := \\y : @ => y;");
	const struct pg_evidence *function_action = complete(&split,
		pg_synthesis_reflexivity(&split, context, pending_input(function)), PG_SYNTHESIS_DONE);
	const struct pg_evidence *f = pg_synthesis_result(function);
	const struct pg_evidence *pi = pg_prove_classifier(typing, context, f);
	const struct pg_evidence *expanded = pg_identity_pi_type(typing, context, pi, f, f,
		pg_binder(typing->graph), pg_binder(typing->graph), pg_binder(typing->graph));
	assert(expanded);
	struct pg_conversion conversion;
	assert(pg_conversion_init(&conversion, &work, pg_evidence_classifier(function_action),
		pg_evidence_subject(expanded)->core) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_EQUAL);
	f = pg_prove_conversion(typing, function_action, expanded, pg_conversion_certificate(&conversion));
	pg_conversion_destroy(&conversion);
	const struct pg_evidence *vx = pg_prove_variable(typing, context, x);
	const struct pg_evidence *px = pg_prove_reflexivity(typing, pg_prove_projection(typing, context, universe), vx);
	f = pg_prove_application(typing, pg_prove_application(typing, pg_prove_application(typing, f, vx), vx), px);
	const struct pg_evidence *fx = complete(&split, pg_synthesis_return(&split, context, f), PG_SYNTHESIS_DONE);
	/* RETURN is WHNF without normalizing its contained action. */
	fx = normalize(&split, context, fx);
	assert(pg_evidence_subject(fx)->core == pg_evidence_subject(px)->core);
	assert(pg_conversion_init(&conversion, &work, pg_evidence_classifier(fx), pg_evidence_classifier(px)) == 0);
	assert(pg_conversion_advance(&conversion, 100000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&conversion);
	terms = typing->graph->terms.count; proofs = typing->proofs.count;
	for (size_t i = 1; i < 5; ++i) assert(pg_synthesis_reflexivity(&split, context, pending_input(inputs[i - 1])) == inputs[i]);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	assert(!pg_synthesis_reflexivity(&split, context, pending_input(others[0])));
	assert(!pg_synthesis_reflexivity(&split, NULL, pending_input(inputs[0])));
	assert(!pg_synthesis_reflexivity(&split, universe, pending_input(inputs[0])));
	assert(!pg_synthesis_reflexivity(&split, context, pending_input(NULL)));
	complete(&split, pg_synthesis_reflexivity(&split, empty, pending_input(inputs[0])), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *bad = request(&split, scope, "answer := missing;");
	complete(&split, pg_synthesis_reflexivity(&split, context, pending_input(bad)), PG_SYNTHESIS_REJECTED);
	bad = request(&split, scope, "answer := (\\y : @ => y) :: @;");
	complete(&split, pg_synthesis_reflexivity(&split, context, pending_input(bad)), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *type = request(&split, scope, "answer := x -> x;");
	complete(&split, pg_synthesis_reflexivity(&split, context, pending_input(type)), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_synthesis_job *value = request(&split, scope, "answer := @;");
	const struct pg_evidence *universe_action = complete(&split,
		pg_synthesis_reflexivity(&split, context, pending_input(value)), PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(universe_action) == PG_JUDGEMENT_VALUE);
	struct pg_synthesis_job *library = program(&split, scope, "alias := x;");
	complete(&split, pg_synthesis_reflexivity(&split, context, pending_input(library)), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_typing foreign;
	assert(pg_typing_init(&foreign, typing->graph) == 0);
	struct pg_synthesis_job *root_value = request(&split, pg_synthesis_root(&split), "answer := @;");
	assert(!pg_synthesis_reflexivity(&split, pg_prove_empty_context(&foreign), pending_input(root_value)));
	pg_typing_destroy(&foreign);
	struct pg_synthesis_job *cycle = program(&split, scope, "{{ a := b; b := a; }}.a;");
	struct pg_synthesis_job *cycle_action = pg_synthesis_reflexivity(&split, context, pending_input(cycle));
	pg_synthesis_advance(&split, 1000);
	assert(pg_synthesis_status(cycle_action) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_cycle(cycle_action));
	assert(!pg_synthesis_result(cycle_action));
	const struct pg_evidence *sigma = pg_prove_substitution(typing, context, context, 1, &vx);
	const struct pg_evidence *family_action = complete(&split,
		pg_synthesis_family_action(&split, pending_input(function), sigma, sigma, 1, (struct pg_synthesis_input[]){checked_input(px)}), PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(family_action) == PG_JUDGEMENT_COMPUTATION);
	same_judgement(family_action, pg_prove_family_action(typing, pi,
		pg_synthesis_result(function), sigma, sigma, 1, &px));
	same_judgement(complete(&split, pg_synthesis_family_action(&split, pending_input(function), sigma, sigma, 0, NULL), PG_SYNTHESIS_DONE),
		pg_prove_family_action(typing, pi, pg_synthesis_result(function), sigma, sigma, 0, NULL));
	complete(&split, pg_synthesis_family_action(&split, pending_input(bad), sigma, sigma, 1, (struct pg_synthesis_input[]){checked_input(px)}), PG_SYNTHESIS_REJECTED);
	complete(&split, pg_synthesis_family_action(&split, pending_input(type), sigma, sigma, 1, (struct pg_synthesis_input[]){checked_input(px)}), PG_SYNTHESIS_UNSUPPORTED);
	assert(pg_evidence_judgement(complete(&split,
		pg_synthesis_family_action(&split, pending_input(value), sigma, sigma, 1, (struct pg_synthesis_input[]){checked_input(px)}), PG_SYNTHESIS_DONE)) == PG_JUDGEMENT_VALUE);
	struct pg_synthesis_job *family_cycle = pg_synthesis_family_action(&split, pending_input(cycle), sigma, sigma, 1, (struct pg_synthesis_input[]){checked_input(px)});
	pg_synthesis_advance(&split, 1000);
	assert(pg_synthesis_status(family_cycle) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(family_cycle));
	struct pg_synthesis_job *path_cycle = pg_synthesis_family_action(&split, pending_input(function), sigma, sigma, 1, (struct pg_synthesis_input[]){pending_input(cycle)});
	pg_synthesis_advance(&split, 1000);
	assert(pg_synthesis_status(path_cycle) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(path_cycle));
	assert(!pg_synthesis_result(path_cycle));
	uint64_t idle_steps = split.steps;
	pg_synthesis_advance(&split, 1000);
	assert(split.steps == idle_steps);
	complete(&split, pg_synthesis_family_action(&split, pending_input(function), sigma, sigma, 1, (struct pg_synthesis_input[]){pending_input(bad)}), PG_SYNTHESIS_REJECTED);
	complete(&split, pg_synthesis_family_action(&split, pending_input(function), sigma, sigma, 1, (struct pg_synthesis_input[]){pending_input(library)}), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&split);
	pg_synthesis_destroy(&whole);
	pg_whnf_work_destroy(&work);
}

static void normalization_jobs(struct pg_typing *typing,
	const struct pg_evidence *context, const struct pg_evidence *source, const struct pg_evidence *value)
{
	struct pg_whnf_work work;
	struct pg_synthesis split, whole;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&split, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	assert(pg_synthesis_init(&whole, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	struct pg_synthesis_job *job = pg_synthesis_normalize(&split, context, source);
	assert(job && pg_synthesis_normalize(&split, context, source) == job);
	assert(pg_synthesis_work_role(job)->size == 2 * sizeof(void *));
	assert(pg_synthesis_status(job) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(job));
	struct pg_whnf_job *computation = pg_whnf_request(&work, &pg_pure_policy, pg_evidence_subject(source)->core);
	assert(!pg_whnf_certificate(computation));
	assert(!pg_prove_normalization(typing, source, pg_whnf_certificate(computation)));
	const struct pg_evidence *answer = complete(&split, job, PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(answer) == PG_PURE_NORMALIZATION);
	assert(pg_evidence_premise(answer, 0) == source);
	assert(pg_evidence_classifier(answer) == pg_evidence_classifier(source));
	assert(pg_evidence_judgement(answer) == pg_evidence_judgement(source));
	assert(pg_evidence_subject(answer)->core == pg_evidence_subject(pg_prove_return(typing, value))->core);
	const struct pg_reduction_certificate *certificate = pg_whnf_certificate(computation);
	assert(certificate && certificate == pg_evidence_normalization(answer));
	assert(pg_reduction_source(certificate) == pg_evidence_subject(source)->core);
	assert(pg_reduction_target(certificate) == pg_evidence_subject(answer)->core);
	assert(!pg_evidence_conversion(answer));
	assert(pg_prove_normalization(typing, source, certificate) == answer);
	assert(pg_prove_classifier(typing, context, answer));
	assert(!pg_prove_return_value(typing, source));
	const struct pg_evidence *content_value = complete(&split,
		pg_synthesis_return(&split, context, answer), PG_SYNTHESIS_DONE);
	same_judgement(content_value, value);
	struct pg_typed_query *input = pg_typed_input_request(typing, answer, 0);
	while (!pg_typed_query_advance(input, 1)) assert(pg_typed_query_steps(input) < 10000);
	assert(pg_typed_query_result(input) == content_value);
	assert(!pg_prove_thunk_computation(typing, answer));
	uint64_t steps = pg_whnf_steps(computation);
	struct pg_synthesis_job *second = pg_synthesis_normalize(&whole, context, source);
	pg_synthesis_advance(&whole, 1000);
	assert(pg_synthesis_result(second) == answer && pg_whnf_steps(computation) == steps);
	const struct pg_evidence *type = pg_prove_classifier(typing, context, value);
	const struct pg_evidence *extended = pg_prove_context_extension(typing, context, pg_binder(typing->graph), type);
	const struct pg_evidence *projected = pg_prove_projection(typing, extended, source);
	const struct pg_evidence *other = complete(&split,
		pg_synthesis_normalize(&split, extended, projected), PG_SYNTHESIS_DONE);
	assert(other != answer && pg_evidence_context(other) == pg_evidence_context(extended));
	assert(pg_evidence_normalization(other) == certificate && pg_whnf_steps(computation) == steps);
	const struct pg_evidence *projected_answer = pg_prove_projection(typing, extended, answer);
	const struct pg_evidence *projected_type = pg_prove_projection(typing, extended,
		pg_prove_classifier(typing, context, answer));
	const struct pg_evidence *recoveries[] = {
		pg_prove_classifier(typing, extended, projected_answer),
		pg_prove_classifier(typing, extended, other)
	};
	for (size_t i = 0; i < 2; ++i) {
		assert(recoveries[i] && pg_evidence_context(recoveries[i]) == pg_evidence_context(extended));
		assert(pg_evidence_judgement(recoveries[i]) == pg_evidence_judgement(projected_type));
		assert(pg_alpha_equal(pg_evidence_subject(recoveries[i])->core,
			pg_evidence_subject(projected_type)->core) == 1);
	}
	assert(!pg_synthesis_normalize(&split, context, projected));
	assert(!pg_synthesis_normalize(&split, context, context));
	assert(complete(&split, pg_synthesis_normalize(&split, context, value), PG_SYNTHESIS_DONE) == value);
	const struct pg_evidence *acted = pg_prove_reflexivity(typing,
		pg_prove_classifier(typing, context, source), source);
	const struct pg_evidence *action_answer = complete(&split,
		pg_synthesis_normalize(&split, context, acted), PG_SYNTHESIS_DONE);
	assert(action_answer && pg_evidence_normalization(action_answer));
	assert(pg_evidence_classifier(action_answer) == pg_evidence_classifier(acted));
	const struct pg_evidence *formation = pg_prove_classifier(typing, context, acted);
	const struct pg_evidence *normalized_type = complete(&split,
		pg_synthesis_normalize(&split, context, formation), PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(normalized_type) == PG_JUDGEMENT_COMPUTATION_TYPE);
	assert(pg_evidence_classifier(normalized_type) == pg_evidence_classifier(formation));
	const struct pg_term *content;
	assert(total_return_type_view(pg_evidence_subject(normalized_type)->core, &content));
	static const struct pg_eval_policy foreign_policy = {arbitrary_policy};
	struct pg_whnf_job *foreign = pg_whnf_request(&work, &foreign_policy, pg_evidence_subject(source)->core);
	assert(pg_whnf_advance(foreign, 10000) == PG_EVAL_WHNF);
	assert(pg_whnf_certificate(foreign));
	assert(!pg_prove_normalization(typing, source, pg_whnf_certificate(foreign)));
	/* Equal by beta expansion is not directed reduction from a typed value. */
	const struct pg_term *bad = pg_application(typing->graph,
		pg_lambda(typing->graph, pg_binder(typing->graph), pg_evidence_subject(value)->core),
		pg_reference(typing->graph, pg_binder(typing->graph)));
	struct pg_conversion comparison;
	assert(pg_conversion_init(&comparison, &work, pg_evidence_subject(value)->core, bad) == 0);
	assert(pg_conversion_advance(&comparison, 10000) == PG_CONVERSION_EQUAL);
	pg_conversion_destroy(&comparison);
	struct pg_whnf_job *expansion = pg_whnf_request(&work, &pg_pure_policy, bad);
	assert(pg_whnf_advance(expansion, 10000) == PG_EVAL_WHNF);
	assert(!pg_prove_normalization(typing, value, pg_whnf_certificate(expansion)));
	struct pg_typing foreign_typing;
	assert(pg_typing_init(&foreign_typing, typing->graph) == 0);
	assert(!pg_prove_normalization(&foreign_typing, source, certificate));
	pg_typing_destroy(&foreign_typing);
	/* Same erased FORCE/THUNK identity, different annotated function domains. */
	const struct pg_evidence *domains[] = {type, pg_prove_universe(typing, context, 0)};
	const struct pg_evidence *typed_sources[2], *typed_answers[2];
	const struct pg_object *z = pg_binder(typing->graph);
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *local = pg_prove_context_extension(typing, context, z, domains[i]);
		const struct pg_evidence *body = pg_prove_return(typing, pg_prove_variable(typing, local, z));
		const struct pg_evidence *pi = pg_prove_pi(typing, local,
			pg_prove_classifier(typing, local, body));
		typed_sources[i] = pg_prove_force(typing,
			pg_prove_thunk(typing, pg_prove_lambda(typing, pi, body)));
		typed_answers[i] = complete(&split, pg_synthesis_normalize(&split, context, typed_sources[i]), PG_SYNTHESIS_DONE);
		assert(pg_evidence_classifier(typed_answers[i]) == pg_evidence_classifier(typed_sources[i]));
		assert(pg_evidence_premise(typed_answers[i], 0) == typed_sources[i]);
	}
	assert(pg_evidence_subject(typed_sources[0])->core == pg_evidence_subject(typed_sources[1])->core);
	assert(pg_evidence_subject(typed_answers[0])->core == pg_evidence_subject(typed_answers[1])->core);
	assert(pg_evidence_normalization(typed_answers[0]) == pg_evidence_normalization(typed_answers[1]));
	assert(pg_evidence_classifier(typed_answers[0]) != pg_evidence_classifier(typed_answers[1]));
	/* NF traverses suspended computations; WHNF preserves their outer value. */
	const struct pg_evidence *suspended = pg_prove_thunk(typing, source);
	const struct pg_evidence *expected = pg_prove_thunk(typing,
		pg_prove_return(typing, value));
	assert(complete(&split, pg_synthesis_normalize(&split, context, suspended), PG_SYNTHESIS_DONE) == suspended);
	struct pg_synthesis_job *nf = pg_synthesis_nf(&split, context, suspended);
	struct pg_nf_job *nf_core = pg_nf_request(&work, &pg_pure_policy, pg_evidence_subject(suspended)->core);
	assert(nf && nf != pg_synthesis_normalize(&split, context, suspended));
	assert(pg_synthesis_nf(&split, context, suspended) == nf);
	assert(!pg_synthesis_result(nf) && !pg_nf_certificate(nf_core) && pg_nf_steps(nf_core) == 0);
	const struct pg_evidence *nf_answer = complete(&split, nf, PG_SYNTHESIS_DONE);
	const struct pg_reduction_certificate *nf_certificate = pg_nf_certificate(nf_core);
	assert(nf_certificate && pg_evidence_normalization(nf_answer) == nf_certificate);
	assert(pg_evidence_subject(nf_answer)->core == pg_evidence_subject(expected)->core);
	assert(pg_evidence_classifier(nf_answer) == pg_evidence_classifier(suspended));
	assert(pg_evidence_rule(nf_answer) == PG_PURE_NORMALIZATION);
	assert(pg_evidence_premise(nf_answer, 0) == suspended);
	assert(pg_reduction_source(nf_certificate) == pg_evidence_subject(suspended)->core);
	assert(pg_reduction_target(nf_certificate) == pg_evidence_subject(nf_answer)->core);
	assert(pg_reduction_policy(nf_certificate) == &pg_pure_policy);
	assert(pg_prove_normalization(typing, suspended, nf_certificate) == nf_answer);
	assert(!pg_prove_normalization(typing, value, nf_certificate));
	steps = pg_nf_steps(nf_core);
	second = pg_synthesis_nf(&whole, context, suspended);
	pg_synthesis_advance(&whole, 10000);
	assert(pg_synthesis_result(second) == nf_answer && pg_nf_steps(nf_core) == steps);
	const struct pg_evidence *nf_projected = pg_prove_projection(typing, extended, suspended);
	const struct pg_evidence *nf_other = complete(&split,
		pg_synthesis_nf(&split, extended, nf_projected), PG_SYNTHESIS_DONE);
	assert(nf_other != nf_answer && pg_evidence_context(nf_other) == pg_evidence_context(extended));
	assert(pg_evidence_normalization(nf_other) == nf_certificate && pg_nf_steps(nf_core) == steps);
	assert(pg_typing_init(&foreign_typing, typing->graph) == 0);
	assert(!pg_prove_normalization(&foreign_typing, suspended, nf_certificate));
	pg_typing_destroy(&foreign_typing);
	assert(!pg_synthesis_nf(&split, context, projected));
	assert(!pg_synthesis_nf(&split, context, context));
	struct pg_nf_job *beta_nf = pg_nf_request(&work, &pg_beta_policy, pg_evidence_subject(suspended)->core);
	assert(pg_nf_advance(beta_nf, 10000) == PG_NF_DONE);
	assert(!pg_prove_normalization(typing, suspended, pg_nf_certificate(beta_nf)));
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *local = pg_prove_context_extension(typing, context, z, domains[i]);
		const struct pg_evidence *body = pg_prove_return(typing, pg_prove_variable(typing, local, z));
		const struct pg_evidence *pi = pg_prove_pi(typing, local,
			pg_prove_classifier(typing, local, body));
		body = pg_prove_force(typing, pg_prove_thunk(typing, body));
		typed_sources[i] = pg_prove_lambda(typing, pi, body);
		assert(complete(&split, pg_synthesis_normalize(&split, context, typed_sources[i]), PG_SYNTHESIS_DONE) == typed_sources[i]);
		typed_answers[i] = complete(&split, pg_synthesis_nf(&split, context, typed_sources[i]), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(typed_answers[i])->core != pg_evidence_subject(typed_sources[i])->core);
		assert(pg_evidence_classifier(typed_answers[i]) == pg_evidence_classifier(typed_sources[i]));
		assert(pg_evidence_premise(typed_answers[i], 0) == typed_sources[i]);
		assert(pg_prove_classifier(typing, context, typed_answers[i]));
	}
	assert(pg_evidence_subject(typed_sources[0])->core == pg_evidence_subject(typed_sources[1])->core);
	assert(pg_evidence_normalization(typed_answers[0]) == pg_evidence_normalization(typed_answers[1]));
	assert(pg_evidence_classifier(typed_answers[0]) != pg_evidence_classifier(typed_answers[1]));
	pg_synthesis_destroy(&whole);
	pg_synthesis_destroy(&split);
	pg_whnf_work_destroy(&work);
	assert(pg_evidence_normalization(answer) == certificate);
	assert(pg_reduction_target(certificate) == pg_evidence_subject(answer)->core);
	assert(pg_prove_normalization(typing, source, certificate) == answer);
	assert(pg_prove_normalization(typing, suspended, nf_certificate) == nf_answer);
}

static void identity_contents(struct pg_typing *typing,
	struct pg_whnf_work *normalization, const struct pg_evidence *context,
	const struct pg_evidence *source, const struct pg_evidence *value,
	const struct pg_evidence *substitution)
{
	struct pg_synthesis split, whole;
	assert(pg_synthesis_init(&split, typing, normalization, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	assert(pg_synthesis_init(&whole, typing, normalization, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_evidence *source_type = pg_prove_classifier(typing, context, source);
	const struct pg_evidence *acted = pg_prove_reflexivity(typing, source_type, source);
	assert(acted);
	struct pg_synthesis_job *source_job = pg_synthesis_return(&split, context, source);
	struct pg_synthesis_job *acted_job = pg_synthesis_return(&split, context, acted);
	assert(acted_job && !pg_synthesis_result(acted_job));
	wait_on(&split, acted_job, pg_synthesis_normalize(&split, context, acted));
	const struct pg_evidence *answer = complete(&split, acted_job, PG_SYNTHESIS_DONE);
	const struct pg_term *expected = pg_identity_action(typing->graph, pg_evidence_subject(value)->core);
	assert(pg_evidence_subject(answer)->core == expected);
	assert(pg_evidence_rule(answer) == PG_RETURN_VALUE);
	assert(pg_evidence_rule(pg_evidence_premise(answer, 0)) == PG_TYPE_CONVERSION);
	assert(!pg_evidence_retained_premise_count(answer));
	complete(&split, source_job, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_return(&split, context, acted) == acted_job);
	struct pg_synthesis_job *whole_source = pg_synthesis_return(&whole, context, source);
	struct pg_synthesis_job *whole_action = pg_synthesis_return(&whole, context, acted);
	pg_synthesis_advance(&whole, 1000);
	assert(pg_synthesis_status(whole_source) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(whole_action) == PG_SYNTHESIS_DONE);
	same_judgement(pg_synthesis_result(whole_action), answer);
	/* The second scheduler shares already accepted reindex/conversion work;
	 * equal answers, not equal cold-start costs, are the invariant here. */
	assert(whole.steps <= split.steps);
	pg_synthesis_destroy(&whole);
	for (size_t dimension = 1; dimension < 4; ++dimension) {
		acted = pg_prove_reflexivity(typing,
			pg_prove_classifier(typing, context, acted), acted);
		expected = pg_identity_action(typing->graph, expected);
		answer = complete(&split, pg_synthesis_return(&split, context, acted), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(answer)->core == expected);
		const struct pg_evidence *type = pg_prove_classifier(typing, context, answer);
		const struct pg_evidence *return_type = pg_prove_computation_type(typing, PG_TOTALITY_TOTAL,
			pg_effect_row(typing->graph, 0, NULL), type);
		struct pg_conversion conversion;
		assert(pg_conversion_init(&conversion, normalization, pg_evidence_classifier(acted),
			pg_evidence_subject(return_type)->core) == 0);
		while (pg_conversion_advance(&conversion, 1) == PG_CONVERSION_PENDING)
			assert(pg_conversion_steps(&conversion) < 10000);
		assert(pg_conversion_status(&conversion) == PG_CONVERSION_EQUAL);
		const struct pg_evidence *converted = pg_prove_conversion(typing, acted, return_type,
			pg_conversion_certificate(&conversion));
		pg_conversion_destroy(&conversion);
		assert(converted);
		same_judgement(complete(&split, pg_synthesis_return(&split, context, converted), PG_SYNTHESIS_DONE), answer);
	}
	const struct pg_evidence *moved = pg_prove_reindex(typing, substitution, acted);
	assert(moved);
	const struct pg_evidence *moved_answer = complete(&split,
		pg_synthesis_return(&split, context, moved), PG_SYNTHESIS_DONE);
	same_judgement(moved_answer, pg_prove_reindex(typing, substitution, answer));
	const struct pg_evidence *extension = pg_prove_context_extension(typing, context,
		pg_binder(typing->graph), pg_prove_classifier(typing, context, value));
	const struct pg_evidence *projected = pg_prove_projection(typing, extension, acted);
	same_judgement(complete(&split, pg_synthesis_return(&split, extension, projected), PG_SYNTHESIS_DONE),
		pg_prove_projection(typing, extension, answer));
	const struct pg_evidence *new_value = pg_prove_variable(typing, extension,
		pg_evidence_context(extension)->binder);
	const struct pg_evidence *changed_images[] = {
		pg_prove_variable(typing, extension, pg_evidence_context(context)->parent->binder), new_value
	};
	const struct pg_evidence *changed = pg_prove_substitution(typing, context, extension, 2, changed_images);
	assert(changed);
	const struct pg_evidence *changed_action = pg_prove_reindex(typing, changed, acted);
	const struct pg_evidence *changed_answer = complete(&split,
		pg_synthesis_return(&split, extension, changed_action), PG_SYNTHESIS_DONE);
	same_judgement(changed_answer, pg_prove_reindex(typing, changed, answer));
	expected = pg_evidence_subject(new_value)->core;
	for (size_t dimension = 0; dimension < 4; ++dimension)
		expected = pg_identity_action(typing->graph, expected);
	assert(pg_evidence_subject(changed_answer)->core == expected);
	pg_synthesis_destroy(&split);

	/* Extracting acted THUNK code must not execute its beta-redex source. */
	assert(pg_synthesis_init(&split, typing, normalization, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_evidence *quoted = pg_prove_thunk(typing, source);
	const struct pg_evidence *quoted_type = pg_prove_classifier(typing, context, quoted);
	const struct pg_evidence *quoted_action = pg_prove_reflexivity(typing, quoted_type, quoted);
	struct pg_synthesis_job *unthunk = pg_synthesis_unthunk(&split, context, quoted_action);
	pg_synthesis_advance(&split, 0);
	assert(!pg_synthesis_result(unthunk));
	const struct pg_evidence *code = complete(&split, unthunk, PG_SYNTHESIS_DONE);
	const struct pg_evidence *source_action = pg_prove_reflexivity(typing, source_type, source);
	assert(pg_evidence_subject(code)->core == pg_evidence_subject(source_action)->core);
	/* U observation retains FORCE(THUNK source) in the classifier. It is
	 * convertible to source, but is not a structurally identical endpoint. */
	struct pg_conversion code_type;
	assert(pg_conversion_init(&code_type, normalization, pg_evidence_classifier(code),
		pg_evidence_classifier(source_action)) == 0);
	assert(pg_conversion_advance(&code_type, 10000) == PG_CONVERSION_EQUAL);
	same_judgement(pg_prove_conversion(typing, code,
		pg_prove_classifier(typing, context, source_action),
		pg_conversion_certificate(&code_type)), source_action);
	pg_conversion_destroy(&code_type);
	assert(pg_evidence_rule(code) == PG_THUNK_COMPUTATION);
	assert(!pg_evidence_retained_premise_count(code));
	assert(!pg_synthesis_return(&split, context, quoted_action));
	assert(!pg_synthesis_unthunk(&split, context, code));
	pg_synthesis_destroy(&split);
}

static const struct pg_syntax *expression_syntax(struct pg_graph *graph, const char *source)
{
	struct pg_parser parser;
	struct pg_definition definition;
	pg_parser_init(&parser, graph, source, strlen(source));
	assert(pg_parser_next(&parser, &definition) == 1);
	const struct pg_syntax *syntax = definition.expression;
	assert(pg_parser_next(&parser, &definition) == 0);
	return syntax;
}

struct binding_sample {
	const struct pg_syntax *syntax;
	size_t count;
	const struct pg_object *binders[2];
};

static int sample_binding(void *owner, const struct pg_source_binding *input)
{
	struct binding_sample *sample = owner;
	if (input->syntax != sample->syntax) return 0;
	assert(input->slot < 2 && !sample->binders[input->slot]);
	sample->binders[input->slot] = input->binder;
	++sample->count;
	return 0;
}

static void block_allocations(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_syntax *syntax = expression_syntax(typing->graph, "r:={x:=@; y:=x; x;};");
	assert(syntax->kind == PG_SYNTAX_BLOCK && syntax->item_count == 3);
	const struct pg_object *binders[] = {pg_binder(typing->graph), pg_binder(typing->graph)};
	size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count;
	for (size_t i = 0; i < 2; ++i) {
		struct pg_source_binding input = {.syntax = syntax, .slot = i,
			.scope_count = i, .scope = binders, .binder = binders[i]};
		const struct pg_source_binding *binding = pg_synthesis_source_binding(&synthesis, &input);
		assert(binding && pg_synthesis_source_binding(&synthesis, &input) == binding);
		input.binder = pg_binder(typing->graph);
		assert(!pg_synthesis_source_binding(&synthesis, &input));
	}
	assert(!pg_synthesis_source_binding(&synthesis, &(struct pg_source_binding){.syntax = syntax, .slot = 2}));
	assert(!pg_synthesis_source_binding(&synthesis, &(struct pg_source_binding){.syntax = syntax, .slot = 3}));
	assert(synthesis.jobs.count == jobs && typing->proofs.count == proofs && !synthesis.steps);
	struct pg_synthesis_job *block = pg_synthesis_request(&synthesis, root, syntax);
	pg_synthesis_advance(&synthesis, 0);
	assert(!pg_synthesis_result(block) && !synthesis.steps);
	complete(&synthesis, block, PG_SYNTHESIS_DONE);
	for (size_t i = 0; i < 2; ++i)
		assert(pg_synthesis_block_scope(block, i + 1)->binder == binders[i]);
	assert(synthesis.source_bindings.count == 2);
	const struct pg_object *outer = pg_binder(typing->graph);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *extension = pg_prove_context_extension(typing, empty, outer,
		pg_prove_universe(typing, empty, 0));
	const struct pg_source_scope *inner = pg_synthesis_bind(&synthesis, root,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "outer", .length = 5}, outer, checked_input(extension));
	struct pg_synthesis_job *nested = pg_synthesis_request(&synthesis, inner, syntax);
	complete(&synthesis, nested, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_block_scope(nested, 1)->binder != binders[0]);
	assert(pg_synthesis_block_scope(nested, 2)->binder != binders[1]);
	assert(synthesis.source_bindings.count == 4);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("block allocations: inert lexical addresses, exact binder reuse, invalid slots and nested capture isolation passed");
}

static void application_allocations(struct pg_synthesis *synthesis,
	const struct pg_source_scope *scope, const struct pg_evidence *function,
	const struct pg_evidence *computation)
{
	struct pg_graph *graph = synthesis->typing->graph;
	const struct pg_context *prefix = pg_evidence_context(computation);
	size_t prefix_count;
	assert(!pg_context_extension_size(prefix, NULL, &prefix_count) && prefix_count);
	const struct pg_object **binders = pg_alloc(graph, prefix_count * sizeof(*binders));
	assert(binders);
	for (size_t i = 0; i < prefix_count; ++i, prefix = prefix->parent) binders[i] = prefix->binder;
	scope = pg_synthesis_name(synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "m", .length = 1}, (struct pg_synthesis_input){.checked = computation});
	const struct pg_syntax *shared = expression_syntax(graph, "r:=f m;");
	const struct pg_object *first_binding = NULL;
	for (unsigned count = 1; count <= 2; ++count) {
		const struct pg_evidence *callee = count == 1 ? function : pg_prove_return(synthesis->typing,
			pg_prove_thunk(synthesis->typing, function));
		const struct pg_source_scope *named = pg_synthesis_name(synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "f", .length = 1}, (struct pg_synthesis_input){.checked = callee});
		assert(named);
		const struct pg_object *allocated[] = {pg_binder(graph), pg_binder(graph)};
		const struct pg_term *core = NULL;
		for (unsigned mode = 0; mode < 2; ++mode) {
			const struct pg_syntax *syntax = expression_syntax(graph, "r:=f m;");
			struct pg_synthesis_job *job = mode ? pg_synthesis_request(synthesis, named, syntax) : NULL;
			size_t jobs = synthesis->jobs.count, proofs = synthesis->typing->proofs.count;
			uint64_t steps = synthesis->steps;
			for (size_t i = 0; i < count; ++i) {
				struct pg_source_binding input = {syntax, prefix_count, i, binders, allocated[i], NULL};
				const struct pg_source_binding *binding = pg_synthesis_source_binding(synthesis, &input);
				assert(binding && pg_synthesis_source_binding(synthesis, &input) == binding);
				input.binder = pg_binder(graph);
				assert(!pg_synthesis_source_binding(synthesis, &input));
				input.binder = binders[0];
				assert(!pg_synthesis_source_binding(synthesis, &input));
			}
			assert(synthesis->steps == steps && synthesis->jobs.count == jobs && synthesis->typing->proofs.count == proofs);
			if (!job) job = pg_synthesis_request(synthesis, named, syntax);
			const struct pg_evidence *result = complete(synthesis, job, PG_SYNTHESIS_DONE);
			if (core) assert(core == pg_evidence_subject(result)->core);
			core = pg_evidence_subject(result)->core;
			struct binding_sample seeded = {.syntax = syntax};
			assert(!pg_synthesis_visit_source_bindings(synthesis, sample_binding, &seeded) && seeded.count == count);
			for (size_t i = 0; i < count; ++i) assert(seeded.binders[i] == allocated[i]);
			struct pg_source_binding conflict = {syntax, prefix_count, 0, binders, pg_binder(graph), NULL};
			assert(!pg_synthesis_source_binding(synthesis, &conflict));
		}
		/* One source address can be checked with different callee classifiers.
		 * Share symbols, not result types or a fixed elaboration arity. */
		complete(synthesis, pg_synthesis_request(synthesis, named, shared), PG_SYNTHESIS_DONE);
		struct binding_sample sample = {.syntax = shared};
		assert(!pg_synthesis_visit_source_bindings(synthesis, sample_binding, &sample));
		assert(sample.count == count);
		if (first_binding) assert(first_binding == sample.binders[0]);
		else first_binding = sample.binders[0];
	}
	puts("application allocations: inert symbol registration, exact Core reuse, capture/conflict rejection and inferred arity passed");
}

static int count_nonbinding_origins(void *owner, struct pg_synthesis_job *job)
{
	assert(!pg_synthesis_binding_binder(job));
	++*(size_t *)owner;
	return 0;
}

static void telescope_consumer_step(struct pg_synthesis *synthesis, struct pg_synthesis_job *job)
{
	struct pg_synthesis_job *telescope = (void *)job->inputs[0];
	if (job->input_count == 1) {
		if (pg_synthesis_await_preparation(synthesis, job, telescope, NULL)) return;
		assert(pg_synthesis_telescope_body(telescope));
	} else {
		if (pg_synthesis_await(synthesis, job, telescope)) return;
		assert(pg_synthesis_result(telescope));
	}
	pg_synthesis_finish(synthesis, job, PG_SYNTHESIS_DONE);
}

static void source_telescopes(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	/* One syntax node can be reused below its own lexical binding. Its nested
	 * use must shadow, not capture or redeclare the same binder in a context. */
	const struct pg_syntax *reused = expression_syntax(typing->graph, "f:=\\x:@=>x;");
	struct pg_synthesis_job *outer = pg_synthesis_binding(&synthesis, root, reused);
	assert(outer && pg_synthesis_work_role(outer)->size == 2 * sizeof(void *));
	struct pg_source_binding address = {.syntax = reused};
	const struct pg_source_binding *allocated = pg_synthesis_source_binding(&synthesis, &address);
	assert(allocated && allocated->binder == pg_synthesis_binding_binder(outer));
	assert(!allocated->scope);
	address.slot = 1;
	assert(!pg_synthesis_source_binding(&synthesis, &address));
	address.slot = 0; address.syntax = reused->right;
	assert(!pg_synthesis_source_binding(&synthesis, &address));
	const struct pg_source_scope *outer_scope = pg_synthesis_binding_scope(outer);
	assert(outer_scope && outer_scope->binder == pg_synthesis_binding_binder(outer));
	struct pg_synthesis_job *inner = pg_synthesis_binding(&synthesis, outer_scope, reused);
	assert(inner && pg_synthesis_binding_binder(inner) != pg_synthesis_binding_binder(outer));
	size_t allocation_count = synthesis.source_bindings.count;
	const struct pg_source_binding *inner_address = pg_synthesis_source_binding(&synthesis,
		&(struct pg_source_binding){.syntax = reused, .scope_count = 1, .scope = &allocated->binder});
	assert(inner_address && inner_address->binder == pg_synthesis_binding_binder(inner));
	assert(!inner_address->scope && inner_address->scope_count == 1);
	struct pg_source_binding_cursor cursor = pg_synthesis_source_binding_scope(inner_address);
	const struct pg_object *enclosing;
	assert(pg_synthesis_source_binding_next(&cursor, &enclosing) && enclosing == allocated->binder);
	assert(!pg_synthesis_source_binding_next(&cursor, &enclosing));
	assert(synthesis.source_bindings.count == allocation_count);
	struct pg_source_binding borrowed = *inner_address;
	borrowed.scope_count = 2;
	assert(!pg_synthesis_source_binding(&synthesis, &borrowed));
	borrowed.scope_count = 1; borrowed.scope = &allocated->binder;
	assert(pg_synthesis_source_binding(&synthesis, &borrowed) == inner_address);
	borrowed.scope = NULL;
	assert(!pg_synthesis_source_binding(&synthesis, &borrowed));
	assert(pg_synthesis_source_binding(&synthesis, inner_address) == inner_address);
	struct pg_synthesis other;
	assert(!pg_synthesis_init(&other, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_source_binding(&other, inner_address));
	assert(!pg_synthesis_source_binder(&other, outer_scope, reused, 0, NULL));
	pg_synthesis_destroy(&other);
	/* An owner stamp on caller storage is not canonical ancestry identity. */
	struct pg_source_scope caller = *outer_scope;
	caller.binder = pg_binder(typing->graph);
	const struct pg_object *caller_binder = caller.binder;
	const struct pg_syntax *caller_syntax = expression_syntax(typing->graph, "caller:=\\T:@=>T;");
	const struct pg_object *caller_symbol = pg_synthesis_source_binder(&synthesis, &caller, caller_syntax, 0, NULL);
	const struct pg_source_binding *caller_address = pg_synthesis_source_binding(&synthesis,
		&(struct pg_source_binding){.syntax = caller_syntax, .scope_count = 1, .scope = &caller_binder});
	assert(caller_address && caller_address->binder == caller_symbol && caller_address->scope);
	const struct pg_source_scope *head = pg_synthesis_intern_scope(&synthesis,
		(struct pg_source_scope){.parent = &caller, .context = caller.context, .binder = pg_binder(typing->graph)});
	assert(head && head->parent == &caller);
	const struct pg_object *head_scope[] = {head->binder, caller_binder};
	const struct pg_object *head_symbol = pg_synthesis_source_binder(&synthesis, head, caller_syntax, 0, NULL);
	const struct pg_source_binding *head_address = pg_synthesis_source_binding(&synthesis,
		&(struct pg_source_binding){.syntax = caller_syntax, .scope_count = 2, .scope = head_scope});
	assert(head_address && head_address->binder == head_symbol && head_address->scope);
	caller.binder = pg_binder(typing->graph); caller.parent = NULL;
	cursor = pg_synthesis_source_binding_scope(caller_address);
	assert(pg_synthesis_source_binding_next(&cursor, &enclosing) && enclosing == caller_binder);
	assert(!pg_synthesis_source_binding_next(&cursor, &enclosing));
	cursor = pg_synthesis_source_binding_scope(head_address);
	assert(pg_synthesis_source_binding_next(&cursor, &enclosing) && enclosing == head_scope[0]);
	assert(pg_synthesis_source_binding_next(&cursor, &enclosing) && enclosing == head_scope[1]);
	assert(!pg_synthesis_source_binding_next(&cursor, &enclosing));
	/* Wire/caller scratch cannot be borrowed; raw-first and native-first keys
	 * still share the exact allocation without merging lexical names. */
	const struct pg_syntax *fresh = expression_syntax(typing->graph, "f:=\\x:@=>x;");
	const struct pg_object *scratch[] = {allocated->binder};
	struct pg_source_binding raw = {.syntax = fresh, .scope = scratch, .scope_count = 1};
	const struct pg_source_binding *copied = pg_synthesis_source_binding(&synthesis, &raw);
	assert(copied && copied->scope != scratch);
	scratch[0] = copied->binder;
	cursor = pg_synthesis_source_binding_scope(copied);
	assert(pg_synthesis_source_binding_next(&cursor, &enclosing) && enclosing == allocated->binder);
	assert(!pg_synthesis_source_binding_next(&cursor, &enclosing));
	assert(pg_synthesis_source_binder(&synthesis, outer_scope, fresh, 0, NULL) == copied->binder);
	const struct pg_source_scope *inner_scope = pg_synthesis_binding_scope(inner);
	const struct pg_evidence *outer_context = complete(&synthesis, outer, PG_SYNTHESIS_DONE);
	const struct pg_evidence *inner_context = complete(&synthesis, inner, PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(inner_context)->parent == pg_evidence_context(outer_context));
	const struct pg_evidence *nested = complete(&synthesis,
		pg_synthesis_request(&synthesis, inner_scope, reused->right), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(nested)->core == pg_reference(typing->graph, pg_synthesis_binding_binder(inner)));
	assert(pg_synthesis_binding(&synthesis, root, reused) == outer);
	assert(pg_synthesis_binding(&synthesis, outer_scope, reused) == inner);
	const char *sources[] = {"f:=\\A:@ => \\x:A => x;", "f:=(A:@)->(x:A)->A;",
		"f:=\\A:@ => \\x:((\\T:@ => T) A) => x;"};
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		const struct pg_syntax *syntax = expression_syntax(typing->graph, sources[i]);
		for (size_t expression_first = 0; expression_first < 2; ++expression_first) {
			struct pg_synthesis_job *expression = NULL;
			if (expression_first) {
				syntax = expression_syntax(typing->graph, sources[i]);
				expression = pg_synthesis_request(&synthesis, root, syntax);
				complete(&synthesis, expression, PG_SYNTHESIS_DONE);
			}
			size_t before_jobs = synthesis.jobs.count, before_proofs = typing->proofs.count;
			uint64_t before_steps = synthesis.steps;
			struct pg_synthesis_job *job = pg_synthesis_telescope(&synthesis, root, syntax);
			assert(job && pg_synthesis_work_role(job)->size == 3 * sizeof(void *));
			assert(job->input_count == 2 && job->inputs[0] == root && job->inputs[1] == syntax);
			assert(synthesis.jobs.count == before_jobs + 1 && typing->proofs.count == before_proofs);
			assert(pg_synthesis_telescope(&synthesis, root, syntax) == job);
			pg_synthesis_advance(&synthesis, 0);
			assert(synthesis.jobs.count == before_jobs + 1 && synthesis.steps == before_steps);
			assert(typing->proofs.count == before_proofs && pg_synthesis_work_project(job).preparing);
			assert(!job->result && !pg_synthesis_result(job));
			const struct pg_object *seed = expression_first ? NULL : pg_binder(typing->graph);
			if (seed) assert(pg_synthesis_binding_at(&synthesis, root, syntax, seed));
			struct pg_synthesis_job *binding = pg_synthesis_binding(&synthesis, root, syntax);
			const struct pg_object *reserved = pg_synthesis_binding_binder(binding);
			assert(pg_synthesis_work_role(binding)->size == 2 * sizeof(void *));
			assert(pg_synthesis_binding_scope(binding)->binder == reserved);
			assert(reserved && pg_synthesis_binding(&synthesis, root, syntax) == binding);
			assert(!seed || seed == reserved);
			assert(pg_synthesis_binding_at(&synthesis, root, syntax, reserved) == binding);
			size_t allocations = synthesis.source_bindings.count;
			const struct pg_source_binding *address = pg_synthesis_source_binding(&synthesis,
				&(struct pg_source_binding){.syntax = syntax, .binder = reserved});
			assert(address && address->binder == reserved && synthesis.source_bindings.count == allocations);
			size_t origins = 0;
			assert(!pg_synthesis_visit_source_allocations(&synthesis, count_nonbinding_origins, &origins) && !origins);
			const struct pg_object *different = pg_binder(typing->graph);
			size_t requests = synthesis.jobs.count;
			assert(!pg_synthesis_binding_at(&synthesis, root, syntax, different));
			assert(synthesis.jobs.count == requests && pg_synthesis_binding_binder(binding) == reserved);
			struct pg_synthesis_job *inner_expression = pg_synthesis_request(&synthesis,
				pg_synthesis_binding_scope(binding), syntax->right);
			assert(job && pg_synthesis_telescope(&synthesis, root, syntax) == job);
			assert(!pg_synthesis_telescope_scope(job) && !pg_synthesis_telescope_body(job));
			size_t contexts = typing->contexts.count;
			const struct pg_evidence *context = complete(&synthesis, job, PG_SYNTHESIS_DONE);
			if (expression_first) assert(typing->contexts.count == contexts);
			assert(pg_evidence_judgement(context) == PG_JUDGEMENT_CONTEXT);
			const struct pg_context *last = pg_evidence_context(context);
			assert(last && last->parent && !last->parent->parent);
			assert(last->parent->binder == reserved);
			assert(pg_evidence_context(complete(&synthesis, inner_expression, PG_SYNTHESIS_DONE)) == last->parent);
			const struct pg_source_scope *scope = pg_synthesis_telescope_scope(job);
			assert(pg_synthesis_telescope_body(job) == syntax->right->right);
			assert(!pg_synthesis_work_project(job).preparing && !job->result);
			struct pg_synthesis_input output = forwarded_output(job);
			assert(output.checked == scope->context.checked && output.pending == scope->context.pending);
			assert(pg_synthesis_input_result(output) == context);
			size_t saved_jobs = synthesis.jobs.count, saved_proofs = typing->proofs.count;
			uint64_t saved_steps = synthesis.steps;
			assert(pg_synthesis_telescope(&synthesis, root, syntax) == job);
			pg_synthesis_advance(&synthesis, 0);
			assert(synthesis.jobs.count == saved_jobs && typing->proofs.count == saved_proofs);
			assert(synthesis.steps == saved_steps);
			const struct pg_evidence *body = complete(&synthesis,
				pg_synthesis_request(&synthesis, scope, syntax->right->right), PG_SYNTHESIS_DONE);
			assert(pg_evidence_context(body) == last);
			contexts = typing->contexts.count;
			if (!expression) expression = pg_synthesis_request(&synthesis, root, syntax);
			const struct pg_evidence *proof = complete(&synthesis, expression, PG_SYNTHESIS_DONE);
			assert(typing->contexts.count == contexts);
			const struct pg_term *pi = i == 1 ? pg_evidence_subject(proof)->core : pg_evidence_classifier(proof);
			const struct pg_object *binders[2];
			const struct pg_term *domain;
			assert(pg_pi_view(pi, &domain, &binders[0], &pi));
			assert(pg_pi_view(pi, &domain, &binders[1], &pi));
			assert(binders[0] == last->parent->binder && binders[1] == last->binder);
			assert(!pg_synthesis_telescope_scope(expression));
			const struct pg_source_scope *origin_scope;
			const struct pg_syntax *origin_syntax;
			const struct pg_object *origin_binder;
			assert(!pg_synthesis_binding_input(&synthesis, binding, &origin_scope, &origin_syntax, &origin_binder));
			assert(origin_scope == root && origin_syntax == syntax && origin_binder == reserved);
			assert(!pg_synthesis_binding_at(&synthesis, root, syntax, different));
		}
	}
	/* Unsolved domains must not prevent allocation of lexical identity, nor
	 * turn that identity into an accepted context/variable derivation. */
	struct pg_synthesis_job *pending_cycle = program(&synthesis, root, "{{T:=T;}}.T;");
	const struct pg_source_scope *pending_scope = pg_synthesis_name(&synthesis, root,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "T", .length = 1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending_cycle)});
	const struct pg_syntax *pending_source = expression_syntax(typing->graph, "f:=\\x:T=>\\y:T=>x;");
	size_t before_contexts = typing->contexts.count, before_proofs = typing->proofs.count;
	uint64_t before_steps = synthesis.steps;
	const struct pg_object *pending_seed = pg_binder(typing->graph);
	struct pg_synthesis_job *pending_binding = pg_synthesis_binding_at(&synthesis, pending_scope, pending_source, pending_seed);
	const struct pg_object *pending_binder = pg_synthesis_binding_binder(pending_binding);
	assert(pending_binder == pending_seed && !pg_synthesis_result(pending_binding));
	assert(typing->contexts.count == before_contexts && typing->proofs.count == before_proofs);
	assert(synthesis.steps == before_steps && !pg_prove_variable(typing, empty, pending_binder));
	const struct pg_source_scope *pending_inner = pg_synthesis_binding_scope(pending_binding);
	assert(pending_inner);
	struct pg_synthesis_job *second_binding = pg_synthesis_binding(&synthesis, pending_inner, pending_source->right);
	const struct pg_source_scope *second_inner = pg_synthesis_binding_scope(second_binding);
	assert(second_inner && pg_synthesis_binding_binder(second_binding) != pending_binder);
	struct pg_synthesis_job *pending_body = pg_synthesis_request(&synthesis, second_inner, pending_source->right->right);
	struct pg_synthesis_job *pending_telescope = pg_synthesis_telescope(&synthesis, pending_scope, pending_source);
	static const struct pg_synthesis_work_class consumer = {
		.pending = PG_PENDING_SYNTHESIS, .advance = telescope_consumer_step};
	const void *inputs[] = {pending_telescope, pending_scope};
	struct pg_synthesis_job *prepared = pg_synthesis_work_request(&synthesis, &consumer, 1, inputs);
	struct pg_synthesis_job *checked = pg_synthesis_work_request(&synthesis, &consumer, 2, inputs);
	assert(typing->contexts.count == before_contexts && typing->proofs.count == before_proofs);
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(pending_binding) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(pending_binding));
	assert(pg_synthesis_binding(&synthesis, pending_scope, pending_source) == pending_binding);
	assert(pg_synthesis_binding_binder(pending_binding) == pending_binder && !pg_synthesis_result(pending_binding));
	assert(pg_synthesis_status(second_binding) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(second_binding));
	assert(pg_synthesis_status(pending_body) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(pending_body));
	assert(pg_synthesis_status(pending_telescope) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(pending_telescope));
	assert(!pg_synthesis_result(pending_body) && !pg_synthesis_result(pending_telescope));
	assert(!forwarded_output(pending_telescope).pending && !forwarded_output(pending_telescope).checked);
	assert(!pg_synthesis_work_project(pending_telescope).preparing);
	assert(pg_synthesis_telescope_scope(pending_telescope) == second_inner);
	assert(pg_synthesis_telescope_body(pending_telescope) == pending_source->right->right);
	assert(pg_synthesis_status(prepared) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_status(checked) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(checked));
	assert(pg_synthesis_dependency(checked) == pending_telescope);
	assert(!pg_synthesis_namespace(&synthesis, root,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Bad", .length = 3}, second_inner));
	struct pg_synthesis_job *invalid_binding = pg_synthesis_binding(&synthesis, root,
		expression_syntax(typing->graph, "f:=\\x:Missing=>x;"));
	const struct pg_object *invalid_binder = pg_synthesis_binding_binder(invalid_binding);
	struct pg_synthesis_job *invalid_body = pg_synthesis_request(&synthesis,
		pg_synthesis_binding_scope(invalid_binding), pending_source->right->right);
	complete(&synthesis, invalid_binding, PG_SYNTHESIS_REJECTED);
	complete(&synthesis, invalid_body, PG_SYNTHESIS_REJECTED);
	assert(!pg_synthesis_result(invalid_body));
	assert(invalid_binder && invalid_binder != pending_binder);
	assert(pg_synthesis_binding_binder(invalid_binding) == invalid_binder && !pg_synthesis_result(invalid_binding));
	assert(!pg_synthesis_binding_binder(NULL) && !pg_synthesis_binding_binder(pending_cycle));
	assert(!pg_synthesis_binding(&synthesis, root, pending_source->right->right));
	/* Parameters and indices have separate scopes. Constructor fields extend
	 * parameters, not the index binders; the result map relates those contexts. */
	const struct pg_syntax *source = expression_syntax(typing->graph,
		"Box:=\\A:@ => @\\i:A => {mk:(x:A)->* x;};");
	struct pg_synthesis_job *parameters = pg_synthesis_telescope(&synthesis, root, source);
	const struct pg_evidence *parameter_context = complete(&synthesis, parameters, PG_SYNTHESIS_DONE);
	const struct pg_source_scope *parameter_scope = pg_synthesis_telescope_scope(parameters);
	const struct pg_syntax *declaration = pg_synthesis_telescope_body(parameters);
	assert(declaration->kind == PG_SYNTAX_DECLARATION);
	struct pg_synthesis_job *indices = pg_synthesis_telescope(&synthesis, parameter_scope, declaration->left);
	const struct pg_evidence *index_context = complete(&synthesis, indices, PG_SYNTHESIS_DONE);
	const struct pg_syntax *constructors = pg_synthesis_telescope_body(indices);
	assert(constructors->kind == PG_SYNTAX_CONSTRUCTORS && constructors->item_count == 1);
	struct pg_synthesis_job *fields = pg_synthesis_telescope(&synthesis, parameter_scope, constructors->items[0].expression);
	const struct pg_evidence *field_context = complete(&synthesis, fields, PG_SYNTHESIS_DONE);
	const struct pg_source_scope *field_scope = pg_synthesis_telescope_scope(fields);
	complete(&synthesis, request(&synthesis, field_scope, "bad:=i;"), PG_SYNTHESIS_REJECTED);
	const struct pg_syntax *result = pg_synthesis_telescope_body(fields);
	assert(result->kind == PG_SYNTAX_APPLICATION && result->left->token.kind == '*');
	const struct pg_evidence *image = complete(&synthesis,
		pg_synthesis_request(&synthesis, field_scope, result->right), PG_SYNTHESIS_DONE);
	const struct pg_evidence *a = pg_prove_variable(typing, field_context, pg_evidence_context(parameter_context)->binder);
	const struct pg_evidence *prefix = pg_prove_substitution(typing, parameter_context, field_context, 1, &a);
	const struct pg_evidence *map = complete(&synthesis,
		pg_pending_job(pg_synthesis_substitution_pair(&synthesis, prefix, index_context, image).pending), PG_SYNTHESIS_DONE);
	struct pg_synthesis_job *result_job = pg_synthesis_data_result(&synthesis, field_scope, parameter_context, index_context, result);
	assert(result_job && pg_synthesis_data_result(&synthesis, field_scope, parameter_context, index_context, result) == result_job);
	const struct pg_evidence *source_map = complete(&synthesis, result_job, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_work_role(result_job)->size == sizeof(void *));
	struct pg_synthesis_input result_images[] = {checked_input(a),
		pending_input(pg_synthesis_request(&synthesis, field_scope, result->right))};
	struct pg_synthesis_job *shared_map = pg_synthesis_substitution(&synthesis,
		checked_input(index_context), checked_input(field_context), 2, result_images);
	assert(pg_synthesis_status(shared_map) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(shared_map) == source_map);
	/* Even a zero-index result must await restored name registration. */
	const char *registrations[] = {"x:=@;y:=@;", "x:=@;x:=@;"};
	for (size_t i = 0; i < 2; ++i) {
		struct pg_parser parser;
		pg_parser_init(&parser, typing->graph, registrations[i], strlen(registrations[i]));
		const struct pg_syntax *definitions = pg_parser_program(&parser);
		assert(definitions);
		const struct pg_source_scope *restored = pg_synthesis_definition_scope(&synthesis,
			root, definitions);
		struct pg_synthesis_job *waiting = pg_synthesis_data_result(&synthesis, restored,
			empty, empty, expression_syntax(typing->graph, "f:=*;"));
		const struct pg_syntax *local = expression_syntax(typing->graph, "f:=\\x:@=>x;");
		struct pg_synthesis_job *telescope = pg_synthesis_telescope(&synthesis, restored, local);
		while (pg_synthesis_status(telescope) == PG_SYNTHESIS_PENDING &&
			pg_synthesis_dependency(telescope) != restored->registration) {
			assert(synthesis.ready);
			pg_synthesis_advance(&synthesis, 1);
		}
		assert(pg_synthesis_status(telescope) == PG_SYNTHESIS_PENDING);
		assert(pg_synthesis_work_project(telescope).preparing && !pg_synthesis_telescope_scope(telescope));
		while (pg_synthesis_status(waiting) == PG_SYNTHESIS_PENDING &&
			pg_synthesis_dependency(waiting) != restored->registration) {
			assert(synthesis.ready);
			pg_synthesis_advance(&synthesis, 1);
		}
		assert(pg_synthesis_status(waiting) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(waiting));
		complete(&synthesis, waiting, i ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
		complete(&synthesis, telescope, i ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_work_project(telescope).preparing);
	}
	assert(pg_evidence_context(source_map) == pg_evidence_context(map));
	for (size_t i = 0; i < pg_evidence_context_map(map)->count; ++i)
		same_judgement(pg_substitution_image_at(typing, source_map, i), pg_substitution_image_at(typing, map, i));
	const struct pg_data_schema *schema = pg_data_schema(typing, pg_data_signature(typing, parameter_context, index_context), 1, (struct pg_evidence_inputs){.owner = &source_map});
	assert(schema && pg_data_schema_fields(schema, pg_data_constructor(pg_data_schema_layout(schema), 0)) == field_context);
	/* Source admission discharges a separately checked Self-family hypothesis;
	 * the conditional telescope/schema above is not itself that admission. */
	struct pg_synthesis_job *family = pg_synthesis_request(&synthesis, root, source);
	const struct pg_evidence *admitted = complete(&synthesis, family, PG_SYNTHESIS_DONE);
	assert(!family->result && forwarded_output(family).pending);
	assert(pg_synthesis_input_result(forwarded_output(family)) == admitted);
	assert(pg_evidence_judgement(admitted) == PG_JUDGEMENT_TYPE_FAMILY);
	assert(pg_evidence_rule(admitted) == PG_TYPE_FAMILY_ABSTRACT);
	const struct pg_occurrence *nominal = pg_evidence_subject(admitted)->operands[0];
	assert(pg_evidence_rule(pg_evidence_for_subject(typing, nominal, NULL)) == PG_INDUCTIVE_FORM);
	assert(nominal->core->kind == PG_APPLICATION && nominal->operand_count == 0);
	/* Quotation uses retained family construction even after beta reduction,
	 * not the first receipt's rule or its premise offsets. */
	const struct pg_evidence *unit = complete(&synthesis, request(&synthesis, root, "D:=@{u:*;};"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *partial_family = pg_prove_family_application(typing, admitted, pg_prove_type_value(typing, unit));
	assert(partial_family && pg_evidence_judgement(partial_family) == PG_JUDGEMENT_TYPE_FAMILY);
	const struct pg_evidence *reduced_family = complete(&synthesis,
		pg_synthesis_normalize(&synthesis, empty, partial_family), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(reduced_family) == PG_PURE_NORMALIZATION);
	const struct pg_evidence *families[] = {partial_family, reduced_family};
	const struct pg_evidence *quoted[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_source_scope *named = pg_synthesis_name(&synthesis, root,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "F", .length = 1}, (struct pg_synthesis_input){.checked = families[i]});
		struct pg_typed_query *origin = pg_construction_origin_request(typing, families[i]);
		assert(origin);
		struct pg_synthesis_job *quotation = request(&synthesis, named, "f:=&F;");
		while (pg_synthesis_status(quotation) == PG_SYNTHESIS_PENDING) {
			uint64_t steps = pg_typed_query_steps(origin);
			assert(synthesis.ready && synthesis.steps < 100000);
			pg_synthesis_advance(&synthesis, 1);
			assert(pg_typed_query_steps(origin) <= steps + 1);
		}
		quoted[i] = pg_synthesis_result(quotation);
		assert(pg_synthesis_status(quotation) == PG_SYNTHESIS_DONE);
		assert(pg_evidence_judgement(quoted[i]) == PG_JUDGEMENT_VALUE);
	}
	same_judgement(quoted[0], quoted[1]);
	const char *invalid[] = {"f:=\\x:missing => x;", "f:=\\A:@ => \\x:A => \\y:x => y;"};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
		struct pg_synthesis_job *job = pg_synthesis_telescope(&synthesis, root,
			expression_syntax(typing->graph, invalid[i]));
		const void *inputs[] = {job, root};
		struct pg_synthesis_job *checked = pg_synthesis_work_request(&synthesis, &consumer, 2, inputs);
		complete(&synthesis, job, PG_SYNTHESIS_REJECTED);
		complete(&synthesis, checked, PG_SYNTHESIS_REJECTED);
		assert(pg_synthesis_telescope_body(job) && pg_synthesis_telescope_scope(job));
		assert(!pg_synthesis_work_project(job).preparing && !pg_synthesis_result(job) && !job->result);
		assert(!pg_synthesis_scope_context(pg_synthesis_telescope_scope(job)));
	}
	const struct pg_syntax *unresolved = expression_syntax(typing->graph, "f:=missing;");
	struct pg_synthesis_job *zero = pg_synthesis_telescope(&synthesis, root, unresolved);
	assert(complete(&synthesis, zero, PG_SYNTHESIS_DONE) == empty);
	assert(pg_synthesis_telescope_scope(zero) == root && pg_synthesis_telescope_body(zero) == unresolved);
	assert(!pg_synthesis_telescope(&synthesis, NULL, unresolved));
	assert(!pg_synthesis_telescope(&synthesis, root, NULL));
	assert(!pg_synthesis_telescope_scope(NULL) && !pg_synthesis_telescope_body(NULL));
	const struct pg_syntax *self = expression_syntax(typing->graph, "f:=*;");
	const struct pg_evidence *zero_map = complete(&synthesis,
		pg_synthesis_data_result(&synthesis, root, empty, empty, self), PG_SYNTHESIS_DONE);
	assert(zero_map == pg_prove_substitution(typing, empty, empty, 0, NULL));
	complete(&synthesis, pg_synthesis_data_result(&synthesis, field_scope, parameter_context, empty, self), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, pg_synthesis_data_result(&synthesis, root, parameter_context, index_context, result), PG_SYNTHESIS_REJECTED);
	assert(!pg_synthesis_data_result(&synthesis, root, empty, empty, NULL));
	assert(!pg_synthesis_data_result(&synthesis, NULL, empty, empty, self));
	assert(!pg_synthesis_data_result(&synthesis, root, image, empty, self));
	assert(!pg_synthesis_data_result(&synthesis, root, empty, image, self));
	struct pg_synthesis foreign;
	assert(pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	assert(!pg_synthesis_telescope(&synthesis, pg_synthesis_root(&foreign), unresolved));
	assert(!pg_synthesis_data_result(&synthesis, pg_synthesis_root(&foreign), empty, empty, self));
	pg_synthesis_destroy(&foreign);
	struct pg_synthesis_job *anonymous = pg_synthesis_telescope(&synthesis, root,
		expression_syntax(typing->graph, "f:=(@)->*;"));
	const struct pg_evidence *anonymous_context = complete(&synthesis, anonymous, PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(anonymous_context) && !pg_evidence_context(anonymous_context)->parent);
	assert(pg_synthesis_telescope_body(anonymous)->token.kind == '*');
	/* Retained identities reserve binders, not domain acceptance or arity. */
	const char *reserved_sources[] = {"f:=missing;", "f:=\\A:@=>A;", "f:=\\A:@=>\\B:@=>B;"};
	for (size_t i = 0; i < 3; ++i) {
		const struct pg_syntax *syntax = expression_syntax(typing->graph, reserved_sources[i]);
		const struct pg_context *end = pg_evidence_context(anonymous_context);
		struct pg_synthesis_job *job = pg_synthesis_telescope_at(&synthesis, root, syntax, NULL, end);
		assert(job && pg_synthesis_telescope(&synthesis, root, syntax) == job);
		assert(pg_synthesis_telescope_at(&synthesis, root, syntax, NULL, end) == job);
		assert(!pg_synthesis_telescope_at(&synthesis, root, syntax, NULL, pg_evidence_context(parameter_context)));
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps && !pg_synthesis_result(job));
		const struct pg_evidence *context = complete(&synthesis, job,
			i == 1 ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_REJECTED);
		assert(!job->result);
		if (i == 1) {
			assert(pg_evidence_context(context) == end);
			assert(pg_synthesis_telescope_body(job) == syntax->right);
		} else {
			assert(!context && !pg_synthesis_telescope_scope(job) && !pg_synthesis_telescope_body(job));
		}
		assert(pg_synthesis_telescope_at(&synthesis, root, syntax, NULL, end) == job);
	}
	/* Iterative opening does not synthesize the unresolved tail or consume
	 * C stack per binding. The source parser has its own independent limit. */
	const struct pg_syntax *domain = expression_syntax(typing->graph, "f:=@;");
	const struct pg_syntax *chain = unresolved;
	for (size_t i = 0; i < 256; ++i) {
		struct pg_syntax *binder = pg_alloc(typing->graph, sizeof(*binder));
		assert(binder);
		*binder = (struct pg_syntax){.kind = PG_SYNTAX_PI, .left = domain, .right = chain};
		chain = binder;
	}
	struct pg_synthesis_job *deep = pg_synthesis_telescope(&synthesis, root, chain);
	const struct pg_context *context = pg_evidence_context(complete(&synthesis, deep, PG_SYNTHESIS_DONE));
	for (size_t i = 0; i < 256; ++i) { assert(context); context = context->parent; }
	assert(!context && pg_synthesis_telescope_body(deep) == unresolved);
	size_t jobs = synthesis.jobs.count, scopes = synthesis.scopes.count;
	uint64_t steps = synthesis.steps;
	assert(pg_synthesis_telescope(&synthesis, root, chain) == deep);
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps && synthesis.jobs.count == jobs && synthesis.scopes.count == scopes);
	struct pg_synthesis_job *cycle = program(&synthesis, root, "{{T:=T;}}.T;");
	const struct pg_source_scope *pending = pg_synthesis_name(&synthesis, root,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "T", .length = 1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(cycle)});
	struct pg_synthesis_job *waiting = pg_synthesis_telescope(&synthesis, pending,
		expression_syntax(typing->graph, "f:=\\x:T => x;"));
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(waiting) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(waiting));
	assert(pg_synthesis_telescope_scope(waiting) && !pg_synthesis_work_project(waiting).preparing);
	assert(!pg_synthesis_result(waiting) && !synthesis.ready);
	struct pg_synthesis_job *waiting_result = pg_synthesis_data_result(&synthesis, pending, empty,
		anonymous_context, expression_syntax(typing->graph, "f:=* T;"));
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(waiting_result) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(waiting_result));
	assert(!pg_synthesis_result(waiting_result) && !synthesis.ready);
	steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps);
	/* An unresolved index domain does not block independent field formation. */
	const struct pg_syntax *pending_index_source = expression_syntax(typing->graph,
		"D:=@\\i:T=>{ready:(x:@)->* x;};");
	struct pg_synthesis_job *pending_index_schema = pg_synthesis_data_schema(&synthesis, pending, pending_index_source);
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(pending_index_schema) == PG_SYNTHESIS_PENDING);
	jobs = synthesis.jobs.count;
	struct pg_synthesis_job *index = pg_synthesis_telescope(&synthesis, pending, pending_index_source->left);
	assert(pg_synthesis_status(index) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(index));
	assert(!pg_synthesis_work_project(index).preparing);
	const struct pg_syntax *independent = pg_synthesis_telescope_body(index)->items[0].expression;
	struct pg_synthesis_job *independent_fields = pg_synthesis_telescope(&synthesis, pending, independent);
	assert(synthesis.jobs.count == jobs && pg_synthesis_status(independent_fields) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(independent_fields) && !pg_synthesis_schema_result(pending_index_schema));
	struct pg_synthesis_job *empty_pending = pg_synthesis_data_schema(&synthesis, pending,
		expression_syntax(typing->graph, "D:=@\\i:T=>{};"));
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(empty_pending) == PG_SYNTHESIS_PENDING && !pg_synthesis_schema_result(empty_pending));
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("source telescopes: shared Lambda/Pi binders, computed domains, parameter/index separation and schema maps passed");
}

static void source_declarations(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const char *sources[] = {
		"D:=@{};", "D:=@{zero:*; succ:*->*;};", "D:=@{pack:(A:@)->A->*;};",
		"D:=@{pack:(A:@)->A->*; next:*->*;};"};
	const uint64_t levels[] = {0, 0, 1, 1};
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		const struct pg_syntax *syntax = expression_syntax(typing->graph, sources[i]);
		struct pg_synthesis_job *job = pg_synthesis_request(&synthesis, root, syntax);
		assert(job && job == pg_synthesis_source_declaration(&synthesis, root, syntax));
		assert(pg_synthesis_work_role(job)->size == 6 * sizeof(void *));
		assert(job->input_count == 2 && job->inputs[0] == root && job->inputs[1] == syntax);
		assert(!pg_synthesis_declaration_exports(job) && !pg_synthesis_declaration_allocation(job));
		assert(!pg_synthesis_declaration_exports(NULL) && !pg_synthesis_declaration_allocation(NULL));
		const struct pg_source_scope *borrowed_scope;
		const struct pg_syntax *borrowed_syntax;
		assert(!pg_synthesis_source_input(&synthesis, job, &borrowed_scope, &borrowed_syntax));
		assert(borrowed_scope == root && borrowed_syntax == syntax);
		struct pg_synthesis foreign;
		assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_synthesis_source_declaration(&foreign, root, syntax));
		assert(pg_synthesis_source_input(&foreign, job, &borrowed_scope, &borrowed_syntax) == -1);
		assert(pg_synthesis_source_metadata(&foreign, pg_synthesis_scope_context(root), job) == -1);
		struct pg_constructor_allocation member;
		assert(pg_synthesis_declaration_member_input(&foreign, job, 0, &member) == -1);
		pg_synthesis_destroy(&foreign);
		struct pg_synthesis_job *no_inputs = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL);
		assert(pg_synthesis_declaration_member_input(&synthesis, no_inputs, 0, &member) == -1);
		assert(pg_synthesis_declaration_member_at(&synthesis, no_inputs, 0, &member) == -1);
		assert(pg_synthesis_declaration_member_input(&synthesis, NULL, 0, &member) == -1);
		assert(pg_synthesis_declaration_member_at(&synthesis, NULL, 0, &member) == -1);
		size_t before_jobs = synthesis.jobs.count, before_proofs = typing->proofs.count;
		uint64_t before_steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == before_steps && synthesis.jobs.count == before_jobs);
		assert(typing->proofs.count == before_proofs && !pg_synthesis_result(job));
		unsigned steps = 0;
		while (pg_synthesis_status(job) == PG_SYNTHESIS_PENDING) {
			assert(!pg_synthesis_result(job) && ++steps < 10000);
			pg_synthesis_advance(&synthesis, 1);
		}
		const struct pg_evidence *type = pg_synthesis_result(job);
		assert(type && pg_evidence_rule(type) == PG_INDUCTIVE_FORM);
		assert(!pg_evidence_context(type));
		uint64_t level;
		assert(pg_universe_level(pg_evidence_classifier(type), &level) && level == levels[i]);
		const struct pg_evidence *self = pg_evidence_premise(type, 0);
		assert(pg_universe_level(pg_evidence_context(self)->declared_type, &level) && level == levels[i]);
		assert(pg_term_independent(pg_evidence_subject(type)->core, pg_evidence_context(self)->binder) == 1);
		size_t metadata = synthesis.source_metadata.count;
		assert(metadata);
		size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
		assert(pg_synthesis_request(&synthesis, root, syntax) == job);
		assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
		struct pg_derivation_input input;
		assert(!pg_derivation_input_header(type, &input) && input.parameters.declaration);
		assert(pg_synthesis_declaration_allocation(job) == input.parameters.declaration);
		assert(pg_synthesis_declaration_exports(job));
		if (pg_syntax_constructors(syntax)->item_count) {
			const struct source_constructor *members = pg_synthesis_declaration_members(job);
			assert(members && pg_synthesis_constructor_source(&synthesis, type,
				pg_data_constructor(pg_data_schema_layout(pg_evidence_inductive_schema(type)), 0)) == members);
		}
		assert(pg_synthesis_source_metadata(&synthesis, type, no_inputs) == -1);
		assert(pg_synthesis_source_metadata(&synthesis, pg_prove_universe(typing, pg_prove_empty_context(typing), 0), job) == -1);
		assert(synthesis.source_metadata.count == metadata);
		{
			const struct pg_syntax *restored = expression_syntax(typing->graph, sources[i]);
			struct pg_synthesis_job *rechecked = pg_synthesis_declaration_at(&synthesis, root, restored, input.parameters.declaration);
			assert(rechecked && !pg_synthesis_result(rechecked));
			assert(pg_synthesis_declaration_allocation(rechecked) == input.parameters.declaration);
			assert(!pg_synthesis_declaration_exports(rechecked));
			assert(pg_synthesis_request(&synthesis, root, restored) == rechecked);
			assert(complete(&synthesis, rechecked, PG_SYNTHESIS_DONE) == type);
			assert(synthesis.source_metadata.count == metadata);
			if (pg_syntax_constructors(restored)->item_count)
				assert(pg_synthesis_constructor_source(&synthesis, type,
					pg_data_constructor(pg_data_schema_layout(pg_evidence_inductive_schema(type)), 0))
					== pg_synthesis_declaration_members(rechecked));
			if (i == 1) {
				struct pg_synthesis_job *renamed = pg_synthesis_declaration_at(&synthesis, root,
					expression_syntax(typing->graph, "D:=@{nothing:*; successor:*->*;};"), input.parameters.declaration);
				assert(complete(&synthesis, renamed, PG_SYNTHESIS_DONE) == type);
				struct pg_token original_name = {.kind = PG_TOKEN_IDENT, .text = "Original", .length = 8};
				struct pg_token alias_name = {.kind = PG_TOKEN_IDENT, .text = "Alias", .length = 5};
				const struct pg_source_scope *names = pg_synthesis_name(&synthesis, root, original_name,
					(struct pg_synthesis_input){.pending = pg_synthesis_pending(job)});
				names = pg_synthesis_name(&synthesis, names, alias_name,
					(struct pg_synthesis_input){.pending = pg_synthesis_pending(renamed)});
				complete(&synthesis, pg_synthesis_request(&synthesis, names,
					expression_syntax(typing->graph, "r:=Original.zero;")), PG_SYNTHESIS_DONE);
				complete(&synthesis, pg_synthesis_request(&synthesis, names,
					expression_syntax(typing->graph, "r:=Alias.nothing;")), PG_SYNTHESIS_DONE);
				complete(&synthesis, pg_synthesis_request(&synthesis, names,
					expression_syntax(typing->graph, "r:=Alias.zero;")), PG_SYNTHESIS_REJECTED);
			}
			struct pg_synthesis_job *changed = pg_synthesis_declaration_at(&synthesis, root,
				expression_syntax(typing->graph, "D:=@{z:*;};"), input.parameters.declaration);
			complete(&synthesis, changed, PG_SYNTHESIS_REJECTED);
			assert(!pg_synthesis_result(changed));
			const struct pg_evidence *higher_self = pg_prove_context_extension(typing, pg_prove_empty_context(typing),
				pg_binder(typing->graph), pg_prove_universe(typing,
			pg_prove_empty_context(typing), 1));
			const struct pg_context *higher_context = pg_evidence_context(higher_self);
			const struct pg_data_declaration *higher = pg_data_declaration(typing->graph, higher_context, higher_context, 0, NULL);
			assert(higher);
			struct pg_synthesis_job *wrong_level = pg_synthesis_declaration_at(&synthesis, root,
				expression_syntax(typing->graph, sources[i]), higher);
			complete(&synthesis, wrong_level, PG_SYNTHESIS_REJECTED);
			assert(!pg_synthesis_result(wrong_level));
		}
		proofs = typing->proofs.count;
		struct pg_synthesis rule_synthesis;
		assert(!pg_synthesis_init(&rule_synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_synthesis_input *premises = pg_alloc(typing->graph, input.count * sizeof(*premises));
		assert(premises);
		for (size_t j = 0; j < input.count; ++j)
			premises[j] = (struct pg_synthesis_input){.checked = pg_evidence_premise(type, j)};
		struct pg_synthesis_job *formation = pg_synthesis_rule_inputs(&rule_synthesis, &input, premises, NULL, NULL);
		assert(formation == pg_synthesis_rule_inputs(&rule_synthesis, &input, premises, NULL, NULL));
		struct pg_derivation_input header_copy = input;
		assert(formation == pg_synthesis_rule_inputs(&rule_synthesis, &header_copy, premises, NULL, NULL));
		assert(!pg_synthesis_result(formation) && typing->proofs.count == proofs);
		assert(complete(&rule_synthesis, formation, PG_SYNTHESIS_DONE) == type);
		assert(typing->proofs.count == proofs);
		size_t nc, nt;
		const struct pg_context *const *contexts;
		const struct pg_term *const *roots;
		assert(!pg_data_declaration_pack(input.parameters.declaration, typing->graph, &nc, &contexts, &nt, &roots));
		input.parameters.declaration = pg_data_declaration_unpack(typing->graph, nc, contexts, nt, roots);
		assert(input.parameters.declaration);
		struct pg_synthesis_job *fresh = pg_synthesis_rule_inputs(&rule_synthesis, &input, premises, NULL, NULL);
		assert(fresh && fresh != formation && !pg_synthesis_result(fresh));
		assert(typing->proofs.count == proofs);
		const struct pg_evidence *fresh_type = complete(&rule_synthesis, fresh, PG_SYNTHESIS_DONE);
		assert(fresh_type && pg_evidence_subject(fresh_type)->core != pg_evidence_subject(type)->core);
		assert(pg_data_schema_declaration(pg_evidence_inductive_schema(fresh_type)) == input.parameters.declaration);
		input.parameters.declaration = NULL;
		complete(&rule_synthesis, pg_synthesis_rule_inputs(&rule_synthesis, &input, premises, NULL, NULL), PG_SYNTHESIS_REJECTED);
		const struct pg_source_scope *unnamed = pg_synthesis_name(&rule_synthesis,
			pg_synthesis_root(&rule_synthesis), (struct pg_token){.kind = PG_TOKEN_IDENT, .text = "D", .length = 1}, (struct pg_synthesis_input){.checked = type});
		assert(unnamed && !rule_synthesis.source_metadata.count);
		complete(&rule_synthesis, request(&rule_synthesis, unnamed, "r:=D.zero;"), PG_SYNTHESIS_UNSUPPORTED);
		assert(!rule_synthesis.source_metadata.count);
		pg_synthesis_destroy(&rule_synthesis);
		const struct pg_evidence *other = complete(&synthesis,
			pg_synthesis_request(&synthesis, root, expression_syntax(typing->graph, sources[i])), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(other)->core != pg_evidence_subject(type)->core);
		assert(synthesis.source_metadata.count == metadata + 1);
	}
	complete(&synthesis, pg_synthesis_request(&synthesis, root,
		expression_syntax(typing->graph, "D:=@{bad:(* -> @)->*;};")), PG_SYNTHESIS_UNSUPPORTED);
	complete(&synthesis, pg_synthesis_request(&synthesis, root,
		expression_syntax(typing->graph, "D:=@\\i:@=>{mk:* i;};")), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *nat_job = request(&synthesis, root, "Nat:=@{zero:*; succ:*->*;};");
	struct pg_pending *pending_instance = pg_synthesis_inductive_instance(&synthesis, pending_input(nat_job));
	assert(pending_instance == pg_synthesis_inductive_instance(&synthesis, pending_input(nat_job)));
	struct pg_inductive_instance recovered = {0};
	assert(!pg_synthesis_inductive_instance_result(pending_instance, &recovered));
	assert(!recovered.schema && !recovered.formation && !recovered.parameters);
	const struct pg_evidence *nat = complete(&synthesis, nat_job, PG_SYNTHESIS_DONE);
	complete_pending(&synthesis, pending_instance, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_inductive_instance_result(pending_instance, &recovered));
	struct pg_inductive_instance direct;
	assert(pg_inductive_instance(typing, nat, &direct));
	assert(recovered.schema == direct.schema && recovered.formation == direct.formation && recovered.parameters == direct.parameters);
	size_t jobs = synthesis.jobs.count;
	assert(pending_instance == pg_synthesis_inductive_instance(&synthesis, pending_input(nat_job)));
	struct pg_pending *canonical_instance = pg_synthesis_inductive_instance(&synthesis, checked_input(nat));
	assert(synthesis.jobs.count == jobs);
	assert(pg_pending_query(canonical_instance) == pg_pending_query(pending_instance));
	assert(pg_pending_result(canonical_instance) == pg_typed_query_result(pg_pending_query(pending_instance)));
	struct pg_token nat_name = {.kind = PG_TOKEN_IDENT, .text = "Nat", .length = 3};
	const struct pg_source_scope *named = pg_synthesis_name(&synthesis, root, nat_name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(nat_job)});
	struct pg_synthesis_job *nat_alias = request(&synthesis, named, "alias:=Nat;");
	assert(!pg_synthesis_allocation_object(&synthesis, nat_alias));
	assert(complete(&synthesis, nat_alias, PG_SYNTHESIS_DONE) == nat);
	struct pg_pending *alias_instance = pg_synthesis_inductive_instance(&synthesis, pending_input(nat_alias));
	assert(alias_instance == canonical_instance);
	assert(complete_pending(&synthesis, alias_instance, PG_SYNTHESIS_DONE) == pg_pending_result(pending_instance));
	jobs = synthesis.jobs.count;
	assert(alias_instance == pg_synthesis_inductive_instance(&synthesis, pending_input(nat_alias)));
	assert(canonical_instance == pg_synthesis_inductive_instance(&synthesis, checked_input(nat)));
	assert(synthesis.jobs.count == jobs);
	assert(!pg_synthesis_allocation_object(&synthesis, nat_alias));
	assert(pg_synthesis_allocation_object(&synthesis, nat_job) == pg_data_declaration_family(pg_data_schema_declaration(direct.schema)));
	{
		const char *source = "D:=@\\n:Nat=>{nil:* Nat.zero; cons:Nat->* n->* (Nat.succ n); copy:* n->* n;};";
		struct pg_synthesis_job *family = request(&synthesis, named, source);
		const struct pg_evidence *proof = complete(&synthesis, family, PG_SYNTHESIS_DONE);
		const struct pg_data_schema *schema = pg_evidence_inductive_schema(proof);
		assert(schema);
		const struct pg_context *prefix = pg_evidence_context(pg_data_schema_parameters(schema));
		const struct pg_data_layout *layout = pg_data_schema_layout(schema);
		const struct pg_context *nil = pg_evidence_context(pg_data_schema_fields(schema, pg_data_constructor(layout, 0)));
		const struct pg_context *cons = pg_evidence_context(pg_data_schema_fields(schema, pg_data_constructor(layout, 1)));
		const struct pg_context *copy = pg_evidence_context(pg_data_schema_fields(schema, pg_data_constructor(layout, 2)));
		size_t count;
		assert(nil == prefix);
		assert(!pg_context_extension_size(cons, prefix, &count) && count == 3);
		assert(!pg_context_extension_size(copy, prefix, &count) && count == 2);
		assert(cons->parent->parent->binder != copy->parent->binder);
		assert(cons->parent->parent->binder != pg_evidence_context(pg_data_schema_indices(schema))->binder);
		const struct pg_source_scope *with_family = pg_synthesis_name(&synthesis, named,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Vec", .length = 3}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(family)});
		struct pg_synthesis_job *member = request(&synthesis, with_family, "c:=Vec.cons;");
		complete(&synthesis, member, PG_SYNTHESIS_DONE);
		struct pg_synthesis_job *origin = pg_synthesis_callable_source(&synthesis, member);
		struct constructor_callable initial = pg_synthesis_callable(&synthesis, origin);
		assert(initial.source && !initial.indices && initial.count == 1 && initial.field == 1);
		assert(initial.source->implicit_count == initial.count);
		assert(pg_synthesis_work_role(origin)->size == 3 * sizeof(void *));
		size_t jobs_before_view = synthesis.jobs.count, proofs_before_view = typing->proofs.count;
		size_t terms_before_view = typing->graph->terms.count;
		uint64_t steps_before_view = synthesis.steps;
		for (size_t i = 0; i < 16; ++i) {
			struct constructor_callable view = pg_synthesis_callable(&synthesis, origin);
			assert(view.source == initial.source && !view.indices && view.count == initial.count && view.field == initial.field);
		}
		assert(synthesis.jobs.count == jobs_before_view && typing->proofs.count == proofs_before_view);
		assert(typing->graph->terms.count == terms_before_view && synthesis.steps == steps_before_view);
		struct pg_synthesis foreign;
		assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(!pg_synthesis_callable(&foreign, origin).source && !pg_synthesis_constructor_callable(&foreign, origin).source);
		pg_synthesis_destroy(&foreign);
		complete(&synthesis, request(&synthesis, with_family,
			"length:=\\n:Nat=>\\xs:Vec n=>xs @nil=>Nat.zero @cons head tail=>Nat.succ (*tail) @copy tail=>*tail;"),
			PG_SYNTHESIS_DONE);
		complete(&synthesis, request(&synthesis, with_family,
			"bad:=\\n:Nat=>\\xs:Vec n=>xs @nil=>Nat.zero @cons k head tail=>Nat.zero @copy tail=>Nat.zero;"),
			PG_SYNTHESIS_REJECTED);
		struct pg_synthesis_job *partial = request(&synthesis, with_family, "p:=Vec.cons Nat.zero;");
		const struct pg_evidence *partial_result = complete(&synthesis, partial, PG_SYNTHESIS_DONE);
		struct constructor_callable residual = pg_synthesis_callable(&synthesis, pg_synthesis_callable_source(&synthesis, partial));
		assert(residual.source == initial.source && residual.count == 1 && residual.field == 2);
		assert(residual.indices && !residual.indices[0]);
		const struct pg_term *domain, *codomain;
		const struct pg_object *binder;
		assert(pg_pi_view(pg_evidence_classifier(partial_result), &domain, &binder, &codomain));
		assert(domain == pg_evidence_subject(nat)->core);
		const struct pg_source_scope *with_partial = pg_synthesis_name(&synthesis, with_family,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "p", .length = 1}, pending_input(partial));
		complete(&synthesis, request(&synthesis, with_partial, "r:=p Vec.nil;"), PG_SYNTHESIS_DONE);
		assert(pg_synthesis_result(partial) == partial_result);
		struct pg_synthesis_job *grid = request(&synthesis, named,
			"Grid:=@\\n:Nat=>@\\m:Nat=>{nil:* Nat.zero Nat.zero; mk:Nat->* n m->* n m; combine:* n Nat.zero->* Nat.zero m->* n m;};");
		complete(&synthesis, grid, PG_SYNTHESIS_DONE);
		const struct pg_source_scope *with_grid = pg_synthesis_name(&synthesis, named,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Grid", .length = 4}, pending_input(grid));
		struct pg_synthesis_job *combined = request(&synthesis, with_grid, "p:=Grid.combine Grid.nil;");
		complete(&synthesis, combined, PG_SYNTHESIS_DONE);
		residual = pg_synthesis_callable(&synthesis, pg_synthesis_callable_source(&synthesis, combined));
		assert(residual.source && residual.source->implicit_count == 2);
		assert(residual.count == 1 && residual.field == 3 && residual.indices[0] == 1);
		const struct pg_source_scope *with_combined = pg_synthesis_name(&synthesis, with_grid,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "p", .length = 1}, pending_input(combined));
		struct pg_synthesis_job *full = request(&synthesis, with_combined, "r:=p Grid.nil;");
		complete(&synthesis, full, PG_SYNTHESIS_DONE);
		assert(!pg_synthesis_callable(&synthesis, pg_synthesis_callable_source(&synthesis, full)).source);
		struct pg_synthesis_job *two = request(&synthesis, with_grid, "p:=Grid.mk Nat.zero;");
		const struct pg_evidence *two_result = complete(&synthesis, two, PG_SYNTHESIS_DONE);
		assert(pg_pi_view(pg_evidence_classifier(two_result), &domain, &binder, &codomain));
		assert(domain == pg_evidence_subject(nat)->core);
		assert(pg_pi_view(codomain, &domain, &binder, &codomain));
		assert(domain == pg_evidence_subject(nat)->core);
		const struct pg_source_scope *with_two = pg_synthesis_name(&synthesis, with_grid,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "p", .length = 1}, pending_input(two));
		const struct pg_evidence *through_partial = complete(&synthesis,
			request(&synthesis, with_two, "r:=p Grid.nil;"), PG_SYNTHESIS_DONE);
		const struct pg_evidence *through_spine = complete(&synthesis,
			request(&synthesis, with_grid, "r:=Grid.mk Nat.zero Grid.nil;"), PG_SYNTHESIS_DONE);
		const struct pg_evidence *left = complete(&synthesis,
			pg_synthesis_nf(&synthesis, pg_prove_empty_context(typing), through_partial), PG_SYNTHESIS_DONE);
		const struct pg_evidence *right = complete(&synthesis,
			pg_synthesis_nf(&synthesis, pg_prove_empty_context(typing), through_spine), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_subject(left)->core, pg_evidence_subject(right)->core) == 1);
		assert(pg_synthesis_result(two) == two_result);
		const char *invalid[] = {
			"D:=@\\n:Nat=>{mark:* n;};",
			"D:=@\\n:Nat=>{mark:Nat->* n;};",
			"D:=@\\n:Nat=>{step:* (Nat.succ n)->* n;};"
		};
		for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
			struct pg_synthesis_job *bad = request(&synthesis, named, invalid[i]);
			complete(&synthesis, bad, PG_SYNTHESIS_REJECTED);
			assert(!pg_synthesis_result(bad));
		}
		complete(&synthesis, request(&synthesis, named,
			"D:=@\\n:Nat=>{mark:(k:Nat)->* k;};"), PG_SYNTHESIS_DONE);
	}
	struct pg_synthesis_job *alias = request(&synthesis, named, "Alias:=Nat :: @;");
	complete(&synthesis, alias, PG_SYNTHESIS_DONE);
	named = pg_synthesis_name(&synthesis, named,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Alias", .length = 5}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(alias)});
	const struct pg_evidence *zero = complete(&synthesis, request(&synthesis, named, "r:=Alias.zero;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *succ = complete(&synthesis, request(&synthesis, named, "r:=Alias.succ;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *same_succ = complete(&synthesis, request(&synthesis, named, "r:=Nat.succ;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(zero) == PG_JUDGEMENT_VALUE);
	struct pg_pending *not_a_type = pg_synthesis_inductive_instance(&synthesis, checked_input(zero));
	complete_pending(&synthesis, not_a_type, PG_SYNTHESIS_UNSUPPORTED);
	complete_pending(&synthesis, pg_synthesis_inductive_instance(&synthesis,
		checked_input(pg_prove_empty_context(typing))), PG_SYNTHESIS_UNSUPPORTED);
	assert(!pg_synthesis_inductive_instance_result(not_a_type, &recovered));
	assert(recovered.formation == nat);
	assert(pg_evidence_judgement(succ) == PG_JUDGEMENT_COMPUTATION);
	assert(pg_evidence_subject(succ)->core == pg_evidence_subject(same_succ)->core);
	const struct pg_evidence *applied = complete(&synthesis,
		request(&synthesis, named, "r:=Alias.succ (Nat.succ Alias.zero);"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *field_binder = pg_binder(typing->graph);
	struct pg_inductive_instance nat_instance;
	assert(pg_inductive_instance(typing, nat, &nat_instance));
	const struct pg_object *succ_label = pg_data_constructor(pg_data_schema_layout(nat_instance.schema), 1);
	const struct pg_evidence *shared_scope = complete(&synthesis,
		pg_synthesis_constructor_scope(&synthesis, (struct pg_synthesis_input){.checked = nat}, succ_label,
			(struct pg_synthesis_input){.checked = nat_instance.parameters}), PG_SYNTHESIS_DONE);
	const struct pg_term *constructor_domain, *constructor_codomain;
	const struct pg_object *constructor_binder;
	assert(pg_pi_view(pg_evidence_classifier(succ), &constructor_domain, &constructor_binder, &constructor_codomain));
	assert(constructor_domain == pg_evidence_subject(nat)->core);
	assert(constructor_binder == pg_evidence_context(shared_scope)->binder);
	struct pg_synthesis_job *parameter_job = pg_synthesis_substitution(&synthesis, checked_input(empty), checked_input(empty), 0, NULL);
	struct pg_synthesis_job *scope_job = pg_synthesis_constructor_scope(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(nat_job)}, succ_label, (struct pg_synthesis_input){.pending = pg_synthesis_pending(parameter_job)});
	assert(scope_job && !pg_synthesis_result(scope_job));
	assert(pg_synthesis_work_role(scope_job)->size < pg_synthesis_work_role(nat_job)->size);
	assert(pg_synthesis_work_role(scope_job)->advance != pg_synthesis_work_role(nat_job)->advance);
	uint64_t scope_steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == scope_steps && !pg_synthesis_result(scope_job));
	assert(scope_job == pg_synthesis_constructor_scope(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(nat_job)}, succ_label, (struct pg_synthesis_input){.pending = pg_synthesis_pending(parameter_job)}));
	const struct pg_evidence *scope_map = complete(&synthesis, scope_job, PG_SYNTHESIS_DONE);
	assert(pg_evidence_premise(scope_map, 0) == pg_data_schema_fields(nat_instance.schema, succ_label));
	assert(pg_evidence_context(scope_map)->parent == NULL);
	assert(pg_evidence_context(scope_map)->declared_type == pg_evidence_subject(nat)->core);
	const struct pg_context *scope_context = pg_evidence_context(scope_map);
	assert(complete(&synthesis, scope_job, PG_SYNTHESIS_DONE) == scope_map);
	assert(pg_evidence_context(pg_synthesis_result(scope_job)) == scope_context);
	complete(&synthesis, pg_synthesis_constructor_scope(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(nat_job)},
		pg_binder(typing->graph), (struct pg_synthesis_input){.pending = pg_synthesis_pending(parameter_job)}), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *field_context = pg_prove_context_extension(typing, empty, field_binder, nat);
	const struct pg_source_scope *field_scope = pg_synthesis_bind(&synthesis, named,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "field", .length = 5}, field_binder, checked_input(field_context));
	struct pg_synthesis_job *field_body = request(&synthesis, field_scope, "r:=field;");
	struct pg_synthesis_job *abstracted = pg_pending_job(pg_synthesis_abstract(&synthesis, empty, field_context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(field_body)}).pending);
	assert(abstracted && pg_synthesis_status(abstracted) == PG_SYNTHESIS_PENDING);
	assert(pg_pending_job(pg_synthesis_abstract(&synthesis, empty, field_context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(field_body)}).pending) == abstracted);
	assert(!pg_synthesis_result(field_body));
	assert(!pg_pending_job(pg_synthesis_abstract(&synthesis, field_context, empty, (struct pg_synthesis_input){.pending = pg_synthesis_pending(field_body)}).pending));
	const struct pg_evidence *abstract_proof = complete(&synthesis, abstracted, PG_SYNTHESIS_DONE);
	const struct pg_evidence *body_return = pg_prove_return_contract(typing, PG_TOTALITY_TOTAL, pg_synthesis_result(field_body));
	const struct pg_evidence *direct_abstract = pg_prove_abstract(typing, empty, field_context, body_return);
	same_judgement(abstract_proof, direct_abstract);
	assert(pg_evidence_subject(abstract_proof)->core == pg_evidence_subject(direct_abstract)->core);
	complete(&synthesis, pg_pending_job(pg_synthesis_abstract(&synthesis, empty, empty, (struct pg_synthesis_input){.pending = pg_synthesis_pending(field_body)}).pending), PG_SYNTHESIS_REJECTED);
	struct pg_pending *constant = pg_synthesis_constant_motive(&synthesis, empty, field_context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(field_body)});
	assert(constant && pg_synthesis_pending_status(constant) == PG_SYNTHESIS_PENDING);
	assert(constant == pg_synthesis_constant_result(&synthesis, checked_input(empty), pending_input(abstracted), 1));
	size_t constant_jobs = synthesis.jobs.count, constant_proofs = typing->proofs.count;
	uint64_t constant_steps = synthesis.steps;
	assert(pg_synthesis_constant_motive(&synthesis, empty, field_context, pending_input(field_body)) == constant);
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.jobs.count == constant_jobs && typing->proofs.count == constant_proofs);
	assert(synthesis.steps == constant_steps && !pg_pending_result(constant));
	assert(!pg_synthesis_constant_motive(&synthesis, field_context, empty, pending_input(field_body)));
	assert(!pg_synthesis_constant_motive(&synthesis, nat, field_context, pending_input(field_body)));
	assert(!pg_synthesis_constant_motive(&synthesis, empty, nat, pending_input(field_body)));
	assert(!pg_synthesis_constant_motive(&synthesis, empty, field_context,
		(struct pg_synthesis_input){.checked = zero, .pending = pg_synthesis_pending(field_body)}));
	const struct pg_evidence *constant_type = complete_pending(&synthesis, constant, PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(constant_type)->core == total_return_type(typing->graph, pg_evidence_subject(nat)->core));
	assert(pg_synthesis_constant_motive(&synthesis, empty, field_context, (struct pg_synthesis_input){.pending = pg_synthesis_pending(field_body)}) == constant);
	struct pg_synthesis_input c = checked_input(field_context), value = checked_input(pg_synthesis_result(field_body));
	struct pg_synthesis_input target = checked_input(pg_prove_projection(typing, field_context, nat));
	struct pg_synthesis_input destination = checked_input(empty);
	size_t transport_jobs = synthesis.jobs.count;
	struct pg_synthesis_job *transport = pg_synthesis_index_transport(&synthesis, c, value, target);
	assert(transport && synthesis.jobs.count == transport_jobs + 1);
	assert(pg_synthesis_index_transport_target(transport).checked == target.checked);
	assert(pg_synthesis_index_transport(&synthesis, c, value, target) == transport);
	assert(!pg_synthesis_index_transport(&synthesis, c,
		(struct pg_synthesis_input){.checked = value.checked, .pending = pg_synthesis_pending(field_body)}, target));
	assert(!pg_synthesis_index_transport(&synthesis, c, value, (struct pg_synthesis_input){0}));
	struct pg_synthesis foreign;
	assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	struct pg_synthesis_job *foreign_input = pg_synthesis_plain_rule_inputs(&foreign, PG_CONTEXT_EMPTY, NULL, 0, NULL);
	assert(!pg_synthesis_index_transport(&synthesis, c, pending_input(foreign_input), target));
	pg_synthesis_destroy(&foreign);
	uint64_t transport_steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == transport_steps && !pg_synthesis_result(transport));
	same_judgement(complete(&synthesis, transport, PG_SYNTHESIS_DONE), value.checked);
	complete(&synthesis, pg_synthesis_index_transport(&synthesis, c, value, checked_input(nat)), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *result = pg_synthesis_index_result(&synthesis, c, value, destination);
	assert(result && pg_synthesis_index_result(&synthesis, c, value, destination) == result);
	same_judgement(complete(&synthesis, result, PG_SYNTHESIS_DONE), value.checked);
	const struct pg_evidence *direct_constant = complete_pending(&synthesis,
		pg_synthesis_constant_motive(&synthesis, empty, field_context, value), PG_SYNTHESIS_DONE);
	same_judgement(direct_constant, constant_type);
	const struct pg_object *type_binder = pg_binder(typing->graph), *dependent_binder = pg_binder(typing->graph);
	const struct pg_evidence *type_context = pg_prove_context_extension(typing, empty, type_binder,
		pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *dependent_type = pg_prove_value_type(typing, pg_prove_variable(typing, type_context, type_binder));
	const struct pg_evidence *dependent_context = pg_prove_context_extension(typing, type_context, dependent_binder, dependent_type);
	const struct pg_evidence *dependent_value = pg_prove_variable(typing, dependent_context, dependent_binder);
	complete_pending(&synthesis, pg_synthesis_constant_motive(&synthesis, empty, dependent_context,
		(struct pg_synthesis_input){.checked = dependent_value}), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *two = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, applied), PG_SYNTHESIS_DONE);
	assert(pg_evidence_classifier(two) == pg_evidence_subject(nat)->core);
	const struct pg_term *one_core = pg_evidence_subject(two)->core->as.application.argument;
	assert(one_core->kind == PG_APPLICATION && one_core->as.application.argument == pg_evidence_subject(zero)->core);
	/* Function provenance also follows a substituted thunk variable, without
	 * executing the body to discover which Lambda supplied its annotation. */
	const struct pg_evidence *succ_pi = pg_prove_classifier(typing, empty, succ);
	const struct pg_object *function_binder = pg_binder(typing->graph);
	const struct pg_evidence *function_context = pg_prove_context_extension(typing, empty, function_binder,
		pg_prove_thunk_type(typing, succ_pi));
	const struct pg_evidence *function_variable = pg_prove_force(typing,
		pg_prove_variable(typing, function_context, function_binder));
	assert(!pg_prove_application_body(typing, function_variable,
		pg_prove_projection(typing, function_context, zero)));
	const struct pg_evidence *function_image = pg_prove_thunk(typing, succ);
	const struct pg_evidence *function_map = pg_prove_substitution(typing, function_context, empty, 1, &function_image);
	const struct pg_evidence *body = pg_prove_application_body(typing,
		pg_prove_reindex(typing, function_map, function_variable), zero);
	assert(body);
	const struct pg_evidence *body_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, body), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(body_value)->core == one_core);
	assert(pg_inductive_instance(typing, nat, &nat_instance));
	const struct pg_data_layout *nat_layout = pg_data_schema_layout(nat_instance.schema);
	const struct pg_evidence *motive_context = pg_prove_context_extension(typing, empty, pg_binder(typing->graph), nat);
	const struct pg_evidence *motive = pg_prove_computation_type(typing, PG_TOTALITY_TOTAL,
		pg_effect_row(typing->graph, 0, NULL),
		pg_prove_projection(typing, motive_context, nat));
	const struct pg_syntax *induction = expression_syntax(typing->graph,
		"r:=Nat.zero @zero=>Nat.zero @succ k=>*k;");
	const struct pg_evidence *induction_branches[2];
	for (size_t i = 0; i < 2; ++i) {
		struct pg_synthesis_input formation_job = checked_input(nat);
		struct pg_synthesis_input parameters_job = checked_input(nat_instance.parameters);
		struct pg_synthesis_input context_job = checked_input(motive_context);
		struct pg_synthesis_input motive_job = checked_input(motive);
		const struct pg_object *constructor = pg_data_constructor(nat_layout, i);
		struct pg_synthesis_job *scope_job = pg_synthesis_induction_scope(&synthesis,
			formation_job, constructor, parameters_job, context_job, motive_job);
		assert(pg_synthesis_work_role(scope_job)->size < pg_synthesis_work_role(nat_job)->size);
		assert(pg_synthesis_work_role(scope_job)->advance != pg_synthesis_work_role(nat_job)->advance);
		assert(scope_job == pg_synthesis_induction_scope(&synthesis,
			formation_job, constructor, parameters_job, context_job, motive_job));
		const struct pg_evidence *scope_map = complete(&synthesis, scope_job, PG_SYNTHESIS_DONE);
		const struct pg_evidence *field_map = complete(&synthesis, pg_synthesis_constructor_scope(&synthesis,
			formation_job, constructor, parameters_job), PG_SYNTHESIS_DONE);
		size_t ih_count;
		assert(!pg_context_extension_size(pg_evidence_context(pg_evidence_premise(scope_map, 1)),
			pg_evidence_context(pg_evidence_premise(field_map, 1)), &ih_count));
		assert(ih_count == i);
		assert(pg_evidence_premise(scope_map, 0) == pg_evidence_premise(field_map, 0));
		const struct pg_evidence *scope_context = pg_evidence_premise(scope_map, 1);
		assert(scope_map == pg_prove_substitution_extension(typing,
			pg_evidence_premise(field_map, 0), scope_context, field_map, 0, (struct pg_evidence_inputs){.owner = NULL}));
		struct pg_typed_query *scope_query = pg_substitution_rebase_request(typing, scope_context, field_map);
		while (!pg_typed_query_advance(scope_query, 1)) {}
		const struct pg_evidence *rebased = pg_typed_query_result(scope_query);
		assert(rebased);
		const struct pg_evidence *projection = pg_prove_substitution_projection(typing,
			pg_evidence_premise(field_map, 1), scope_context);
		const struct pg_evidence *composed = pg_prove_substitution_compose(typing, field_map, projection);
		assert(composed && pg_evidence_context_map(composed)->count == pg_evidence_context_map(scope_map)->count);
		for (size_t j = 0; j < pg_evidence_context_map(scope_map)->count; ++j) {
			same_judgement(pg_substitution_image_at(typing, scope_map, j), pg_substitution_image_at(typing, composed, j));
			same_judgement(pg_substitution_image_at(typing, scope_map, j), pg_substitution_image_at(typing, rebased, j));
		}
		size_t scope_proofs = typing->proofs.count, scope_queries = typing->typed_queries.count;
		for (size_t j = 0; j < 20; ++j)
			assert(pg_prove_substitution_rebase(typing, scope_context, field_map) == rebased);
		assert(typing->proofs.count == scope_proofs && typing->typed_queries.count == scope_queries);
		if (i) assert(pg_alpha_equal(pg_evidence_context(pg_evidence_premise(scope_map, 1))->declared_type,
			pg_evidence_subject(pg_prove_thunk_type(typing, motive))->core) == 1);
		complete(&synthesis, pg_synthesis_induction_scope(&synthesis, formation_job, constructor,
			parameters_job, context_job, formation_job), PG_SYNTHESIS_REJECTED);
		struct pg_synthesis_job *branch = pg_synthesis_induction_branch(&synthesis, named,
			nat, pg_data_constructor(nat_layout, i), nat_instance.parameters, motive_context, motive,
			NULL, induction->items[i].expression);
		assert(branch && pg_synthesis_work_role(branch)->size <= 4 * sizeof(void *));
		uint64_t branch_steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == branch_steps && !pg_synthesis_result(branch));
		induction_branches[i] = complete(&synthesis, branch, PG_SYNTHESIS_DONE);
		assert(!branch->result && forwarded_output(branch).pending);
		assert(pg_synthesis_input_result(forwarded_output(branch)) == induction_branches[i]);
		size_t proofs = typing->proofs.count, terms = typing->graph->terms.count;
		assert(pg_synthesis_induction_branch(&synthesis, named, nat, pg_data_constructor(nat_layout, i),
			nat_instance.parameters, motive_context, motive, NULL, induction->items[i].expression) == branch);
		assert(typing->proofs.count == proofs && typing->graph->terms.count == terms);
	}
	const struct pg_evidence *countdown = pg_prove_induction(typing, nat,
		nat_instance.parameters, two, motive_context, motive, 2, (struct pg_evidence_inputs){.owner = induction_branches});
	assert(countdown);
	const struct pg_evidence *countdown_result = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, countdown), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(countdown_result)->core == pg_evidence_subject(zero)->core);
	const struct pg_syntax *copy_induction = expression_syntax(typing->graph,
		"r:=Nat.zero @zero=>Nat.zero @succ k=>Nat.succ *k;");
	for (size_t i = 0; i < 2; ++i)
		induction_branches[i] = complete(&synthesis, pg_synthesis_induction_branch(&synthesis, named,
			nat, pg_data_constructor(nat_layout, i), nat_instance.parameters, motive_context, motive,
			NULL, copy_induction->items[i].expression), PG_SYNTHESIS_DONE);
	const struct pg_evidence *copy = pg_prove_induction(typing, nat,
		nat_instance.parameters, two, motive_context, motive, 2, (struct pg_evidence_inputs){.owner = induction_branches});
	assert(copy);
	const struct pg_evidence *copied = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, copy), PG_SYNTHESIS_DONE);
	const struct pg_evidence *copied_value = pg_prove_return_value(typing, copied);
	assert(copied_value && pg_evidence_subject(copied_value)->core == pg_evidence_subject(two)->core);
	const struct pg_evidence *function_motive = pg_prove_projection(typing, motive_context,
		pg_prove_classifier(typing, empty, succ));
	const struct pg_syntax *function_induction = expression_syntax(typing->graph,
		"r:=Nat.zero @zero=>(\\m:Nat=>m) @succ k=>(\\m:Nat=>*k m);");
	for (size_t i = 0; i < 2; ++i)
		induction_branches[i] = complete(&synthesis, pg_synthesis_induction_branch(&synthesis, named,
			nat, pg_data_constructor(nat_layout, i), nat_instance.parameters, motive_context, function_motive,
			NULL, function_induction->items[i].expression), PG_SYNTHESIS_DONE);
	const struct pg_evidence *recursive_function = pg_prove_induction(typing,
		nat, nat_instance.parameters, two, motive_context, function_motive, 2, (struct pg_evidence_inputs){.owner = induction_branches});
	assert(recursive_function);
	const struct pg_evidence *function_result = complete(&synthesis, pg_synthesis_return(&synthesis, empty,
		pg_prove_application(typing, recursive_function, zero)), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(function_result)->core == pg_evidence_subject(zero)->core);
	const struct pg_syntax *shadow = expression_syntax(typing->graph,
		"r:=Nat.zero @succ k=>(\\k:Nat=>*k);");
	complete(&synthesis, pg_synthesis_induction_branch(&synthesis, named, nat,
		pg_data_constructor(nat_layout, 1), nat_instance.parameters, motive_context, motive,
		NULL, shadow->items[0].expression), PG_SYNTHESIS_REJECTED);
	/* The ordinary source path discovers the constant motive before opening
	 * IH assumptions. No expected type or explicit motive is supplied here. */
	const char *source_inductions[] = {
		"r:=(Nat.succ (Nat.succ Nat.zero)) @zero=>Nat.zero @succ k=>Nat.succ *k;",
		"r:=(\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k) (Nat.succ (Nat.succ Nat.zero));",
		"r:=(\\n:Nat=>n @succ k=>Nat.succ *k @zero=>Nat.zero) (Nat.succ (Nat.succ Nat.zero));",
		"r:=((\\n:Nat=>n @zero=>(\\m:Nat=>m) @succ k=>(\\m:Nat=>Nat.succ (*k m))) (Nat.succ Nat.zero)) (Nat.succ Nat.zero);",
		"r:=(\\n:Nat=>n @zero=>Nat.zero @succ k=>{rest:=*k; Nat.succ rest;}) (Nat.succ (Nat.succ Nat.zero));"
	};
	for (size_t i = 0; i < sizeof(source_inductions) / sizeof(*source_inductions); ++i) {
		struct pg_synthesis_job *job = request(&synthesis, named, source_inductions[i]);
		const struct pg_evidence *term = complete(&synthesis, job, PG_SYNTHESIS_DONE);
		const struct pg_evidence *nf = complete(&synthesis,
			pg_synthesis_nf(&synthesis, empty, term), PG_SYNTHESIS_DONE);
		const struct pg_evidence *result = pg_prove_return_value(typing, nf);
		assert(result && pg_evidence_subject(result)->core == pg_evidence_subject(two)->core);
		assert(pg_evidence_classifier(result) == pg_evidence_subject(nat)->core);
	}
	const struct pg_evidence *selected = complete(&synthesis, request(&synthesis, named,
		"r:=(\\n:Nat=>n @zero=>Nat.zero @succ k=>{answer:=Nat.zero; *k;}.answer) (Nat.succ Nat.zero);"),
		PG_SYNTHESIS_DONE);
	const struct pg_evidence *selected_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, selected), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(selected_value)->core == pg_evidence_subject(zero)->core);
	complete(&synthesis, request(&synthesis, named,
		"r:=\\n:Nat=>n @zero=>(\\m:Nat=>m) @succ k=>(\\k:Nat=>*k);"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, named,
		"r:=\\n:Nat=>n @zero=>Nat.zero @succ k=>{k:=Nat.zero; *k;};"), PG_SYNTHESIS_REJECTED);
	/* Nested Match resolves the field through the accepted Self substitution;
	 * the first body uses the outer IH, the second shadows it with an inner IH. */
	const char *nested[] = {
		"r:=(\\n:Nat=>n @zero=>Nat.zero @succ k=>(k @zero=>*k @succ j=>*k)) (Nat.succ (Nat.succ Nat.zero));",
		"r:=(\\n:Nat=>n @zero=>Nat.zero @succ k=>(k @zero=>Nat.zero @succ k=>*k)) (Nat.succ (Nat.succ Nat.zero));"
	};
	for (size_t i = 0; i < sizeof(nested) / sizeof(*nested); ++i) {
		const struct pg_evidence *term = complete(&synthesis, request(&synthesis, named, nested[i]), PG_SYNTHESIS_DONE);
		const struct pg_evidence *result = complete(&synthesis,
			pg_synthesis_return(&synthesis, empty, term), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(result)->core == pg_evidence_subject(zero)->core);
	}
	complete(&synthesis, request(&synthesis, named, "r:=Nat.Alias;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, named, "r:=succ;"), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *other_job = request(&synthesis, root, "Other:=@{zero:*; succ:*->*;};");
	complete(&synthesis, other_job, PG_SYNTHESIS_DONE);
	named = pg_synthesis_name(&synthesis, named,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Other", .length = 5}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(other_job)});
	complete(&synthesis, request(&synthesis, named, "r:=Nat.succ Other.zero;"), PG_SYNTHESIS_REJECTED);
	const char *matches[] = {
		"r:={Nat.zero;} @zero=>Nat.zero @succ k=>k;",
		"r:=(Nat.succ Nat.zero) @zero=>Nat.zero @succ k=>k;",
		"r:=(\\n:Nat => n @succ k => k @zero => Nat.zero) (Nat.succ Nat.zero);",
		"r:=Nat.zero @Alias.zero => Nat.zero @Nat.succ k => k;",
		"r:=((\\n:Nat => n @zero => (\\m:Nat=>m) @succ k => (\\m:Nat=>m)) Nat.zero) Nat.zero;",
		"r:=({Nat.succ Nat.zero;} @zero=>Nat.zero @succ k=>{k;}) @zero=>Nat.zero @succ k=>k;"
	};
	for (size_t i = 0; i < sizeof(matches) / sizeof(*matches); ++i) {
		const struct pg_evidence *term = complete(&synthesis, request(&synthesis, named, matches[i]), PG_SYNTHESIS_DONE);
		if (i < 2) assert(pg_evidence_rule(term) == PG_FOLD_ELIM);
		const struct pg_evidence *result = complete(&synthesis,
			pg_synthesis_return(&synthesis, empty, term), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(result)->core == pg_evidence_subject(zero)->core);
		assert(pg_evidence_classifier(result) == pg_evidence_subject(nat)->core);
	}
	/* Source validation must use the existing checked field/IH scopes, not
	 * create fresh binders and discard a second branch signature. */
	const char *scoped_matches[] = {
		"r:=Nat.zero @zero=>Nat.zero @succ k=>k;",
		"r:=Nat.zero @zero=>Nat.zero @succ k=>*k;"
	};
	for (size_t i = 0; i < 4; ++i) {
		struct pg_synthesis_job *job = request(&synthesis, named, scoped_matches[i % 2]);
		for (size_t steps = 0; pg_synthesis_status(job) == PG_SYNTHESIS_PENDING; ++steps) {
			assert(steps < 10000);
			pg_synthesis_advance(&synthesis, i < 2 ? 1 : 64);
		}
		assert(pg_synthesis_status(job) == PG_SYNTHESIS_DONE);
		const struct pg_evidence *term = pg_synthesis_result(job);
		struct pg_elimination_inputs input;
		assert(!pg_elimination_view(typing, term, &input));
		/* Reuse this derivation's inputs, not another accepted proof of the
		 * same occurrence selected by the structural elimination view. */
		input.motive = pg_evidence_premise(term, 0);
		input.formation = pg_evidence_premise(term, 1);
		input.parameters = pg_evidence_premise(term, 2);
		input.motive_context = pg_evidence_premise(term, 4);
		for (size_t j = 0; j < input.count; ++j) {
			const struct pg_object *constructor = pg_data_constructor(nat_layout, j);
			struct pg_synthesis_input f = checked_input(input.formation);
			struct pg_synthesis_input p = checked_input(input.parameters);
			struct pg_synthesis_job *scope = i % 2
				? pg_synthesis_induction_scope(&synthesis, f, constructor, p,
					(struct pg_synthesis_input){.checked = input.motive_context}, (struct pg_synthesis_input){.checked = input.motive})
				: pg_synthesis_constructor_scope(&synthesis, f, constructor, p);
			assert(pg_synthesis_status(scope) == PG_SYNTHESIS_DONE);
			if (i % 2) {
				const struct pg_induction_allocation *allocation = pg_evidence_induction_allocation(term);
				assert(allocation && allocation->count == input.count);
				assert(allocation->clauses[j] == pg_evidence_context(pg_synthesis_result(scope)));
			}
			size_t proofs = typing->proofs.count, contexts = typing->contexts.count;
			assert(pg_prove_match_branch_type(typing, input.formation, constructor, input.parameters,
				input.motive_context, input.motive, pg_synthesis_result(scope)));
			assert(typing->proofs.count == proofs && typing->contexts.count == contexts);
		}
	}
	/* An induction also adapts branches that bind recursive fields but never
	 * use their IHs. Keep field order and discard only the unused assumptions. */
	{
		struct pg_synthesis_job *tree = request(&synthesis, named,
			"Tree:=@{leaf:*; left:*->*; right:*->*; fork:*->*->*;};");
		complete(&synthesis, tree, PG_SYNTHESIS_DONE);
		const struct pg_source_scope *tree_scope = pg_synthesis_name(&synthesis, named,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Tree", .length = 4}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(tree)});
		const char *cases[] = {
			"r:=(\\t:Tree=>t @leaf=>Tree.leaf @left k=>Tree.left *k @right k=>k @fork a b=>b) (Tree.left (Tree.right (Tree.left Tree.leaf)));",
			"r:=(\\t:Tree=>t @leaf=>Tree.leaf @left k=>Tree.left *k @right k=>k @fork a b=>b) (Tree.fork Tree.leaf (Tree.left (Tree.left Tree.leaf)));"
		};
		const struct pg_evidence *expected = complete(&synthesis, request(&synthesis, tree_scope,
			"r:=Tree.left (Tree.left Tree.leaf);"), PG_SYNTHESIS_DONE);
		expected = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, expected), PG_SYNTHESIS_DONE);
		for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
			const struct pg_evidence *result = complete(&synthesis,
				request(&synthesis, tree_scope, cases[i]), PG_SYNTHESIS_DONE);
			result = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, result), PG_SYNTHESIS_DONE);
			assert(pg_evidence_subject(result)->core == pg_evidence_subject(expected)->core);
		}
	}
	const char *bad_matches[] = {
		"r:=Nat.zero @zero=>Nat.zero;",
		"r:=Nat.zero @zero=>Nat.zero @zero=>Nat.zero;",
		"r:=Nat.zero @zero k=>Nat.zero @succ k=>k;",
		"r:=Nat.zero @zero=>k @succ k=>k;",
		"r:=Nat.zero @Other.zero=>Nat.zero @succ k=>k;",
		"r:=Nat.zero @missing=>Nat.zero @succ k=>k;"
	};
	for (size_t i = 0; i < sizeof(bad_matches) / sizeof(*bad_matches); ++i)
		complete(&synthesis, request(&synthesis, named, bad_matches[i]), PG_SYNTHESIS_REJECTED);
	const struct pg_operation_declaration *choose = pg_operation_declaration(typing, nat, nat);
	const struct pg_source_scope *effect_scope = pg_synthesis_name(&synthesis, named,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Choose", .length = 6}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pg_synthesis_operation(&synthesis, choose))});
	struct pg_synthesis_job *box = request(&synthesis, effect_scope,
		"Box:=\\bound:Nat=>@{mk:Nat->*;};");
	complete(&synthesis, box, PG_SYNTHESIS_DONE);
	const struct pg_source_scope *box_scope = pg_synthesis_name(&synthesis, effect_scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Box", .length = 3}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(box)});
	complete(&synthesis, request(&synthesis, box_scope,
		"r:=(Box (Nat.succ Nat.zero)).mk Nat.zero;"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, box_scope,
		"r:=(Box (Choose Nat.zero)).mk Nat.zero;"), PG_SYNTHESIS_UNSUPPORTED);
	const struct pg_evidence *effect_match = complete(&synthesis, request(&synthesis, effect_scope,
		"r:=(Choose Nat.zero) @zero=>Nat.zero @succ k=>k;"), PG_SYNTHESIS_DONE);
	const struct pg_effect_row *match_effects;
	const struct pg_term *match_result;
	assert(total_effect_type_view(pg_evidence_classifier(effect_match), &match_effects, &match_result));
	assert(match_result == pg_evidence_subject(nat)->core);
	assert(pg_effect_count(match_effects) == 1 && pg_effect_contains(match_effects, pg_operation_label(choose)) == 1);
	const struct pg_evidence *effect_function = complete(&synthesis, request(&synthesis, effect_scope,
		"r:={f:={Choose Nat.zero; &(\\n:Nat=>n);}; f Nat.zero;};"), PG_SYNTHESIS_DONE);
	assert(total_effect_type_view(pg_evidence_classifier(effect_function), &match_effects, &match_result));
	assert(match_result == pg_evidence_subject(nat)->core);
	assert(pg_effect_count(match_effects) == 1 && pg_effect_contains(match_effects, pg_operation_label(choose)) == 1);
	struct pg_synthesis_job *acc = request(&synthesis, effect_scope,
		"Acc:=\\A:@=>\\R:A->A->@=>@\\subject:A=>{acc:(x:A)->((y:A)->R y x->* y)->* x;};");
	complete(&synthesis, acc, PG_SYNTHESIS_DONE);
	const struct pg_source_scope *acc_scope = pg_synthesis_name(&synthesis, effect_scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Acc", .length = 3}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(acc)});
	complete(&synthesis, request(&synthesis, acc_scope,
		"r:=\\A:@=>\\R:A->A->@=>\\P:A->@=>"
		"\\step:(x:A)->((y:A)->R y x->P y)->P x=>"
		"\\subject:A=>\\proof:Acc A R subject=>proof @acc x down=>"
		"{stepAtX:=&(step x); stepAtX &(*down);};"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, acc_scope,
		"r:=\\A:@=>\\R:A->A->@=>\\P:A->@=>"
		"\\step:(x:A)->((y:A)->R y x->P y)->P x=>"
		"\\subject:A=>\\proof:Acc A R subject=>proof @acc x down=>"
		"{Choose Nat.zero; stepAtX:=&(step x); stepAtX &(*down);};"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *handled_match = complete(&synthesis, request(&synthesis, effect_scope,
		"r:=((Choose Nat.zero) @zero=>Nat.zero @succ k=>k) @Choose req resume=>resume req @#return x=>x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *handled_result = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, handled_match), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(handled_result)->core == pg_evidence_subject(zero)->core);
	const struct pg_evidence *effect_induction = complete(&synthesis, request(&synthesis, effect_scope,
		"r:=(\\n:Nat=>n @zero=>Choose Nat.zero @succ k=>Nat.succ *k) (Nat.succ Nat.zero);"), PG_SYNTHESIS_DONE);
	assert(total_effect_type_view(pg_evidence_classifier(effect_induction), &match_effects, &match_result));
	assert(match_result == pg_evidence_subject(nat)->core);
	assert(pg_effect_count(match_effects) == 1 && pg_effect_contains(match_effects, pg_operation_label(choose)) == 1);
	const struct pg_evidence *handled_induction = complete(&synthesis, request(&synthesis, effect_scope,
		"r:=((\\n:Nat=>n @zero=>Choose Nat.zero @succ k=>Nat.succ *k) (Nat.succ Nat.zero)) @Choose req resume=>resume req @#return x=>x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *induction_result = complete(&synthesis,
		pg_synthesis_nf(&synthesis, empty, handled_induction), PG_SYNTHESIS_DONE);
	const struct pg_evidence *one_result = complete(&synthesis, request(&synthesis, named,
		"r:=Nat.succ Nat.zero;"), PG_SYNTHESIS_DONE);
	one_result = complete(&synthesis, pg_synthesis_nf(&synthesis, empty, one_result), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(induction_result)->core == pg_evidence_subject(one_result)->core);
	struct pg_synthesis_job *list = request(&synthesis, named, "List:=&(\\A:@=>@{nil:*; cons:A->*->*;});");
	complete(&synthesis, list, PG_SYNTHESIS_DONE);
	named = pg_synthesis_name(&synthesis, named,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "List", .length = 4}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(list)});
	complete(&synthesis, request(&synthesis, named,
		"r:=\\xs:List Nat => xs @nil=>Nat.zero @cons x rest=>x;"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, named, "r:=(List Nat).nil;"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, named,
		"r:=(List Nat).cons Nat.zero (List Nat).nil;"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, named,
		"r:=\\x:Nat => (List Nat).cons x (List Nat).nil;"), PG_SYNTHESIS_DONE);
	alias = request(&synthesis, named, "L:=List Nat;");
	complete(&synthesis, alias, PG_SYNTHESIS_DONE);
	/* Constructor scope/value synthesis extends the accepted parameter map,
	 * without reconstructing or reconverting its existing image evidence. */
	struct pg_inductive_instance list_instance;
	const struct pg_evidence *list_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, pg_synthesis_result(alias)), PG_SYNTHESIS_DONE);
	struct pg_pending *list_instance_job = pg_synthesis_inductive_instance(&synthesis,
		checked_input(pg_prove_value_type(typing, list_value)));
	complete_pending(&synthesis, list_instance_job, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_inductive_instance_result(list_instance_job, &list_instance));
	const struct pg_evidence *list_parameters = list_instance.parameters;
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_object *constructor = pg_data_constructor(pg_data_schema_layout(list_instance.schema), i);
		const struct pg_evidence *map = complete(&synthesis, pg_synthesis_constructor_scope(&synthesis,
			(struct pg_synthesis_input){.checked = list_instance.formation}, constructor,
			(struct pg_synthesis_input){.checked = list_parameters}), PG_SYNTHESIS_DONE);
		while (pg_evidence_context_map(map)->count > pg_evidence_context_map(list_parameters)->count)
			map = pg_evidence_premise(map, 2);
		assert(map == list_parameters);
		struct pg_synthesis_job *member = pg_synthesis_constructor_value(&synthesis,
			(struct pg_synthesis_input){.checked = list_instance.formation}, constructor, (struct pg_synthesis_input){.checked = list_parameters});
		const struct pg_evidence *result = complete(&synthesis, member, PG_SYNTHESIS_DONE);
		if (!i) assert(pg_evidence_premise(result, 2) == list_parameters);
		size_t proofs = typing->proofs.count, jobs = synthesis.jobs.count;
		assert(complete(&synthesis, member, PG_SYNTHESIS_DONE) == result);
		assert(typing->proofs.count == proofs && synthesis.jobs.count == jobs);
	}
	named = pg_synthesis_name(&synthesis, named,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "L", .length = 1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(alias)});
	complete(&synthesis, request(&synthesis, named, "r:=L.nil;"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, named, "r:=L.missing;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, named,
		"r:=(List Nat).cons Other.zero (List Nat).nil;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *head = complete(&synthesis, request(&synthesis, named,
		"r:=((List Nat).cons Nat.zero L.nil) @nil=>Nat.zero @cons x rest=>x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *head_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, empty, head), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(head_value)->core == pg_evidence_subject(zero)->core);
	const struct pg_evidence *length = complete(&synthesis, request(&synthesis, named,
		"r:=(\\xs:List Nat=>xs @cons x rest=>Nat.succ *rest @nil=>Nat.zero) ((List Nat).cons Nat.zero ((List Nat).cons Nat.zero L.nil));"),
		PG_SYNTHESIS_DONE);
	const struct pg_evidence *length_nf = complete(&synthesis,
		pg_synthesis_nf(&synthesis, empty, length), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(pg_prove_return_value(typing, length_nf))->core == pg_evidence_subject(two)->core);
	const struct pg_evidence *direct_length = complete(&synthesis, request(&synthesis, named,
		"r:=((List Nat).cons Nat.zero ((List Nat).cons Nat.zero L.nil)) @cons x rest=>Nat.succ *rest @nil=>Nat.zero;"),
		PG_SYNTHESIS_DONE);
	const struct pg_evidence *direct_nf = complete(&synthesis,
		pg_synthesis_nf(&synthesis, empty, direct_length), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(pg_prove_return_value(typing, direct_nf))->core == pg_evidence_subject(two)->core);
	complete(&synthesis, request(&synthesis, named,
		"r:=\\A:@=>\\x:A=>((List A).cons x ((List A).cons x (List A).nil)) @cons y rest=>Nat.succ *rest @nil=>Nat.zero;"),
		PG_SYNTHESIS_DONE);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("source declarations: nominal formation, conditional universe candidates, no early publication and reuse passed");
}

static void source_schemas(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(pg_whnf_work_init(&work, typing->graph) == 0);
	assert(pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_syntax *source = expression_syntax(typing->graph,
		"Box:=\\A:@ => @\\i:A => {one:(x:A)->* x; two:(x:A)->(y:A)->* y;};");
	struct pg_synthesis_job *parameters = pg_synthesis_telescope(&synthesis, root, source);
	const struct pg_evidence *parameter_context = complete(&synthesis, parameters, PG_SYNTHESIS_DONE);
	const struct pg_source_scope *scope = pg_synthesis_telescope_scope(parameters);
	const struct pg_syntax *declaration = pg_synthesis_telescope_body(parameters);
	size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
	struct pg_synthesis_job *job = pg_synthesis_data_schema(&synthesis, scope, declaration);
	assert(job && pg_synthesis_data_schema(&synthesis, scope, declaration) == job);
	assert(pg_synthesis_work_role(job)->size <= 12 * sizeof(void *));
	assert(job->input_count == 2 && job->inputs[0] == scope && job->inputs[1] == declaration);
	assert(!pg_synthesis_schema_members(job) && !pg_synthesis_schema_allocation(job));
	pg_synthesis_advance(&synthesis, 0);
	assert(pg_synthesis_status(job) == PG_SYNTHESIS_PENDING);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	assert(!pg_synthesis_schema_result(job));
	unsigned transitions = 0;
	while (pg_synthesis_status(job) == PG_SYNTHESIS_PENDING) {
		assert(++transitions < 10000);
		assert(!pg_synthesis_schema_result(job) && !pg_synthesis_result(job));
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(pg_synthesis_status(job) == PG_SYNTHESIS_DONE && !pg_synthesis_result(job));
	const struct pg_data_schema *schema = pg_synthesis_schema_result(job);
	assert(schema);
	const struct source_constructor *members = pg_synthesis_schema_members(job);
	assert(members && pg_synthesis_schema_allocation(job) == pg_data_schema_declaration(schema));
	assert(pg_synthesis_allocation_object(&synthesis, job) == pg_data_declaration_family(pg_data_schema_declaration(schema)));
	uint64_t field_level;
	assert(!pg_data_schema_field_level(schema, &field_level) && field_level == 0);
	const struct pg_data_layout *layout = pg_data_schema_layout(schema);
	assert(pg_data_constructor(layout, 0) && pg_data_constructor(layout, 1) && !pg_data_constructor(layout, 2));
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_object *ctor = pg_data_constructor(layout, i);
		assert(pg_synthesis_work_role(members[i].producer)->size == 2 * sizeof(void *));
		assert(members[i].producer->inputs[0] == scope && members[i].producer->inputs[2] == members[i].telescope);
		assert(pg_synthesis_result(members[i].producer) == pg_data_schema_result(schema, ctor));
		const struct pg_evidence *fields = pg_data_schema_fields(schema, ctor);
		size_t count;
		assert(pg_context_extension_size(pg_evidence_context(fields), pg_evidence_context(parameter_context), &count) == 0);
		assert(count == i + 1);
		const struct pg_evidence *map = pg_data_schema_result(schema, ctor);
		assert(pg_evidence_context_map(map)->count == 2);
		assert(pg_evidence_subject(pg_substitution_image_at(typing, map, 1))->core == pg_reference(typing->graph, pg_evidence_context(fields)->binder));
	}
	terms = typing->graph->terms.count; proofs = typing->proofs.count;
	uint64_t steps = synthesis.steps;
	assert(pg_synthesis_data_schema(&synthesis, scope, declaration) == job);
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_schema_result(job) == schema && synthesis.steps == steps);
	assert(pg_synthesis_schema_members(job) == members);
	assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
	struct pg_synthesis_job *other = pg_synthesis_data_schema(&synthesis, scope,
		expression_syntax(typing->graph, "Other:=@\\i:A=>{one:(x:A)->* x; two:(x:A)->(y:A)->* y;};"));
	complete(&synthesis, other, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_schema_result(other) != schema);
	assert(pg_data_constructor(pg_data_schema_layout(pg_synthesis_schema_result(other)), 0) != pg_data_constructor(layout, 0));
	struct pg_synthesis_job *restored_indices = pg_synthesis_data_schema_at(&synthesis, scope,
		expression_syntax(typing->graph, "Restored:=@\\i:A=>{one:(x:A)->* x; two:(x:A)->(y:A)->* y;};"),
		pg_data_schema_declaration(schema));
	assert(pg_synthesis_schema_allocation(restored_indices) == pg_data_schema_declaration(schema));
	assert(!pg_synthesis_schema_members(restored_indices) && !pg_synthesis_schema_result(restored_indices));
	complete(&synthesis, restored_indices, PG_SYNTHESIS_DONE);
	assert(pg_data_schema_declaration(pg_synthesis_schema_result(restored_indices)) == pg_data_schema_declaration(schema));
	const char *changed_telescopes[] = {
		"D:=@{one:(x:A)->*; two:(x:A)->(y:A)->*;};",
		"D:=@\\i:A=>\\j:A=>{one:(x:A)->* x x; two:(x:A)->(y:A)->* y y;};",
		"D:=@\\i:A=>{one:(x:A)->(z:A)->* x; two:(x:A)->(y:A)->* y;};",
		"D:=@\\i:A=>{one:(x:A)->* x; two:(x:A)->* x;};"
	};
	for (size_t i = 0; i < sizeof(changed_telescopes) / sizeof(*changed_telescopes); ++i) {
		struct pg_synthesis_job *changed = pg_synthesis_data_schema_at(&synthesis, scope,
			expression_syntax(typing->graph, changed_telescopes[i]), pg_data_schema_declaration(schema));
		complete(&synthesis, changed, PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_schema_result(changed));
	}
	assert(pg_synthesis_data_schema_at(&synthesis, scope, declaration, pg_data_schema_declaration(schema)) == job);
	assert(!pg_synthesis_data_schema_at(&synthesis, scope, declaration,
		pg_data_schema_declaration(pg_synthesis_schema_result(other))));
	/* Reuse allocation identity, but synthesize dependent fields afresh. */
	{
		const char *text = "D:=@{mk:(A:@)->A->*;};";
		struct pg_synthesis_job *original = pg_synthesis_data_schema(&synthesis, root, expression_syntax(typing->graph, text));
		complete(&synthesis, original, PG_SYNTHESIS_DONE);
		const struct pg_data_schema *original_schema = pg_synthesis_schema_result(original);
		const struct pg_data_declaration *allocation = pg_data_schema_declaration(original_schema);
		const char *variants[] = {text, "D:=@{mk:(A:@)->@->*;};"};
		for (size_t i = 0; i < 2; ++i) {
			const struct pg_syntax *restored = expression_syntax(typing->graph, variants[i]);
			struct pg_synthesis_job *checked = pg_synthesis_data_schema_at(&synthesis, root, restored, allocation);
			complete(&synthesis, checked, i ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE);
			if (!i) assert(pg_data_schema_declaration(pg_synthesis_schema_result(checked)) == allocation);
			else assert(!pg_synthesis_schema_result(checked));
		}
	}
	const char *empty[] = {"Empty:=@{};", "Flag:=@{off:*; on:*;};"};
	for (size_t i = 0; i < 2; ++i) {
		struct pg_synthesis_job *simple = pg_synthesis_data_schema(&synthesis, root, expression_syntax(typing->graph, empty[i]));
		complete(&synthesis, simple, PG_SYNTHESIS_DONE);
		const struct pg_data_schema *result = pg_synthesis_schema_result(simple);
		assert(result && !pg_evidence_context(pg_data_schema_indices(result)));
		assert(!pg_data_constructor(pg_data_schema_layout(result), i * 2));
		const struct pg_data_declaration *allocation = pg_data_schema_declaration(result);
		const struct pg_syntax *restored = expression_syntax(typing->graph, empty[i]);
		struct pg_synthesis_job *checked = pg_synthesis_data_schema_at(&synthesis, root, restored, allocation);
		assert(checked && !pg_synthesis_schema_result(checked));
		assert(pg_synthesis_data_schema(&synthesis, root, restored) == checked);
		complete(&synthesis, checked, PG_SYNTHESIS_DONE);
		assert(pg_data_schema_declaration(pg_synthesis_schema_result(checked)) == allocation);
		struct pg_synthesis_job *changed = pg_synthesis_data_schema_at(&synthesis, root,
			expression_syntax(typing->graph, empty[1 - i]), allocation);
		complete(&synthesis, changed, PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_schema_result(changed));
	}
	/* Admission must use synthesized field formations, including pure type
	 * computations, rather than guessing a universe from source syntax. */
	const char *type_fields[] = {"D:=@{mk:@->*;};", "D:=@{mk:((\\X:@=>@) A)->*;};"};
	for (size_t i = 0; i < sizeof(type_fields) / sizeof(*type_fields); ++i) {
		struct pg_synthesis_job *typed = pg_synthesis_data_schema(&synthesis, scope,
			expression_syntax(typing->graph, type_fields[i]));
		complete(&synthesis, typed, PG_SYNTHESIS_DONE);
		const struct pg_data_schema *result = pg_synthesis_schema_result(typed);
		assert(result && !pg_synthesis_result(typed));
		assert(!pg_data_schema_field_level(result, &field_level) && field_level == 1);
	}
	const char *bad[] = {
		"D:=@{a:*; a:*;};", "D:=@{a:*; b:Missing;};", "D:=@{a:Missing->*;};",
		"D:=@\\i:A=>{a:*;};", "D:=@\\i:A=>{a:i->* i;};", "D:=@{a:\\x:A=>*;};",
		"D:=@{mk:((\\X:@=>X) (@))->*;};"
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
		struct pg_synthesis_job *failed = pg_synthesis_data_schema(&synthesis, scope, expression_syntax(typing->graph, bad[i]));
		complete(&synthesis, failed, PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_schema_result(failed));
	}
	struct pg_synthesis_job *recursive = pg_synthesis_data_schema(&synthesis, root,
		expression_syntax(typing->graph, "Nat:=@{zero:*; succ:*->*;};"));
	complete(&synthesis, recursive, PG_SYNTHESIS_UNSUPPORTED);
	assert(!pg_synthesis_schema_result(recursive));
	/* Check recursive fields conditionally, without admitting the fixpoint. */
	const struct pg_evidence *empty_context = pg_prove_empty_context(typing);
	const struct pg_object *self = pg_binder(typing->graph);
	const struct pg_evidence *self_context = pg_prove_context_extension(typing, empty_context, self,
		pg_prove_universe(typing, empty_context, 0));
	const struct pg_source_scope *self_scope = pg_synthesis_bind(&synthesis, root,
		(struct pg_token){.kind = '*'}, self, checked_input(self_context));
	assert(self_scope && pg_synthesis_bind(&synthesis, root,
		(struct pg_token){.kind = '*', .text = "*", .length = 1}, self, checked_input(self_context)) == self_scope);
	const struct pg_evidence *self_type = complete(&synthesis,
		request(&synthesis, self_scope, "S:=*;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(self_type) == pg_evidence_context(self_context));
	assert(pg_evidence_subject(self_type)->core == pg_reference(typing->graph, self));
	assert(!pg_prove_projection(typing, empty_context, self_type));
	struct pg_synthesis_job *conditional = pg_synthesis_data_schema(&synthesis, self_scope,
		expression_syntax(typing->graph, "Nat:=@{zero:*; succ:*->*;};"));
	complete(&synthesis, conditional, PG_SYNTHESIS_DONE);
	const struct pg_data_schema *conditional_schema = pg_synthesis_schema_result(conditional);
	const struct source_constructor *conditional_members = pg_synthesis_schema_members(conditional);
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *result = pg_synthesis_result(conditional_members[i].producer);
		assert(result && pg_evidence_judgement(result) == PG_JUDGEMENT_SUBSTITUTION);
		borrowed_result(conditional_members[i].producer, result);
	}
	assert(conditional_schema && !pg_synthesis_result(conditional));
	assert(pg_evidence_context(pg_data_schema_indices(conditional_schema)) == pg_evidence_context(self_context));
	assert(pg_data_schema_positive(conditional_schema, self) == 1);
	assert(!pg_data_schema_field_level(conditional_schema, &field_level) && field_level == 0);
	const struct pg_object *successor = pg_data_constructor(pg_data_schema_layout(conditional_schema), 1);
	const struct pg_evidence *successor_fields = pg_data_schema_fields(conditional_schema, successor);
	assert(pg_evidence_context(successor_fields)->declared_type == pg_reference(typing->graph, self));
	assert(pg_evidence_context(successor_fields)->parent == pg_evidence_context(self_context));
	const struct pg_evidence *admitted = pg_prove_inductive_type(typing, conditional_schema);
	assert(admitted && !pg_evidence_context(admitted));
	const struct pg_source_scope *nat_scope = pg_synthesis_name(&synthesis, root,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Nat", .length = 3}, (struct pg_synthesis_input){.checked = admitted});
	const struct pg_evidence *parameter_map = pg_prove_substitution(typing, empty_context, empty_context, 0, NULL);
	const struct pg_evidence *zero_value = pg_prove_constructor(typing, admitted,
		pg_data_constructor(pg_data_schema_layout(conditional_schema), 0), parameter_map, 0, NULL);
	assert(zero_value);
	nat_scope = pg_synthesis_name(&synthesis, nat_scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "zero", .length = 4}, (struct pg_synthesis_input){.checked = zero_value});
	assert(nat_scope);
	const struct pg_evidence *application = complete(&synthesis,
		request(&synthesis, nat_scope, "v:=(\\n:Nat=>n) zero;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_classifier(application) == total_return_type(typing->graph, pg_evidence_subject(admitted)->core));
	const struct pg_evidence *succ_function = pg_prove_constructor_function(typing,
		admitted, successor, parameter_map);
	assert(succ_function);
	/* Field recovery follows constructor evidence, not an untyped APP slot. */
	{
		const struct pg_object *field = pg_evidence_context(successor_fields)->binder;
		const struct pg_evidence *one = pg_prove_constructor(typing, admitted, successor,
			parameter_map, 1, &zero_value);
		assert(one && pg_prove_constructor_field(typing, one, field) == zero_value);
		assert(!pg_prove_constructor_field(typing, one, self));
		assert(!pg_prove_constructor_field(typing, one, pg_binder(typing->graph)));
		assert(!pg_prove_constructor_field(typing, zero_value, field));
		assert(!pg_prove_constructor_field(typing, NULL, field));
		const struct pg_evidence *returned = pg_prove_return_value(typing,
			pg_prove_application_body(typing, succ_function, zero_value));
		assert(returned && pg_prove_constructor_field(typing, returned, field));
		same_judgement(pg_prove_constructor_field(typing, returned, field), zero_value);
		const struct pg_object *variable = pg_binder(typing->graph);
		const struct pg_evidence *scope = pg_prove_context_extension(typing, empty_context, variable, admitted);
		const struct pg_evidence *neutral = pg_prove_variable(typing, scope, variable);
		assert(neutral && !pg_prove_constructor_field(typing, neutral, field));
		const struct pg_evidence *projected = pg_prove_projection(typing, scope, one);
		same_judgement(pg_prove_constructor_field(typing, projected, field),
			pg_prove_projection(typing, scope, zero_value));
		const struct pg_evidence *parameters = pg_prove_substitution_projection(typing, empty_context, scope);
		const struct pg_evidence *generic = pg_prove_constructor(typing, admitted, successor, parameters, 1, &neutral);
		const struct pg_evidence *substitution = pg_prove_substitution_pair(typing, parameter_map, scope, zero_value);
		const struct pg_evidence *specialized = pg_prove_reindex(typing, substitution, generic);
		same_judgement(pg_prove_constructor_field(typing, specialized, field), zero_value);
		const struct pg_evidence *box_type = complete(&synthesis,
			request(&synthesis, root, "D:=@{mk:(A:@)->A->*;};"), PG_SYNTHESIS_DONE);
		struct pg_inductive_instance box;
		assert(pg_inductive_instance(typing, box_type, &box));
		const struct pg_object *mk = pg_data_constructor(pg_data_schema_layout(box.schema), 0);
		const struct pg_evidence *values[] = {pg_prove_type_value(typing, admitted), zero_value};
		const struct pg_evidence *packed = pg_prove_constructor(typing, box.formation, mk, box.parameters, 2, values);
		const struct pg_context *members = pg_evidence_context(pg_data_schema_fields(box.schema, mk));
		assert(packed);
		same_judgement(pg_prove_constructor_field(typing, packed, members->binder), zero_value);
		same_judgement(pg_prove_constructor_field(typing, packed, members->parent->binder), values[0]);
		assert(!pg_prove_constructor_field(typing, packed, field));
		/* Normalizing the type field does not silently retag a dependent value.
		 * An explicit conversion connects its retained classifier to the current
		 * telescope instance, preserving the original evidence as a premise. */
		const struct pg_evidence *type_redex = pg_prove_total_pure_value(typing,
			pg_prove_return_contract(typing, PG_TOTALITY_TOTAL, values[0]));
		const struct pg_evidence *redex_formation = pg_prove_value_type(typing, type_redex);
		struct pg_conversion conversion;
		assert(redex_formation && !pg_conversion_init(&conversion, &work,
			pg_evidence_classifier(zero_value), pg_evidence_subject(redex_formation)->core));
		assert(pg_conversion_advance(&conversion, 10000) == PG_CONVERSION_EQUAL);
		const struct pg_evidence *converted_zero = pg_prove_conversion(typing, zero_value,
			redex_formation, pg_conversion_certificate(&conversion));
		const struct pg_evidence *redex_fields[] = {type_redex, converted_zero};
		const struct pg_evidence *redex_box = pg_prove_constructor(typing,
			box.formation, mk, box.parameters, 2, redex_fields);
		assert(redex_box);
		struct pg_nf_job *nf = pg_nf_request(&work, &pg_pure_policy, pg_evidence_subject(redex_box)->core);
		assert(pg_nf_advance(nf, 10000) == PG_NF_DONE);
		const struct pg_evidence *normal_box = pg_prove_normalization(typing, redex_box, pg_nf_certificate(nf));
		assert(normal_box && pg_evidence_subject(normal_box)->core == pg_evidence_subject(packed)->core);
		const struct pg_evidence *type_field = pg_prove_constructor_field(typing, normal_box, members->parent->binder);
		const struct pg_evidence *value_field = pg_prove_constructor_field(typing, normal_box, members->binder);
		assert(type_field && pg_evidence_subject(type_field)->core == pg_evidence_subject(values[0])->core);
		assert(value_field && value_field != converted_zero && pg_evidence_rule(value_field) == PG_TYPE_CONVERSION);
		assert(pg_evidence_premise(value_field, 0) == converted_zero);
		assert(pg_evidence_classifier(converted_zero) == pg_evidence_subject(type_redex)->core);
		assert(pg_evidence_classifier(value_field) == pg_evidence_subject(admitted)->core);
		const struct pg_evidence *current_fields[] = {type_field, value_field};
		assert(pg_prove_constructor(typing, box.formation, mk, box.parameters, 2, current_fields));
		proofs = typing->proofs.count;
		assert(pg_prove_constructor_field(typing, normal_box, members->binder) == value_field);
		assert(typing->proofs.count == proofs);
		pg_conversion_destroy(&conversion);
	}
	/* Retaining field allocation does not accept retained field typing->graph. */
	const struct pg_evidence *saved_map = pg_prove_constructor_scope(typing, admitted, successor, parameter_map);
	assert(saved_map);
	const struct pg_context *saved_fields = pg_evidence_context(pg_evidence_premise(saved_map, 1));
	const struct pg_evidence *wrong_field = pg_prove_context_extension(typing, empty_context,
		saved_fields->binder, pg_prove_universe(typing, empty_context, 0));
	assert(wrong_field && pg_evidence_context(wrong_field) != saved_fields);
	assert(pg_prove_constructor_scope_at(typing, admitted, successor, parameter_map, saved_fields) == saved_map);
	assert(pg_prove_constructor_scope_at(typing, admitted, successor, parameter_map,
		pg_evidence_context(wrong_field)) == saved_map);
	assert(!pg_prove_constructor_scope_at(typing, admitted, successor, parameter_map, NULL));
	{
		struct pg_synthesis direct;
		assert(!pg_synthesis_init(&direct, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		size_t jobs = direct.jobs.count, proofs = typing->proofs.count, terms = typing->graph->terms.count;
		struct pg_synthesis_job *member = pg_synthesis_constructor_from_scope(&direct,
			admitted, successor, parameter_map, saved_map);
		assert(member && direct.jobs.count == jobs + 1 && !direct.steps);
		assert(typing->proofs.count == proofs && typing->graph->terms.count == terms);
		const struct pg_evidence *ready;
		assert(pg_synthesis_constructor_ready_scope(&direct, member, &ready) == 1 && ready == saved_map);
		struct pg_synthesis_input fields = pg_synthesis_constructor_fields(member);
		assert(fields.checked == saved_map && !fields.pending);
		assert(!pg_synthesis_constructor_callable(&direct, member).source);
		assert(pg_synthesis_work_role(member)->size == sizeof(fields) + sizeof(void *));
		struct pg_constructor_input input;
		assert(!pg_synthesis_constructor_input(&direct, member, &input));
		assert(input.formation.checked == admitted && !input.formation.pending);
		assert(input.parameters.checked == parameter_map && !input.parameters.pending);
		assert(input.allocated && input.fields == saved_fields && !input.prefix);
		assert(pg_synthesis_constructor_from_scope(&direct, admitted, successor, parameter_map, saved_map) == member);
		assert(pg_synthesis_constructor_value(&direct, checked_input(admitted), successor, checked_input(parameter_map)) == member);
		assert(pg_synthesis_constructor_value_at(&direct, admitted, successor, parameter_map, NULL, saved_fields) == member);
		assert(direct.jobs.count == jobs + 1);
		pg_synthesis_advance(&direct, 0);
		assert(!direct.steps && !pg_synthesis_result(member));
		complete(&direct, member, PG_SYNTHESIS_DONE);
		borrowed_result(member, pg_synthesis_result(member));
		jobs = direct.jobs.count;
		assert(pg_synthesis_constructor_value(&direct, checked_input(admitted), successor, checked_input(parameter_map)) == member);
		assert(!pg_synthesis_constructor_value(&direct, (struct pg_synthesis_input){admitted, pg_synthesis_pending(member)}, successor, checked_input(parameter_map)));
		assert(!pg_synthesis_constructor_scope(&direct, checked_input(admitted), successor, (struct pg_synthesis_input){0}));
		assert(!pg_synthesis_induction_scope(&direct, checked_input(admitted), successor,
			checked_input(parameter_map), checked_input(empty_context), (struct pg_synthesis_input){parameter_map, pg_synthesis_pending(member)}));
		assert(!pg_synthesis_constructor_scope(&synthesis, pending_input(member), successor, checked_input(parameter_map)));
		assert(!pg_synthesis_induction_scope(&synthesis, checked_input(admitted), successor,
			checked_input(parameter_map), checked_input(empty_context), pending_input(member)));
		assert(direct.jobs.count == jobs);
		pg_synthesis_destroy(&direct);
	}
	{
		struct pg_synthesis pending;
		assert(!pg_synthesis_init(&pending, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_derivation_input input;
		assert(!pg_derivation_input_header(admitted, &input));
		struct pg_synthesis_input *premises = pg_alloc(typing->graph, input.count * sizeof(*premises));
		assert(!input.count || premises);
		for (size_t i = 0; i < input.count; ++i)
			premises[i] = (struct pg_synthesis_input){.checked = pg_evidence_premise(admitted, i)};
		struct pg_synthesis_job *f = pg_synthesis_rule_inputs(&pending, &input, premises, NULL, NULL);
		struct pg_synthesis_job *p = pg_synthesis_substitution(&pending, checked_input(empty_context), checked_input(empty_context), 0, NULL);
		struct pg_synthesis_job *member = pg_synthesis_constructor_value(&pending, (struct pg_synthesis_input){.pending = pg_synthesis_pending(f)}, successor, (struct pg_synthesis_input){.pending = pg_synthesis_pending(p)});
		assert(member && !pg_synthesis_result(f) && !pg_synthesis_result(p));
		struct pg_synthesis_input fields = pg_synthesis_constructor_fields(member);
		assert(!fields.checked && fields.pending);
		assert(pg_pending_job(fields.pending) == pg_synthesis_constructor_scope(&pending, pending_input(f), successor, pending_input(p)));
		assert(!pg_synthesis_constructor_fields(f).checked && !pg_synthesis_constructor_fields(f).pending);
		assert(!pg_synthesis_constructor_callable(&pending, f).source);
		assert(!pg_synthesis_result(member) && !pending.steps);
		assert(pg_synthesis_constructor_value(&pending, (struct pg_synthesis_input){.pending = pg_synthesis_pending(f)}, successor, (struct pg_synthesis_input){.pending = pg_synthesis_pending(p)}) == member);
		assert(!pg_synthesis_constructor_value(&synthesis, (struct pg_synthesis_input){.pending = pg_synthesis_pending(f)}, successor, (struct pg_synthesis_input){.pending = pg_synthesis_pending(p)}));
		assert(pg_synthesis_constructor_scope_at(&pending, (struct pg_synthesis_input){.pending = pg_synthesis_pending(f)}, successor, (struct pg_synthesis_input){.pending = pg_synthesis_pending(p)}, NULL, saved_fields));
		struct pg_constructor_input restored_input;
		assert(!pg_synthesis_constructor_input(&pending, member, &restored_input));
		assert(restored_input.allocated && !restored_input.prefix && restored_input.fields == saved_fields);
		const struct pg_evidence *value = complete(&pending, member, PG_SYNTHESIS_DONE);
		struct pg_synthesis_input completed_fields = pg_synthesis_constructor_fields(member);
		assert(completed_fields.pending == fields.pending && !completed_fields.checked);
		const struct pg_term *field = pg_reference(typing->graph, saved_fields->binder);
		const struct pg_term *body = pg_application(typing->graph,
			pg_reference(typing->graph, successor), field);
		body = pg_application(typing->graph, pg_reference(typing->graph, &pg_return_operation), body);
		assert(pg_evidence_subject(value)->core == pg_lambda(typing->graph, saved_fields->binder, body));
		struct pg_synthesis_job *bad = pg_synthesis_constructor_value(&pending,
			(struct pg_synthesis_input){.checked = zero_value}, successor, (struct pg_synthesis_input){.pending = pg_synthesis_pending(p)});
		complete(&pending, bad, PG_SYNTHESIS_REJECTED);
		pg_synthesis_destroy(&pending);
	}
	for (unsigned mode = 0; mode < 4; ++mode) {
		struct pg_synthesis restored;
		assert(!pg_synthesis_init(&restored, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		struct pg_synthesis_input f = checked_input(admitted), p = checked_input(parameter_map);
		const struct pg_context *end = mode == 1 ? pg_evidence_context(wrong_field) : saved_fields;
		const struct pg_context *prefix = mode == 3 ? saved_fields : NULL;
		if (mode == 2) end = NULL;
		struct pg_synthesis_job *member = mode == 1
			? pg_synthesis_constructor_value_at(&restored, admitted, successor, parameter_map, prefix, end)
			: pg_synthesis_constructor_value(&restored, (struct pg_synthesis_input){.checked = admitted}, successor, (struct pg_synthesis_input){.checked = parameter_map});
		assert(member && !pg_synthesis_result(member));
		assert(restored.jobs.count == 2 && !restored.steps);
		assert(pg_synthesis_constructor_value(&restored, (struct pg_synthesis_input){.checked = admitted}, successor, (struct pg_synthesis_input){.checked = parameter_map}) == member);
		assert(pg_synthesis_constructor_value_at(&restored, admitted, successor,
			parameter_map, prefix, end) == member);
		struct pg_synthesis_job *restored_scope = pg_synthesis_constructor_scope_at(&restored,
			f, successor, p, prefix, end);
		assert(restored_scope && !pg_synthesis_result(restored_scope));
		assert(pg_synthesis_constructor_scope(&restored, f, successor, p) == restored_scope);
		assert(pg_synthesis_constructor_scope_at(&restored, f, successor, p, prefix, end) == restored_scope);
		assert(!pg_synthesis_constructor_scope_at(&restored, f, successor, p, NULL,
			end ? NULL : saved_fields));
		assert(!pg_synthesis_constructor_value_at(&restored, admitted, successor, parameter_map,
			NULL, end ? NULL : saved_fields));
		const struct pg_evidence *result = complete(&restored, restored_scope,
			mode < 2 ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_REJECTED);
		if (mode < 2) {
			assert(pg_evidence_context(pg_evidence_premise(result, 1)) == saved_fields);
			assert(pg_evidence_context_map(result)->count == pg_evidence_context_map(saved_map)->count);
			for (size_t i = 0; i < pg_evidence_context_map(result)->count; ++i)
				assert(pg_evidence_context_map(result)->images[i]->core == pg_evidence_context_map(saved_map)->images[i]->core);
		} else assert(!result);
		const struct pg_evidence *value = complete(&restored, member,
			mode < 2 ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_REJECTED);
		if (mode < 2) {
			const struct pg_term *field = pg_reference(typing->graph, saved_fields->binder);
			const struct pg_term *constructed = pg_application(typing->graph,
				pg_reference(typing->graph, successor), field);
			const struct pg_term *returned = pg_application(typing->graph,
				pg_reference(typing->graph, &pg_return_operation), constructed);
			assert(pg_evidence_subject(value)->core == pg_lambda(typing->graph, saved_fields->binder, returned));
			const struct pg_term *domain, *codomain;
			const struct pg_object *binder;
			assert(pg_pi_view(pg_evidence_classifier(value), &domain, &binder, &codomain));
			assert(binder == saved_fields->binder && domain == pg_evidence_subject(admitted)->core);
			assert(codomain == total_return_type(typing->graph, domain));
			assert(pg_synthesis_constructor_value(&restored, (struct pg_synthesis_input){.checked = admitted}, successor, (struct pg_synthesis_input){.checked = parameter_map}) == member);
		} else assert(!value);
		pg_synthesis_destroy(&restored);
	}
	struct pg_synthesis_job *ordinary_scope = pg_synthesis_constructor_scope(&synthesis,
		(struct pg_synthesis_input){.checked = admitted}, successor, (struct pg_synthesis_input){.checked = parameter_map});
	const struct pg_evidence *ordinary_map = complete(&synthesis, ordinary_scope, PG_SYNTHESIS_DONE);
	const struct pg_context *ordinary_fields = pg_evidence_context(pg_evidence_premise(ordinary_map, 1));
	struct pg_synthesis_job *other_parameters = pg_synthesis_substitution(&synthesis, checked_input(empty_context), checked_input(empty_context), 0, NULL);
	struct pg_synthesis_job *other_scope = pg_synthesis_constructor_scope(&synthesis,
		(struct pg_synthesis_input){.checked = admitted}, successor, (struct pg_synthesis_input){.pending = pg_synthesis_pending(other_parameters)});
	assert(other_scope && other_scope != ordinary_scope);
	const struct pg_evidence *other_map = complete(&synthesis, other_scope, PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(pg_evidence_premise(other_map, 1)) == ordinary_fields);
	const struct pg_evidence *nested_parameters = pg_prove_substitution_projection(typing,
		empty_context, pg_evidence_premise(ordinary_map, 1));
	const struct pg_evidence *nested_map = complete(&synthesis, pg_synthesis_constructor_scope(&synthesis,
		(struct pg_synthesis_input){.checked = admitted}, successor,
		(struct pg_synthesis_input){.checked = nested_parameters}), PG_SYNTHESIS_DONE);
	const struct pg_context *nested_fields = pg_evidence_context(pg_evidence_premise(nested_map, 1));
	assert(nested_fields->parent == ordinary_fields && nested_fields->binder != ordinary_fields->binder);
	const struct pg_evidence *deep_parameters = pg_prove_substitution_projection(typing,
		empty_context, pg_evidence_premise(nested_map, 1));
	const struct pg_evidence *deep_map = complete(&synthesis, pg_synthesis_constructor_scope(&synthesis,
		(struct pg_synthesis_input){.checked = admitted}, successor,
		(struct pg_synthesis_input){.checked = deep_parameters}), PG_SYNTHESIS_DONE);
	const struct pg_context *deep_fields = pg_evidence_context(pg_evidence_premise(deep_map, 1));
	assert(deep_fields->parent == nested_fields);
	const struct pg_object *address[] = {nested_fields->binder, ordinary_fields->binder};
	size_t binding_count = synthesis.source_bindings.count;
	const struct pg_source_binding *binding = pg_synthesis_source_binding(&synthesis,
		&(struct pg_source_binding){.constructor = successor, .scope_count = 2, .scope = address});
	assert(binding && binding->binder == deep_fields->binder && synthesis.source_bindings.count == binding_count);
	assert(!binding->scope && binding->scope_count == 2);
	struct pg_source_binding_cursor constructor_cursor = pg_synthesis_source_binding_scope(binding);
	const struct pg_object *parameter_binder;
	assert(pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder) && parameter_binder == address[0]);
	assert(pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder) && parameter_binder == address[1]);
	assert(!pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder));
	/* A stack tuple, even with a copied receipt link, has no retained owner. */
	struct pg_context transient = *nested_fields;
	transient.binder = pg_binder(typing->graph);
	const struct pg_object *transient_binder = transient.binder;
	assert(!pg_context_owned_by(&transient, typing));
	const struct pg_object *allocated_binder = pg_synthesis_constructor_binder(&synthesis, &transient, successor, 0);
	assert(allocated_binder);
	const struct pg_object *transient_scope[] = {transient.binder, ordinary_fields->binder};
	const struct pg_source_binding *independent = pg_synthesis_source_binding(&synthesis,
		&(struct pg_source_binding){.constructor = successor, .scope_count = 2, .scope = transient_scope});
	assert(independent && independent->binder == allocated_binder && independent->scope);
	transient.binder = pg_binder(typing->graph); transient.parent = NULL;
	constructor_cursor = pg_synthesis_source_binding_scope(independent);
	assert(pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder) && parameter_binder == transient_binder);
	assert(pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder) && parameter_binder == ordinary_fields->binder);
	assert(!pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder));
	/* Canonical head identity does not give its raw parent a retained lifetime. */
	struct pg_context stack_parent = *ordinary_fields;
	stack_parent.binder = pg_binder(typing->graph); stack_parent.parent = NULL;
	const struct pg_context *mixed_context = pg_context_bind(typing, &stack_parent,
		pg_binder(typing->graph), stack_parent.declared_type, stack_parent.judgement);
	assert(mixed_context && pg_context_owned_by(mixed_context, typing));
	assert(!pg_context_owned_by(&stack_parent, typing));
	const struct pg_object *mixed_scope[] = {mixed_context->binder, stack_parent.binder};
	const struct pg_object *mixed_binder = pg_synthesis_constructor_binder(&synthesis, mixed_context, successor, 0);
	const struct pg_source_binding *mixed_binding = pg_synthesis_source_binding(&synthesis,
		&(struct pg_source_binding){.constructor = successor, .scope_count = 2, .scope = mixed_scope});
	assert(mixed_binding && mixed_binding->binder == mixed_binder && mixed_binding->scope);
	stack_parent.binder = pg_binder(typing->graph);
	constructor_cursor = pg_synthesis_source_binding_scope(mixed_binding);
	assert(pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder) && parameter_binder == mixed_scope[0]);
	assert(pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder) && parameter_binder == mixed_scope[1]);
	assert(!pg_synthesis_source_binding_next(&constructor_cursor, &parameter_binder));
	assert(ordinary_map && !pg_synthesis_constructor_scope_at(&synthesis,
		(struct pg_synthesis_input){.checked = admitted}, successor, (struct pg_synthesis_input){.checked = parameter_map},
		NULL, pg_evidence_context(pg_evidence_premise(ordinary_map, 1))));
	assert(!pg_synthesis_constructor_value_at(&synthesis, admitted, successor, parameter_map,
		NULL, saved_fields));
	struct pg_synthesis_job *nullary_job = pg_synthesis_constructor_value_at(&synthesis, admitted,
		pg_data_constructor(pg_data_schema_layout(conditional_schema), 0), parameter_map, NULL, NULL);
	const struct pg_evidence *nullary = complete(&synthesis, nullary_job, PG_SYNTHESIS_DONE);
	assert(nullary_job->result == nullary && !forwarded_output(nullary_job).pending);
	assert(pg_evidence_subject(nullary)->core == pg_evidence_subject(zero_value)->core);
	assert(pg_evidence_judgement(nullary) == PG_JUDGEMENT_VALUE);
	nat_scope = pg_synthesis_name(&synthesis, nat_scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "succ", .length = 4}, (struct pg_synthesis_input){.checked = succ_function});
	assert(nat_scope);
	const struct pg_evidence *successor_call = complete(&synthesis,
		request(&synthesis, nat_scope, "v:=succ zero;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_classifier(successor_call) == total_return_type(typing->graph, pg_evidence_subject(admitted)->core));
	/* A value of Self cannot shadow the type assumption as another type. */
	const struct pg_object *element = pg_binder(typing->graph);
	const struct pg_evidence *element_context = pg_prove_context_extension(typing, self_context, element,
		pg_prove_value_type(typing, pg_prove_variable(typing, self_context, self)));
	const struct pg_source_scope *bad_self = pg_synthesis_bind(&synthesis, self_scope,
		(struct pg_token){.kind = '*'}, element, checked_input(element_context));
	assert(bad_self);
	complete(&synthesis, request(&synthesis, bad_self, "S:=*;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, root, "S:=*;"), PG_SYNTHESIS_UNSUPPORTED);
	assert(!pg_synthesis_data_schema(&synthesis, NULL, declaration));
	assert(!pg_synthesis_data_schema(&synthesis, root, NULL));
	assert(!pg_synthesis_data_schema(&synthesis, root, source));
	assert(!pg_synthesis_schema_result(parameters) && !pg_synthesis_schema_result(NULL));
	assert(!pg_synthesis_schema_members(parameters) && !pg_synthesis_schema_members(NULL));
	assert(!pg_synthesis_schema_allocation(parameters) && !pg_synthesis_schema_allocation(NULL));
	struct pg_synthesis foreign;
	assert(pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	assert(!pg_synthesis_data_schema(&synthesis, pg_synthesis_root(&foreign), declaration));
	pg_synthesis_destroy(&foreign);
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "D", .length = 1};
	const struct pg_source_scope *named = pg_synthesis_name(&synthesis, root, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(job)});
	complete(&synthesis, request(&synthesis, named, "v:=D;"), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_synthesis_job *cycle = program(&synthesis, root, "{{T:=T;}}.T;");
	named = pg_synthesis_name(&synthesis, root, (struct pg_token){.kind = PG_TOKEN_IDENT, .text = "T", .length = 1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(cycle)});
	struct pg_synthesis_job *waiting = pg_synthesis_data_schema(&synthesis, named,
		expression_syntax(typing->graph, "D:=@{ok:*; pending:T->*;};"));
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(waiting) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(waiting));
	assert(!pg_synthesis_schema_result(waiting) && !synthesis.ready);
	/* A pending first constructor must not prevent later result-map work. */
	named = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "T", .length = 1}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(cycle)});
	const struct pg_syntax *pending_source = expression_syntax(typing->graph,
		"D:=@\\i:@=>{pending:* T; ready:* A;};");
	waiting = pg_synthesis_data_schema(&synthesis, named, pending_source);
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(waiting) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(waiting));
	size_t jobs = synthesis.jobs.count;
	struct pg_synthesis_job *indices = pg_synthesis_telescope(&synthesis, named, pending_source->left);
	const struct pg_syntax *ready = pg_synthesis_telescope_body(indices)->items[1].expression;
	struct pg_synthesis_job *ready_fields = pg_synthesis_telescope(&synthesis, named, ready);
	struct pg_synthesis_job *ready_map = pg_synthesis_data_result(&synthesis,
		pg_synthesis_telescope_scope(ready_fields), parameter_context, pg_synthesis_result(indices), ready);
	assert(synthesis.jobs.count == jobs && pg_synthesis_status(ready_map) == PG_SYNTHESIS_DONE);
	borrowed_result(ready_map, pg_synthesis_result(ready_map));
	assert(!pg_synthesis_schema_result(waiting) && !synthesis.ready);
	steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("source schemas: complete constructor maps, shared owners, rejection and no premature datatype admission passed");
}

static void data_cases(struct pg_typing *typing)
{
	struct pg_graph *graph = typing->graph;
	struct pg_whnf_work work;
	struct pg_synthesis split, whole;
	assert(pg_whnf_work_init(&work, graph) == 0);
	assert(pg_synthesis_init(&split, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	assert(pg_synthesis_init(&whole, typing, &work, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_object *a = pg_binder(graph), *x = pg_binder(graph), *p = pg_binder(graph), *i = pg_binder(graph);
	const struct pg_evidence *parameters = pg_prove_context_extension(typing, empty, a,
		pg_prove_universe(typing, empty, 0));
	const struct pg_evidence *first = pg_prove_context_extension(typing, parameters, x,
		pg_prove_variable(typing, parameters, a));
	const struct pg_evidence *xv = pg_prove_variable(typing, first, x);
	const struct pg_evidence *id = pg_prove_identity_type(typing,
		pg_prove_value_type(typing, pg_prove_variable(typing, first, a)), xv, xv);
	const struct pg_evidence *fields = pg_prove_context_extension(typing, first, p, id);
	const struct pg_evidence *index_first = pg_prove_context_extension(typing, parameters, i,
		pg_prove_variable(typing, parameters, a));
	const struct pg_evidence *index_value = pg_prove_variable(typing, index_first, i);
	const struct pg_evidence *index_identity = pg_prove_identity_type(typing,
		pg_prove_value_type(typing, pg_prove_variable(typing, index_first, a)), index_value, index_value);
	const struct pg_evidence *indices = pg_prove_context_extension(typing, index_first, pg_binder(graph), index_identity);
	const struct pg_evidence *images[] = {pg_prove_variable(typing, fields, a), pg_prove_variable(typing, fields, x),
		pg_prove_variable(typing, fields, p)};
	const struct pg_evidence *result_map = pg_prove_substitution(typing, indices, fields, 3, images);
	const struct pg_data_schema *schema = pg_data_schema(typing, pg_data_signature(typing, parameters, indices), 1, (struct pg_evidence_inputs){.owner = &result_map});
	assert(schema);
	const struct pg_object *ctor = pg_data_constructor(pg_data_schema_layout(schema), 0);
	const struct pg_evidence *iv = pg_prove_variable(typing, indices, i);
	const struct pg_evidence *index_a = pg_prove_value_type(typing, pg_prove_variable(typing, indices, a));
	const struct pg_evidence *motive = pg_prove_computation_type(typing, PG_TOTALITY_TOTAL,
		pg_effect_row(typing->graph, 0, NULL),
		pg_prove_identity_type(typing, index_a, iv, iv));
	struct pg_token names[] = {{.kind = PG_TOKEN_IDENT, .length = 1, .text = "A"},
		{.kind = PG_TOKEN_IDENT, .length = 1, .text = "x"}, {.kind = PG_TOKEN_IDENT, .length = 1, .text = "p"}};
	const struct pg_evidence *contexts[] = {parameters, first, fields};
	const struct pg_object *binders[] = {a, x, p};
	const struct pg_source_scope *scope = pg_synthesis_root(&split), *other_scope = pg_synthesis_root(&whole);
	for (size_t n = 0; n < 3; ++n) {
		scope = pg_synthesis_bind(&split, scope, names[n], binders[n], checked_input(contexts[n]));
		other_scope = pg_synthesis_bind(&whole, other_scope, names[n], binders[n], checked_input(contexts[n]));
		assert(scope && other_scope);
	}
	const char *result_sources[] = {"r:=* x p;", "r:=* ((\\z:A => z) x) p;"};
	for (size_t n = 0; n < sizeof(result_sources) / sizeof(*result_sources); ++n) {
		const struct pg_syntax *syntax = expression_syntax(graph, result_sources[n]);
		size_t prior_terms = graph->terms.count, prior_proofs = typing->proofs.count;
		struct pg_synthesis_job *result = pg_synthesis_data_result(&split, scope, parameters, indices, syntax);
		assert(result && pg_synthesis_data_result(&split, scope, parameters, indices, syntax) == result);
		borrowed_result(result, NULL);
		assert(graph->terms.count == prior_terms && typing->proofs.count == prior_proofs);
		struct pg_synthesis_job *bulk = pg_synthesis_data_result(&whole, other_scope, parameters, indices, syntax);
		pg_synthesis_advance(&whole, 10000);
		assert(pg_synthesis_status(bulk) == PG_SYNTHESIS_DONE);
		const struct pg_evidence *map = complete(&split, result, PG_SYNTHESIS_DONE);
		borrowed_result(result, map);
		borrowed_result(bulk, pg_synthesis_result(bulk));
		assert(pg_evidence_rule(map) == PG_CONTEXT_SUBSTITUTION && pg_evidence_context(map) == pg_evidence_context(fields));
		assert(pg_evidence_premise(map, 0) == indices && pg_evidence_premise(map, 1) == fields);
		for (size_t j = 0; j < 3; ++j) {
			same_judgement(pg_substitution_image_at(typing, map, j), images[j]);
			same_judgement(pg_substitution_image_at(typing, map, j), pg_substitution_image_at(typing, pg_synthesis_result(bulk), j));
		}
		assert(pg_data_schema(typing, pg_data_signature(typing, parameters, indices), 1, (struct pg_evidence_inputs){.owner = &map}));
		if (!n) {
			const struct pg_source_scope *shadow = pg_synthesis_name(&split, scope, names[0], (struct pg_synthesis_input){.checked = images[1]});
			const struct pg_evidence *shadow_map = complete(&split,
				pg_synthesis_data_result(&split, shadow, parameters, indices, syntax), PG_SYNTHESIS_DONE);
			/* Parameter identity comes from its binder, not the shadowed name. */
			assert(pg_evidence_subject(pg_substitution_image_at(typing, shadow_map, 0))->core == pg_reference(graph, a));
		}
		uint64_t steps = split.steps;
		assert(pg_synthesis_data_result(&split, scope, parameters, indices, syntax) == result);
		pg_synthesis_advance(&split, 100);
		assert(split.steps == steps);
	}
	const char *invalid_results[] = {"r:=*;", "r:=* x;", "r:=* x p p;", "r:=Family x p;", "r:=* p x;", "r:=* x x;"};
	for (size_t n = 0; n < sizeof(invalid_results) / sizeof(*invalid_results); ++n) {
		struct pg_synthesis_job *rejected = pg_synthesis_data_result(&split, scope, parameters, indices,
			expression_syntax(graph, invalid_results[n]));
		complete(&split, rejected, PG_SYNTHESIS_REJECTED);
		borrowed_result(rejected, NULL);
	}
	struct pg_synthesis_job *body = request(&split, scope, "body := { p; };");
	struct pg_synthesis_job *other_body = request(&whole, other_scope, "body := { p; };");
	const struct pg_evidence *prior = complete(&whole, other_body, PG_SYNTHESIS_DONE);
	size_t terms = graph->terms.count, proofs = typing->proofs.count;
	struct pg_synthesis_job *job = pg_synthesis_data_case(&split, body, schema, ctor, motive);
	struct pg_synthesis_job *other = pg_synthesis_data_case(&whole, other_body, schema, ctor, motive);
	assert(job && other && pg_synthesis_data_case(&split, body, schema, ctor, motive) == job);
	assert(pg_synthesis_work_role(job)->size <= sizeof(struct pg_synthesis_input) + sizeof(size_t));
	assert(!pg_synthesis_constructor_fields(job).checked && !pg_synthesis_constructor_fields(job).pending);
	assert(graph->terms.count == terms && typing->proofs.count == proofs);
	wait_on(&split, job, body);
	assert(pg_synthesis_status(body) == PG_SYNTHESIS_PENDING);
	complete(&split, body, PG_SYNTHESIS_DONE);
	pg_synthesis_advance(&split, 1);
	struct pg_synthesis_job *mapping = pg_pending_job(pg_synthesis_reindex_input(&split, checked_input(result_map), checked_input(motive)).pending);
	assert(mapping && pg_synthesis_dependency(job) == mapping);
	assert(pg_synthesis_plain_derivation(mapping)->rule == PG_REINDEX);
	assert(pg_synthesis_rule_input(&split, mapping, 0).checked == result_map);
	assert(pg_synthesis_rule_input(&split, mapping, 1).checked == motive);
	pg_synthesis_advance(&split, 1);
	assert(pg_synthesis_status(mapping) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(mapping));
	const struct pg_evidence *checked = complete(&split, job, PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(mapping) == pg_data_branch_motive(typing, schema, ctor, motive));
	pg_synthesis_advance(&whole, 100000);
	assert(pg_synthesis_status(other) == PG_SYNTHESIS_DONE);
	same_judgement(checked, pg_synthesis_result(other));
	const struct pg_evidence *produced = pg_synthesis_result(body);
	same_judgement(prior, produced);
	const struct pg_evidence *leaf = checked;
	while (pg_evidence_rule(leaf) == PG_LAMBDA_INTRO)
		leaf = pg_evidence_for_subject(typing, pg_evidence_subject(leaf)->operands[0], NULL);
	assert(pg_evidence_rule(leaf) == PG_TYPE_CONVERSION && pg_evidence_premise(leaf, 0) == pg_synthesis_result(body));
	assert(pg_evidence_premise(pg_evidence_premise(leaf, 1), 0) == result_map);
	uint64_t steps = split.steps;
	assert(pg_synthesis_data_case(&split, body, schema, ctor, motive) == job);
	pg_synthesis_advance(&split, 1000);
	assert(split.steps == steps && pg_synthesis_result(job) == checked);
	const struct pg_evidence *wrong = pg_prove_return_type(typing, index_a);
	struct pg_synthesis_job *mismatch = pg_synthesis_data_case(&split, body, schema, ctor, wrong);
	assert(mismatch && mismatch != job);
	complete(&split, mismatch, PG_SYNTHESIS_REJECTED);
	assert(pg_synthesis_result(body) == produced);
	assert(!pg_synthesis_data_case(&split, other_body, schema, ctor, motive));
	assert(!pg_synthesis_data_case(&split, body, schema, a, motive));
	assert(!pg_synthesis_data_case(&split, body, NULL, ctor, motive));
	assert(!pg_synthesis_data_case(&split, body, schema, ctor, index_a));
	assert(!pg_synthesis_data_case(&split, body, schema, ctor, pg_prove_classifier(typing, fields, prior)));
	complete_input(&split, pg_synthesis_reindex_input(&split, checked_input(empty), checked_input(motive)), PG_SYNTHESIS_REJECTED);
	complete_input(&split, pg_synthesis_reindex_input(&split, checked_input(result_map), checked_input(fields)), PG_SYNTHESIS_REJECTED);
	complete_input(&split, pg_synthesis_reindex_input(&split, checked_input(result_map), checked_input(prior)), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *value = request(&split, scope, "value := p;");
	complete(&split, pg_synthesis_data_case(&split, value, schema, ctor, motive), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *bad = request(&split, scope, "bad := missing;");
	complete(&split, pg_synthesis_data_case(&split, bad, schema, ctor, motive), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *outside = request(&split, pg_synthesis_root(&split), "outside := \\x : @ => x;");
	complete(&split, pg_synthesis_data_case(&split, outside, schema, ctor, motive), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *type_body = request(&split, scope, "type := @{ nil : *; };");
	complete(&split, type_body, PG_SYNTHESIS_DONE);
	complete(&split, pg_synthesis_data_case(&split, type_body, schema, ctor, motive), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *unbound_index = request(&split, scope, "type := @\\i:A => { nil : * i; };");
	complete(&split, pg_synthesis_data_case(&split, unbound_index, schema, ctor, motive), PG_SYNTHESIS_REJECTED);
	/* Declaration exports schedule constructor wrappers independently of the
	 * rejected case above. Settle setup work before testing action quiescence. */
	pg_synthesis_advance(&split, 1000);
	assert(!split.ready);
	/* Assemble the acted result map through scheduled, explicit post-checks. */
	struct pg_dimensions dimensions;
	assert(pg_dimensions_init(&dimensions, graph) == 0);
	const struct pg_binding_face *field_centers[2], *index_centers[2];
	for (size_t n = 0; n < 2; ++n) {
		field_centers[n] = pg_binding_face(&dimensions, pg_binding_cube(&dimensions, 1), pg_dimension_identity(&dimensions, 1));
		index_centers[n] = pg_binding_face(&dimensions, pg_binding_cube(&dimensions, 1), pg_dimension_identity(&dimensions, 1));
	}
	const struct pg_evidence *left, *right, *paths[2], *index_left, *index_right, *index_paths[2];
	const struct pg_evidence *boundary = pg_identity_context(typing, &dimensions, fields, 2, field_centers, &left, &right, paths);
	const struct pg_evidence *target = pg_identity_context(typing, &dimensions, indices, 2, index_centers,
		&index_left, &index_right, index_paths);
	assert(boundary && target);
	struct pg_synthesis_input path_inputs[] = {checked_input(paths[0]), checked_input(paths[1])};
	const struct pg_evidence *acted_images[2], *direct_images[2];
	struct pg_synthesis_job *image_jobs[2], *bulk_image_jobs[2];
	terms = graph->terms.count;
	proofs = typing->proofs.count;
	steps = split.steps;
	for (size_t n = 0; n < 2; ++n) {
		const struct pg_evidence *image = pg_substitution_image_at(typing, result_map, n + 1);
		struct pg_synthesis_input producer = checked_input(image);
		assert(producer.checked == image && !producer.pending);
		assert(pg_synthesis_input_result(producer) == image);
		image_jobs[n] = pg_synthesis_family_action(&split, producer, left, right, 2, path_inputs);
		bulk_image_jobs[n] = pg_synthesis_family_action(&whole,
			checked_input(image), left, right, 2, path_inputs);
		assert(image_jobs[n] && bulk_image_jobs[n]);
		assert(pg_synthesis_family_action(&split, producer, left, right, 2, path_inputs) == image_jobs[n]);
	}
	assert(graph->terms.count == terms && typing->proofs.count == proofs && split.steps == steps);
	pg_synthesis_advance(&split, 1);
	assert(!pg_synthesis_result(image_jobs[0]) && !pg_synthesis_result(image_jobs[1]));
	pg_synthesis_advance(&whole, 100000);
	for (size_t n = 0; n < 2; ++n) {
		acted_images[n] = complete(&split, image_jobs[n], PG_SYNTHESIS_DONE);
		same_judgement(acted_images[n], pg_synthesis_result(bulk_image_jobs[n]));
	}
	assert(pg_identity_substitution_images(typing, result_map, left, right, 2, paths, 2, direct_images) == 0);
	for (size_t n = 0; n < 2; ++n) same_judgement(acted_images[n], direct_images[n]);
	steps = split.steps;
	pg_synthesis_advance(&split, 1000);
	assert(split.steps == steps);
	const struct pg_evidence *endpoints[] = {pg_data_result(typing, schema, ctor, left), pg_data_result(typing, schema, ctor, right)};
	const struct pg_evidence *values[7] = {pg_substitution_image_at(typing, endpoints[0], 0)};
	for (size_t n = 0; n < 2; ++n) {
		values[1 + 3 * n] = pg_substitution_image_at(typing, endpoints[0], n + 1);
		values[2 + 3 * n] = pg_substitution_image_at(typing, endpoints[1], n + 1);
		values[3 + 3 * n] = acted_images[n];
	}
	const struct pg_evidence *declarations[7], *declaration = target;
	for (size_t n = 7; n; --n) {
		declarations[n - 1] = declaration;
		declaration = pg_context_parent_input(typing, declaration);
	}
	const struct pg_evidence *sigma = pg_prove_substitution(typing, declaration, boundary, 0, NULL);
	const struct pg_evidence *bulk_sigma = sigma;
	for (size_t n = 0; n < 7; ++n) {
		terms = graph->terms.count;
		proofs = typing->proofs.count;
		struct pg_synthesis_job *pair = pg_pending_job(pg_synthesis_substitution_pair(&split, sigma, declarations[n], values[n]).pending);
		struct pg_synthesis_job *bulk_pair = pg_pending_job(pg_synthesis_substitution_pair(&whole, bulk_sigma, declarations[n], values[n]).pending);
		assert(pair && bulk_pair && graph->terms.count == terms && typing->proofs.count == proofs);
		const struct pg_derivation_input *rule = pg_synthesis_plain_derivation(pair);
		assert(rule && rule->rule == PG_CONTEXT_SUBSTITUTION && rule->count == 4);
		assert(pg_synthesis_rule_input(&split, pair, 0).checked == declarations[n]);
		assert(pg_synthesis_rule_input(&split, pair, 1).checked == boundary);
		assert(pg_synthesis_rule_input(&split, pair, 2).checked == sigma);
		struct pg_synthesis_input inputs[4];
		for (size_t i = 0; i < 4; ++i) inputs[i] = pg_synthesis_rule_input(&split, pair, i);
		assert(pg_synthesis_plain_rule_inputs(&split, PG_CONTEXT_SUBSTITUTION, NULL, 4, inputs) == pair);
		steps = split.steps;
		pg_synthesis_advance(&split, 0);
		assert(split.steps == steps && !pg_synthesis_result(pair));
		assert(pg_synthesis_substitution_pair(&split, sigma, declarations[n], values[n]).pending == pg_synthesis_pending(pair));
		const struct pg_evidence *prefix = sigma;
		sigma = complete(&split, pair, PG_SYNTHESIS_DONE);
		pg_synthesis_advance(&whole, 100000);
		bulk_sigma = pg_synthesis_result(bulk_pair);
		assert(bulk_sigma);
		const struct pg_evidence *converted = pg_substitution_image_at(typing, sigma, n);
		assert(pg_evidence_rule(converted) == PG_TYPE_CONVERSION && pg_evidence_premise(converted, 0) == values[n]);
		assert(sigma == pg_prove_substitution_pair(typing, prefix, declarations[n], converted));
		/* Pairing borrows the same post-check as an independent consumer;
		 * no second conversion or receipt is reconstructed for the image. */
		struct pg_synthesis_input domain = pg_synthesis_reindex_input(&split, checked_input(prefix),
			checked_input(pg_context_declared_input(typing, declarations[n])));
		struct pg_synthesis_job *post_check = pg_synthesis_expect_inputs(&split,
			(struct pg_synthesis_input){.checked = values[n]}, domain);
		assert(pg_synthesis_status(post_check) == PG_SYNTHESIS_DONE);
		assert(pg_synthesis_result(post_check) == converted);
		assert(pg_synthesis_rule_input(&split, pair, 3).pending == pg_synthesis_pending(post_check));
		steps = split.steps;
		assert(pg_synthesis_substitution_pair(&split, prefix, declarations[n], values[n]).pending == pg_synthesis_pending(pair));
		pg_synthesis_advance(&split, 1000);
		assert(split.steps == steps);
	}
	assert(pg_evidence_context(sigma) == pg_evidence_context(bulk_sigma));
	for (size_t n = 0; n < 7; ++n)
		same_judgement(pg_substitution_image_at(typing, sigma, n), pg_substitution_image_at(typing, bulk_sigma, n));
	const struct pg_evidence *projections[] = {index_left, index_right};
	for (size_t side = 0; side < 2; ++side) {
		const struct pg_evidence *composite = pg_prove_substitution_compose(typing, projections[side], sigma);
		assert(composite);
		for (size_t n = 0; n < 3; ++n)
			assert(pg_alpha_equal(pg_evidence_subject(pg_substitution_image_at(typing, composite, n))->core,
				pg_evidence_subject(pg_substitution_image_at(typing, endpoints[side], n))->core) == 1);
	}
	assert(!pg_synthesis_input_owned(&split, pg_synthesis_substitution_pair(&split, sigma, empty, values[0])));
	assert(!pg_synthesis_input_owned(&split, pg_synthesis_substitution_pair(&split, sigma, target, produced)));
	const struct pg_evidence *seed = pg_prove_substitution(typing, declaration, boundary, 0, NULL);
	complete(&split, pg_pending_job(pg_synthesis_substitution_pair(&split, seed, declarations[0], values[3]).pending), PG_SYNTHESIS_REJECTED);
	assert(pg_evidence_premise_count(seed) == 2);
	pg_dimensions_destroy(&dimensions);
	struct pg_synthesis_job *cycle = program(&split, scope, "{{ f := g; g := f; }}.f;");
	struct pg_synthesis_job *waiting = pg_synthesis_data_case(&split, cycle, schema, ctor, motive);
	pg_synthesis_advance(&split, 1000);
	assert(pg_synthesis_status(waiting) == PG_SYNTHESIS_PENDING && pg_synthesis_cycle(waiting));
	assert(!pg_synthesis_result(waiting));
	/* Shared substitution work outlives a scheduler borrowing it. */
	const struct pg_evidence *suspended_type = index_a;
	for (size_t i = 0; i < 3; ++i)
		suspended_type = pg_prove_thunk_type(typing, pg_prove_return_type(typing, suspended_type));
	const struct pg_evidence *suspended_value = pg_prove_type_value(typing, suspended_type);
	struct pg_occurrence_action *action = pg_occurrence_action_request(typing,
		pg_evidence_context_map(result_map), pg_evidence_subject(suspended_value));
	assert(action && !pg_occurrence_action_steps(action));
	struct pg_synthesis_job *unfinished = pg_pending_job(pg_synthesis_reindex_input(&split, checked_input(result_map), checked_input(suspended_value)).pending);
	assert(unfinished);
	assert(pg_synthesis_work_role(unfinished) == pg_synthesis_work_role(mapping));
	for (size_t i = 0; i < 1000 && !pg_occurrence_action_steps(action); ++i)
		pg_synthesis_advance(&split, 1);
	assert(pg_occurrence_action_steps(action) == 1 && !pg_occurrence_action_result(action));
	assert(pg_synthesis_status(unfinished) == PG_SYNTHESIS_PENDING);
	size_t next;
	assert(pg_synthesis_rule_frontier(&split, unfinished, &next) == 0);
	pg_synthesis_destroy(&split);
	assert(pg_occurrence_action_request(typing, pg_evidence_context_map(result_map),
		pg_evidence_subject(suspended_value)) == action);
	const struct pg_evidence *resumed = complete_input(&whole,
		pg_synthesis_reindex_input(&whole, checked_input(result_map), checked_input(suspended_value)), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(resumed) == pg_occurrence_action_result(action));
	assert(pg_evidence_premise(resumed, 0) == result_map && pg_evidence_premise(resumed, 1) == suspended_value);
	pg_synthesis_destroy(&whole);
	pg_whnf_work_destroy(&work);
	puts("case synthesis: independent producers, index motives, post-check evidence and shared scheduling passed");
}

static void composition_sharing(void)
{
	struct pg_graph graph;
	struct pg_typing typing, foreign;
	struct pg_whnf_work reduction;
	struct pg_synthesis first, second;
	assert(!pg_graph_init(&graph));
	assert(!pg_typing_init(&typing, &graph));
	assert(!pg_typing_init(&foreign, &graph));
	assert(!pg_whnf_work_init(&reduction, &graph));
	assert(!pg_synthesis_init(&first, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&second, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 0);
	const struct pg_evidence *contexts[3], *variables[3];
	for (size_t i = 0; i < 3; ++i) {
		const struct pg_object *binder = pg_binder(&graph);
		contexts[i] = pg_prove_context_extension(&typing, empty, binder, universe);
		variables[i] = pg_prove_variable(&typing, contexts[i], binder);
		assert(variables[i]);
	}
	const struct pg_evidence *type = pg_prove_value_type(&typing, variables[1]);
	for (size_t i = 0; i < 24; ++i) type = pg_prove_thunk_type(&typing, pg_prove_return_type(&typing, type));
	const struct pg_evidence *image = pg_prove_type_value(&typing, type);
	const struct pg_evidence *sigma = pg_prove_substitution(&typing, contexts[0], contexts[1], 1, &image);
	const struct pg_evidence *tau = pg_prove_substitution(&typing, contexts[1], contexts[2], 1, &variables[2]);
	assert(sigma && tau);
	struct pg_typed_query *query = pg_substitution_compose_request(&typing, sigma, tau);
	struct pg_occurrence_action *action = pg_occurrence_action_request(&typing,
		pg_evidence_context_map(tau), pg_evidence_subject(image));
	assert(query && action);
	struct pg_synthesis_job *left = query_consumer(&first, query, query);
	struct pg_synthesis_job *right = query_consumer(&second, query, query);
	assert(left && right && left != right);
	assert(first.jobs.count == 1 && second.jobs.count == 1);
	assert(pg_substitution_compose_request(&typing, sigma, tau) == query);
	pg_synthesis_advance(&first, 0);
	assert(!first.steps && !pg_typed_query_steps(query) && !pg_occurrence_action_steps(action));
	for (size_t i = 0; i < 8; ++i) {
		uint64_t steps = pg_typed_query_steps(query), actions = pg_occurrence_action_steps(action);
		pg_synthesis_advance(i % 2 ? &first : &second, 1);
		assert(pg_typed_query_steps(query) == steps + 1);
		assert(pg_occurrence_action_steps(action) <= actions + 1);
		assert(!pg_typed_query_result(query) && pg_synthesis_status(left) == PG_SYNTHESIS_PENDING);
	}
	/* Cancelling a borrower does not cancel shared typing computation. */
	pg_synthesis_destroy(&first);
	assert(pg_substitution_compose_request(&typing, sigma, tau) == query);
	while (pg_synthesis_status(right) == PG_SYNTHESIS_PENDING) {
		uint64_t steps = pg_typed_query_steps(query);
		pg_synthesis_advance(&second, 64);
		assert(pg_typed_query_steps(query) <= steps + 64 && second.steps < 10000);
	}
	const struct pg_evidence *result = pg_synthesis_result(right);
	assert(result && result == pg_typed_query_result(query));
	assert(second.jobs.count == 1);
	assert(pg_evidence_premise(result, 0) == contexts[0]);
	assert(pg_evidence_premise(result, 1) == contexts[2]);
	assert(pg_evidence_context_map(result)->images[0] == pg_occurrence_action_result(action));
	const struct pg_evidence *transported = pg_substitution_image_at(&typing, result, 0);
	assert(pg_evidence_rule(transported) == PG_REINDEX);
	assert(pg_evidence_premise(transported, 0) == tau && pg_evidence_premise(transported, 1) == image);
	uint64_t steps = pg_typed_query_steps(query), actions = pg_occurrence_action_steps(action);
	size_t proofs = typing.proofs.count, terms = graph.terms.count, queries = typing.typed_queries.count;
	for (size_t i = 0; i < 32; ++i) {
		assert(pg_prove_substitution_compose(&typing, sigma, tau) == result);
		assert(pg_substitution_compose_request(&typing, sigma, tau) == query);
		pg_synthesis_advance(&second, 64);
	}
	assert(pg_typed_query_steps(query) == steps && pg_occurrence_action_steps(action) == actions);
	assert(typing.proofs.count == proofs && graph.terms.count == terms && typing.typed_queries.count == queries);
	assert(!pg_substitution_compose_request(&typing, tau, sigma));
	assert(!pg_substitution_compose_request(&foreign, sigma, tau));
	assert(!pg_substitution_compose_request(&typing, empty, tau));
	assert(!pg_substitution_compose_request(&typing, sigma, NULL));
	/* Two distinct queries must not both advance in one consumer dispatch,
	 * including the dispatch on which the first query finishes. */
	const struct pg_evidence *identity = pg_prove_substitution(&typing, contexts[1], contexts[1], 1, &variables[1]);
	struct pg_typed_query *queries_to_run[] = {
		pg_substitution_compose_request(&typing, sigma, identity),
		pg_substitution_compose_request(&typing, identity, tau)};
	assert(queries_to_run[0] && queries_to_run[1] && queries_to_run[0] != queries_to_run[1]);
	struct pg_synthesis_job *both = query_consumer(&second, queries_to_run[0], queries_to_run[1]);
	while (pg_synthesis_status(both) == PG_SYNTHESIS_PENDING) {
		uint64_t before = pg_typed_query_steps(queries_to_run[0]) + pg_typed_query_steps(queries_to_run[1]);
		pg_synthesis_advance(&second, 1);
		uint64_t after = pg_typed_query_steps(queries_to_run[0]) + pg_typed_query_steps(queries_to_run[1]);
		assert(after <= before + 1 && second.steps < 10000);
	}
	assert(pg_synthesis_result(both) == pg_typed_query_result(queries_to_run[1]));
	static const struct pg_typed_query_class failing = {
	.advance = failing_query_step};
	struct pg_typed_query *bad = pg_typed_query_request(&typing, &failing, 0, NULL, NULL);
	complete(&second, query_consumer(&second, bad, query), PG_SYNTHESIS_ERROR);
	assert(pg_typed_query_steps(bad) == 1 && !pg_typed_query_result(bad));
	struct pg_typed_query *alien = pg_typed_query_request(&foreign, &failing, 0, NULL, NULL);
	complete(&second, query_consumer(&second, alien, query), PG_SYNTHESIS_ERROR);
	assert(!pg_typed_query_steps(alien));
	complete(&second, query_consumer(&second, NULL, query), PG_SYNTHESIS_ERROR);
	pg_synthesis_destroy(&second);
	pg_whnf_work_destroy(&reduction);
	pg_typing_destroy(&foreign);
	pg_typing_destroy(&typing);
	pg_graph_destroy(&graph);
	puts("composition: checked reindexing, shared split budgets, cancellation and completion reuse passed");
}

static void lift_sharing(void)
{
	struct pg_graph graph;
	struct pg_typing typing, foreign;
	struct pg_whnf_work reduction;
	struct pg_synthesis first, second;
	assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
	assert(!pg_typing_init(&foreign, &graph) && !pg_whnf_work_init(&reduction, &graph));
	assert(!pg_synthesis_init(&first, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&second, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 0);
	const struct pg_object *a = pg_binder(&graph), *b = pg_binder(&graph), *binder = pg_binder(&graph);
	const struct pg_evidence *source = pg_prove_context_extension(&typing, empty, a, universe);
	const struct pg_evidence *destination = pg_prove_context_extension(&typing, empty, b, universe);
	const struct pg_evidence *image = pg_prove_variable(&typing, destination, b);
	const struct pg_evidence *prefix = pg_prove_substitution(&typing, source, destination, 1, &image);
	const struct pg_evidence *type = pg_prove_value_type(&typing, pg_prove_variable(&typing, source, a));
	for (size_t i = 0; i < 24; ++i) type = pg_prove_thunk_type(&typing, pg_prove_return_type(&typing, type));
	const struct pg_evidence *indices = pg_prove_context_extension(&typing, source, pg_binder(&graph), type);
	const struct pg_evidence *extension = pg_prove_family_context_extension(&typing, source, pg_binder(&graph),
		indices, pg_prove_universe(&typing, indices, 0));
	struct pg_typed_query *query = pg_substitution_lift_request(&typing, prefix, extension, binder);
	struct pg_synthesis_job *left = query_consumer(&first, query, query);
	struct pg_synthesis_job *right = query_consumer(&second, query, query);
	assert(query && left && right && left != right);
	assert(first.jobs.count == 1 && second.jobs.count == 1);
	assert(!pg_typed_query_advance(query, 0) && !pg_typed_query_steps(query));
	for (size_t i = 0; i < 8; ++i) {
		uint64_t steps = pg_typed_query_steps(query);
		pg_synthesis_advance(i % 2 ? &first : &second, 1);
		assert(pg_typed_query_steps(query) == steps + 1 && !pg_typed_query_result(query));
	}
	pg_synthesis_destroy(&first);
	assert(pg_substitution_lift_request(&typing, prefix, extension, binder) == query);
	while (pg_synthesis_status(right) == PG_SYNTHESIS_PENDING) {
		uint64_t steps = pg_typed_query_steps(query);
		pg_synthesis_advance(&second, 64);
		assert(pg_typed_query_steps(query) <= steps + 64 && second.steps < 10000);
	}
	const struct pg_evidence *result = pg_synthesis_result(right);
	assert(result && result == pg_typed_query_result(query));
	assert(pg_evidence_premise(result, 0) == extension);
	assert(pg_evidence_context(result)->parent == pg_evidence_context(destination));
	assert(pg_evidence_context(result)->binder == binder);
	assert(pg_evidence_context(result)->judgement == PG_JUDGEMENT_TYPE_FAMILY);
	uint64_t steps = pg_typed_query_steps(query);
	size_t proofs = typing.proofs.count, queries = typing.typed_queries.count;
	for (size_t i = 0; i < 32; ++i) {
		assert(pg_prove_substitution_lift(&typing, prefix, extension, binder) == result);
		assert(pg_substitution_lift_request(&typing, prefix, extension, binder) == query);
		pg_synthesis_advance(&second, 64);
	}
	assert(pg_typed_query_steps(query) == steps);
	assert(typing.proofs.count == proofs && typing.typed_queries.count == queries);
	assert(!pg_substitution_lift_request(&foreign, prefix, extension, binder));
	assert(!pg_substitution_lift_request(&typing, prefix, destination, binder));
	assert(!pg_substitution_lift_request(&typing, prefix, extension, b));
	assert(!pg_substitution_lift_request(&typing, prefix, extension, NULL));
	assert(!pg_substitution_lift_request(&typing, empty, extension, binder));
	assert(second.jobs.count == 1);
	pg_synthesis_destroy(&second);
	pg_whnf_work_destroy(&reduction);
	pg_typing_destroy(&foreign);
	pg_typing_destroy(&typing);
	pg_graph_destroy(&graph);
	puts("lift: selected family action, shared budgets, borrower cancellation and completed reuse passed");
}

static void identity_owner_cancellation(void)
{
	for (uint64_t cutoff = 0;; ++cutoff) {
		struct pg_graph graph;
		struct pg_typing typing;
		struct pg_dimensions dimensions;
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
		assert(!pg_dimensions_init(&dimensions, &graph));
		assert(!pg_whnf_work_init(&work, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_evidence *empty = pg_prove_empty_context(&typing);
		const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 0);
		const struct pg_object *x = pg_binder(&graph);
		const struct pg_evidence *context = pg_prove_context_extension(&typing, empty, x, universe);
		const struct pg_evidence *value = pg_prove_variable(&typing, context, x);
		const struct pg_evidence *path = pg_prove_reflexivity(&typing,
			pg_prove_projection(&typing, context, universe), value);
		const struct pg_evidence *type = pg_prove_classifier(&typing, context, path);
		struct pg_coordinate endpoint = {PG_ENDPOINT_ZERO, 0};
		const struct pg_dimension_map *face = pg_dimension_map(&dimensions, 0, 1, &endpoint);
		const struct pg_binding_face *center = pg_binding_face(&dimensions,
			pg_binding_cube(&dimensions, 1), pg_dimension_identity(&dimensions, 1));
		const struct pg_evidence *left, *right, *selected;
		const struct pg_evidence *related = pg_identity_context(&typing, &dimensions,
			context, 1, &center, &left, &right, &selected);
		assert(related && type && face);
		struct pg_synthesis_job *input = pg_synthesis_normalize(&synthesis, context, value);
		struct pg_synthesis_job *chosen = pg_synthesis_normalize(&synthesis, related, selected);
		const struct pg_evidence *universe_path = pg_prove_reflexivity(&typing,
			pg_prove_universe(&typing, empty, 1), pg_prove_type_value(&typing, universe));
		struct pg_synthesis_input family = checked_input(pg_prove_projection(&typing, context, universe_path));
		struct pg_synthesis_job *instance = pg_synthesis_identity_instance(&synthesis, context, family, pending_input(input), pending_input(input));
		assert(instance && pg_synthesis_work_role(instance)->size <= 3 * sizeof(void *) + sizeof(size_t));
		struct pg_pending *formation = pg_synthesis_identity_formation(&synthesis,
			checked_input(type));
		assert(pg_pending_query(formation) && !pg_pending_job(formation));
		struct pg_pending *selected_face = pg_synthesis_identity_face(&synthesis, context, (struct pg_synthesis_input){.pending = formation}, face);
		struct pg_synthesis_job *jobs[] = {
			pg_synthesis_reflexivity(&synthesis, context, pending_input(input)),
			pg_synthesis_family_action(&synthesis, pending_input(input), left, right, 1, (struct pg_synthesis_input[]){pending_input(chosen)}), instance
		};
		pg_synthesis_advance_pending(&synthesis, selected_face, cutoff);
		assert(synthesis.steps <= cutoff);
		pg_synthesis_advance(&synthesis, cutoff - synthesis.steps);
		int drained = !synthesis.ready && pg_synthesis_pending_status(selected_face) == PG_SYNTHESIS_DONE;
		for (size_t i = 0; i < sizeof(jobs) / sizeof(*jobs); ++i) {
			assert(jobs[i]);
			if (drained) assert(pg_synthesis_status(jobs[i]) == PG_SYNTHESIS_DONE);
		}
		pg_synthesis_destroy(&synthesis);
		/* Input discovery belongs to a Solve invocation, but checked recovery
		 * survives cancellation on its typing owner without copying a cursor. */
		struct pg_typed_query *query = pg_pending_query(formation);
		uint64_t retained_steps = query->steps;
		assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		assert(pg_synthesis_identity_formation(&synthesis, checked_input(type)) == formation);
		assert(!synthesis.jobs.count);
		pg_synthesis_advance_pending(&synthesis, formation, 0);
		assert(!synthesis.steps && query->steps == retained_steps);
		assert(complete_pending(&synthesis, formation, PG_SYNTHESIS_DONE));
		struct pg_pending *retained_face = pg_synthesis_identity_face(&synthesis, context, checked_input(type), face);
		assert(pg_pending_query(retained_face) && !pg_pending_job(retained_face));
		assert(complete_pending(&synthesis, retained_face, PG_SYNTHESIS_DONE));
		assert(pg_typed_query_owned_by(query, &typing));
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
		pg_dimensions_destroy(&dimensions);
		pg_typing_destroy(&typing);
		assert(!pg_typing_init(&typing, &graph));
		assert(!pg_typed_query_owned_by(query, &typing));
		assert(!pg_identity_formation_request(&typing, type));
		pg_typing_destroy(&typing);
		pg_graph_destroy(&graph);
		assert(cutoff < 2000);
		if (drained) {
			printf("Identity owner cancellation: %llu boundaries\n", (unsigned long long)cutoff + 1);
			break;
		}
	}
}

static void derivation_owner_cancellation(void)
{
	for (uint64_t cutoff = 0;; ++cutoff) {
		struct pg_graph graph = {0};
		struct pg_typing typing;
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
		assert(!pg_whnf_work_init(&work, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_derivation_input *context = stored_rule(&graph, PG_CONTEXT_EMPTY, 0, NULL);
		const struct pg_derivation_input *type = stored_rule(&graph, PG_UNIVERSE_FORM, 1, &context);
		const struct pg_derivation_input *value = stored_rule(&graph, PG_VALUE_FROM_TYPE, 1, &type);
		const struct pg_derivation_input *returned = stored_rule(&graph, PG_RETURN_INTRO, 1, &value);
		const struct pg_derivation_input *thunk = stored_rule(&graph, PG_THUNK_INTRO, 1, &returned);
		const struct pg_derivation_input *force = stored_rule(&graph, PG_FORCE_ELIM, 1, &thunk);
		const struct pg_term *result = pg_application(&graph, pg_reference(&graph, &pg_return_operation), pg_universe(&graph, 0));
		const struct pg_term *source = pg_application(&graph, pg_reference(&graph, &pg_force_operation),
			pg_application(&graph, pg_reference(&graph, &pg_thunk_operation), result));
		struct pg_derivation_input *nf = stored_rule(&graph, PG_PURE_NORMALIZATION, 1, &force);
		nf->source = source; nf->target = result; nf->reduction_kind = PG_REDUCTION_NF;
		struct pg_derivation_input *target = stored_rule(&graph, PG_UNIVERSE_FORM, 1, &context);
		target->parameters.level = 1;
		struct pg_derivation_input *conversion = stored_rule(&graph, PG_TYPE_CONVERSION, 2,
			(const struct pg_derivation_input *[]){value, target});
		conversion->source = conversion->target = pg_universe(&graph, 1);
		struct pg_synthesis_job *jobs[] = {
			pg_synthesis_derivation(&synthesis, nf), pg_synthesis_derivation(&synthesis, conversion)};
		assert(!typing.proofs.count && !synthesis.steps);
		pg_synthesis_advance(&synthesis, cutoff);
		int drained = !synthesis.ready;
		if (drained) {
			for (size_t i = 0; i < 2; ++i) {
				assert(pg_synthesis_status(jobs[i]) == PG_SYNTHESIS_DONE);
				assert(pg_synthesis_plain_derivation(jobs[i]));
			}
			assert(pg_evidence_subject(pg_synthesis_result(jobs[0]))->core == result);
			size_t requests = synthesis.jobs.count;
			assert(pg_synthesis_derivation(&synthesis, nf) == jobs[0]);
			assert(pg_synthesis_derivation(&synthesis, conversion) == jobs[1]);
			assert(synthesis.jobs.count == requests);
		}
		/* Includes destruction before checking, while waiting on shared
		 * premises, and after allocating endpoint/reduction progress. */
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
		pg_typing_destroy(&typing);
		pg_graph_destroy(&graph);
		assert(cutoff < 1000);
		if (drained) {
			printf("derivation owner cancellation: %llu boundaries\n", (unsigned long long)cutoff + 1);
			break;
		}
	}
}

static void synthesis_cancellation(void)
{
	const char *sources[] = {
		"B:=@{f:*;t:*;}; id:=\\b:B=>b @f=>B.f @t=>B.t; main:={x:=id B.t;x;};",
		"B:=@{f:*;t:*;}; main:={x:=B.t;x;}::@;",
		"N:=@{z:*;s:*->*;}; V:=\\A:@=>@\\n:N=>{nil:* N.z;cons:A->* n->*(N.s n);};"
		"length:=\\A:@=>\\n:N=>\\xs:V A n=>xs @nil=>N.z @cons head tail=>N.s (*tail);"
		"main:=length N (N.s N.z) ((V N).cons N.z (V N).nil);"
	};
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		for (uint64_t cutoff = 0;; ++cutoff) {
			struct pg_graph graph;
			struct pg_typing typing;
			struct pg_whnf_work work;
			struct pg_synthesis synthesis;
			assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
			assert(!pg_whnf_work_init(&work, &graph));
			assert(!pg_synthesis_init(&synthesis, &typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
			struct pg_synthesis_job *root = program(&synthesis, pg_synthesis_root(&synthesis), sources[i]);
			pg_synthesis_advance(&synthesis, cutoff);
			int drained = !synthesis.ready;
			if (drained) assert(pg_synthesis_status(root) == (i == 1 ? PG_SYNTHESIS_REJECTED : PG_SYNTHESIS_DONE));
			/* Destroy live owners at every transition, not just finished results. */
			pg_synthesis_destroy(&synthesis);
			pg_whnf_work_destroy(&work);
			pg_typing_destroy(&typing);
			pg_graph_destroy(&graph);
			assert(cutoff < 10000);
			if (drained) {
				printf("synthesis cancellation: case %zu, %llu boundaries\n", i, (unsigned long long)cutoff + 1);
				break;
			}
		}
	}
}

static void synthesis_lifetime(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *old_scope = pg_synthesis_root(&synthesis);
	assert(old_scope && old_scope->context.checked && !old_scope->context.pending);
	assert(!synthesis.jobs.count && !synthesis.ready && !synthesis.steps);
	struct pg_synthesis_job *done = request(&synthesis, old_scope, "T:=@;");
	const struct pg_evidence *proof = complete(&synthesis, done, PG_SYNTHESIS_DONE);
	struct pg_synthesis_job *pending = request(&synthesis, old_scope, "p:=\\x:@=>x;");
	assert(pg_synthesis_status(pending) == PG_SYNTHESIS_PENDING);
	pg_synthesis_destroy(&synthesis);
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *fresh = pg_synthesis_root(&synthesis);
	assert(fresh->context.checked == old_scope->context.checked && !synthesis.jobs.count);
	const struct pg_syntax *syntax = expression_syntax(typing->graph, "T:=@;");
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "T", .length = 1};
	size_t jobs = synthesis.jobs.count, scopes = synthesis.scopes.count;
	assert(!pg_synthesis_request(&synthesis, old_scope, syntax));
	assert(!pg_synthesis_name(&synthesis, fresh, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(done)}));
	assert(!pg_synthesis_name(&synthesis, fresh, name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(pending)}));
	assert(!pg_synthesis_import_scope(&synthesis, fresh, old_scope));
	assert(synthesis.jobs.count == jobs && synthesis.scopes.count == scopes);
	/* Accepted evidence belongs to typing, not the discarded Solve queue. */
	const struct pg_source_scope *retained = pg_synthesis_name(&synthesis, fresh, name, checked_input(proof));
	assert(retained && !synthesis.jobs.count);
	assert(retained->value.checked == proof && !retained->value.pending);
	assert(complete(&synthesis, pg_synthesis_request(&synthesis, fresh, syntax), PG_SYNTHESIS_DONE) == proof);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("synthesis lifetime: stale scopes/jobs rejected; retained typing evidence reused");
}

static void effect_owner_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work normalization;
	struct pg_synthesis synthesis;
	struct pg_effect_inference work;
	assert(!pg_whnf_work_init(&normalization, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_effect_inference_init(&work, typing->graph));
	const struct pg_effect_row *empty_row = pg_effect_row(typing->graph, 0, NULL);
	struct pg_effect_equation *a = pg_effect_equation(&work, empty_row);
	struct pg_effect_equation *b = pg_effect_equation(&work, empty_row);
	struct pg_effect_equation *c = pg_effect_equation(&work, empty_row);
	assert(a && b && c && !pg_effect_dependency(&work, a, empty_row, b));
	assert(!pg_effect_dependency(&work, b, empty_row, c));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *types[] = {pg_prove_universe(typing, empty, 0), pg_prove_universe(typing, empty, 1)};
	struct pg_derivation_input input = {.rule = PG_RETURN_TYPE_FORM, .count = 1,
		.parameters.totality = PG_TOTALITY_TOTAL};
	struct pg_synthesis_job *jobs[2];
	for (size_t round = 0; round < 2; ++round) {
		for (size_t i = 0; i < 2; ++i) {
			jobs[i] = pg_synthesis_rule_inputs(&synthesis, &input,
				(struct pg_synthesis_input[]){checked_input(types[i])}, &work, a);
			assert(jobs[i] && pg_synthesis_rule_inputs(&synthesis, &input,
				(struct pg_synthesis_input[]){checked_input(types[i])}, &work, a) == jobs[i]);
		}
		assert(synthesis.jobs.count == 2 && !synthesis.steps && work.head == a);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && work.head == a && !work.waiters);
		pg_synthesis_advance(&synthesis, 100);
		assert(!synthesis.ready && work.head == a && !work.current);
		assert(work.waiters && work.waiters->next && !work.waiters->next->next);
		for (size_t i = 0; i < 2; ++i)
			assert(pg_synthesis_status(jobs[i]) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(jobs[i]));
		if (!round) {
			pg_synthesis_destroy(&synthesis);
			assert(!work.waiters && work.head == a);
			assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
		}
	}
	uint64_t steps = synthesis.steps;
	pg_effect_inference_seal(&work);
	assert(synthesis.ready && !work.waiters && synthesis.jobs.count == 2);
	struct pg_synthesis_job *first = synthesis.ready, *last = synthesis.ready_tail;
	pg_effect_inference_seal(&work);
	assert(synthesis.ready == first && synthesis.ready_tail == last && synthesis.steps == steps);
	pg_synthesis_advance(&synthesis, 0);
	assert(work.head == a && synthesis.steps == steps);
	pg_synthesis_advance(&synthesis, 1);
	assert(work.head == b && !work.current && synthesis.steps == steps + 1);
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_evidence *result = complete(&synthesis, jobs[i], PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(result)->core == pg_computation_type(typing->graph,
			PG_TOTALITY_TOTAL, empty_row, pg_evidence_subject(types[i])->core));
	}
	assert(pg_effect_inference_result(&work, a) == empty_row && !work.waiters);
	assert(synthesis.free_waiters && synthesis.free_waiters->edge.next
		&& !synthesis.free_waiters->edge.next->next);
	pg_synthesis_destroy(&synthesis);
	pg_effect_inference_destroy(&work);
	assert(!pg_effect_inference_init(&work, typing->graph));
	a = pg_effect_equation(&work, empty_row);
	assert(!pg_synthesis_init(&synthesis, typing, &normalization, PG_DEFINITION_EXPLICIT_THUNK));
	for (size_t i = 0; i < 2; ++i)
		jobs[i] = pg_synthesis_rule_inputs(&synthesis, &input, (struct pg_synthesis_input[]){checked_input(types[i])}, &work, a);
	pg_synthesis_advance(&synthesis, 100);
	assert(work.waiters && !synthesis.ready);
	pg_effect_inference_fail(&work);
	assert(!work.waiters && synthesis.ready);
	for (size_t i = 0; i < 2; ++i) complete(&synthesis, jobs[i], PG_SYNTHESIS_ERROR);
	pg_synthesis_destroy(&synthesis);
	pg_effect_inference_destroy(&work);
	pg_whnf_work_destroy(&normalization);
	puts("effect owner: no wrapper Jobs, one transition per dispatch, shared notifications and cancellation passed");
}

static void scope_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_evidence *empty = pg_synthesis_scope_context(root);
	const struct pg_evidence *universe = pg_prove_universe(typing, empty, 0);
	const struct pg_object *binder = pg_binder(typing->graph);
	struct pg_synthesis_job *extension = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND,
		binder, 2, (struct pg_synthesis_input[]){checked_input(empty), checked_input(universe)});
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "x", .length = 1};
	size_t initial_jobs = synthesis.jobs.count, initial_proofs = typing->proofs.count;
	size_t initial_terms = typing->graph->terms.count;
	const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis, root, name, binder, pending_input(extension));
	assert(scope && !scope->context.checked && scope->context.pending);
	assert(scope->context.pending == pg_synthesis_pending(extension));
	assert(pg_synthesis_bind(&synthesis, root, name, binder, pending_input(extension)) == scope);
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.jobs.count == initial_jobs && !synthesis.steps);
	assert(typing->proofs.count == initial_proofs && typing->graph->terms.count == initial_terms);
	assert(!pg_synthesis_scope_context(scope));
	struct pg_source_environment before, after;
	assert(!pg_synthesis_environment_input(&synthesis, scope, &before));
	assert(before.context.pending == pg_synthesis_pending(extension) && !before.context.checked);
	struct pg_synthesis_job *consumer = request(&synthesis, scope, "main:=x;");
	complete(&synthesis, consumer, PG_SYNTHESIS_DONE);
	const struct pg_evidence *context = pg_synthesis_scope_context(scope);
	assert(context && context == pg_synthesis_result(extension));
	size_t jobs = synthesis.jobs.count, scopes = synthesis.scopes.count;
	uint64_t steps = synthesis.steps;
	assert(pg_synthesis_bind(&synthesis, root, name, binder, pending_input(extension)) == scope);
	assert(pg_synthesis_intern_scope(&synthesis, *scope) == scope);
	assert(!pg_synthesis_environment_input(&synthesis, scope, &after));
	assert(before.context.pending == after.context.pending && !after.context.checked);
	assert(synthesis.jobs.count == jobs && synthesis.scopes.count == scopes && synthesis.steps == steps);
	/* Accepted binding needs no adapter, but does not rewrite a pending key. */
	const struct pg_source_scope *checked = pg_synthesis_bind(&synthesis, root, name, binder, checked_input(context));
	assert(checked && checked != scope && checked->context.checked == context);
	assert(!checked->context.pending && synthesis.jobs.count == jobs);
	assert(!pg_synthesis_environment_input(&synthesis, checked, &after));
	assert(after.context.checked == context && !after.context.pending);
	const struct pg_object *direct_binder = pg_binder(typing->graph);
	struct pg_synthesis_job *direct_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND,
		direct_binder, 2, (struct pg_synthesis_input[]){checked_input(empty), checked_input(universe)});
	complete(&synthesis, direct_context, PG_SYNTHESIS_DONE);
	size_t direct_jobs = synthesis.jobs.count;
	uint64_t direct_steps = synthesis.steps;
	const struct pg_source_scope *direct = pg_synthesis_bind(&synthesis, root, name,
		direct_binder, pending_input(direct_context));
	assert(direct && direct->context.pending == pg_synthesis_pending(direct_context));
	assert(!direct->context.checked && pg_synthesis_scope_context(direct) == pg_synthesis_result(direct_context));
	assert(pg_synthesis_bind(&synthesis, root, name, direct_binder, pending_input(direct_context)) == direct);
	assert(!pg_synthesis_environment_input(&synthesis, direct, &after));
	assert(after.context.pending == pg_synthesis_pending(direct_context) && !after.context.checked);
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.jobs.count == direct_jobs && synthesis.steps == direct_steps);
	jobs = direct_jobs;
	steps = direct_steps;
	assert(!pg_synthesis_bind(&synthesis, root, name, binder, checked_input(universe)));
	assert(!pg_synthesis_bind(&synthesis, root, name, pg_binder(typing->graph), checked_input(context)));
	const struct pg_object *ih = pg_binder(typing->graph);
	const struct pg_evidence *ih_type = pg_prove_thunk_type(typing,
		pg_prove_computation_type(typing, PG_TOTALITY_TOTAL, pg_effect_row(typing->graph, 0, NULL),
			pg_prove_projection(typing, context, universe)));
	const struct pg_evidence *ih_context = pg_prove_context_extension(typing, context, ih, ih_type);
	assert(ih_context);
	const struct pg_source_scope *hypothesis = pg_synthesis_bind_hypothesis(&synthesis, checked,
		binder, ih, checked_input(ih_context));
	const struct pg_source_scope *graph = pg_synthesis_bind_graph(&synthesis, checked,
		binder, ih, checked_input(ih_context));
	assert(hypothesis && graph && hypothesis != graph);
	assert(hypothesis->context.checked == ih_context && graph->context.checked == ih_context);
	assert(!hypothesis->context.pending && !graph->context.pending && synthesis.jobs.count == jobs);
	assert(!pg_synthesis_environment_input(&synthesis, hypothesis, &after));
	assert(after.context.checked == ih_context && after.associated == checked && after.association == PG_SOURCE_HYPOTHESIS);
	assert(!pg_synthesis_environment_input(&synthesis, graph, &after));
	assert(after.context.checked == ih_context && after.associated == checked && after.association == PG_SOURCE_GRAPH);
	assert(!pg_synthesis_bind_hypothesis(&synthesis, checked, pg_binder(typing->graph), ih, checked_input(ih_context)));
	assert(!pg_synthesis_bind_graph(&synthesis, checked, NULL, ih, checked_input(ih_context)));
	assert(!pg_synthesis_bind(&synthesis, root, name, binder,
		(struct pg_synthesis_input){.checked = context, .pending = pg_synthesis_pending(extension)}));
	struct pg_synthesis foreign;
	assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_bind(&synthesis, pg_synthesis_root(&foreign), name, binder, checked_input(context)));
	struct pg_synthesis_job *foreign_extension = pg_synthesis_plain_rule_inputs(&foreign,
		PG_CONTEXT_EXTEND, binder, 2, (struct pg_synthesis_input[]){checked_input(empty), checked_input(universe)});
	assert(!pg_synthesis_bind(&synthesis, root, name, binder, pending_input(foreign_extension)));
	pg_synthesis_destroy(&foreign);
	assert(synthesis.jobs.count == jobs && synthesis.steps == steps);
	/* A producer-keyed parent remains producer-keyed after completion. The
	 * pending binding check is not a replacement accepted Context. */
	const struct pg_object *second = pg_binder(typing->graph);
	const struct pg_evidence *second_context = pg_prove_context_extension(typing, empty, second, universe);
	struct pg_synthesis_job *second_extension = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND,
		second, 2, (struct pg_synthesis_input[]){checked_input(empty), checked_input(universe)});
	const struct pg_source_scope *pending_parent = pg_synthesis_bind(&synthesis,
		root, name, second, pending_input(second_extension));
	const struct pg_evidence *second_ih_context = pg_prove_context_extension(typing, second_context, ih,
		pg_prove_thunk_type(typing, pg_prove_computation_type(typing, PG_TOTALITY_TOTAL,
			pg_effect_row(typing->graph, 0, NULL), pg_prove_projection(typing, second_context, universe))));
	const struct pg_source_scope *pending_ih = pg_synthesis_bind_hypothesis(&synthesis,
		pending_parent, second, ih, checked_input(second_ih_context));
	assert(pending_ih && pending_ih->context.pending && !pending_ih->context.checked);
	assert(!pg_synthesis_environment_input(&synthesis, pending_ih, &before));
	assert(before.context.checked == second_ih_context && !before.context.pending);
	jobs = synthesis.jobs.count;
	pg_synthesis_advance(&synthesis, 0);
	assert(!pg_synthesis_scope_context(pending_ih) && synthesis.steps == steps);
	assert(pg_synthesis_bind_hypothesis(&synthesis, pending_parent, second, ih, checked_input(second_ih_context)) == pending_ih);
	assert(synthesis.jobs.count == jobs);
	complete(&synthesis, request(&synthesis, pending_ih, "main:=*x;"), PG_SYNTHESIS_DONE);
	assert(pg_synthesis_scope_context(pending_ih) == second_ih_context);
	assert(!pg_synthesis_environment_input(&synthesis, pending_ih, &after));
	assert(after.context.checked == before.context.checked && !after.context.pending);
	jobs = synthesis.jobs.count;
	assert(pg_synthesis_bind_hypothesis(&synthesis, pending_parent, second, ih, checked_input(second_ih_context)) == pending_ih);
	assert(synthesis.jobs.count == jobs);
	/* Checked Context evidence is not evidence for a different lexical binder. */
	const struct pg_source_scope *invalid = pg_synthesis_bind(&synthesis, root, name,
		pg_binder(typing->graph), pending_input(extension));
	assert(invalid && !pg_synthesis_scope_context(invalid));
	struct pg_synthesis_job *validation = pg_pending_job(invalid->context.pending);
	complete(&synthesis, validation, PG_SYNTHESIS_REJECTED);
	assert(!validation->result && !pg_synthesis_result(validation));
	assert(!forwarded_output(validation).checked && !forwarded_output(validation).pending);
	assert(!pg_synthesis_scope_context(invalid));
	struct pg_synthesis_job *not_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_UNIVERSE_FORM,
		NULL, 1, &(struct pg_synthesis_input){.checked = empty});
	invalid = pg_synthesis_bind(&synthesis, root, name, binder, pending_input(not_context));
	assert(invalid);
	complete(&synthesis, pg_pending_job(invalid->context.pending), PG_SYNTHESIS_REJECTED);
	assert(!pg_synthesis_scope_context(invalid));
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("scope inputs: adapter-free checked contexts, stable pending keys and exact binder validation passed");
}

static void pending_context_contracts(struct pg_typing *typing)
{
	for (size_t chunk = 1; chunk <= 64; chunk *= 64) {
		struct pg_whnf_work work;
		struct pg_synthesis synthesis;
		assert(!pg_whnf_work_init(&work, typing->graph));
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
		const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
		const struct pg_evidence *empty = pg_synthesis_scope_context(root);
		const struct pg_evidence *universe = pg_prove_universe(typing, empty, 0);
		struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "x", .length = 1};
		const struct pg_object *first = pg_binder(typing->graph), *second = pg_binder(typing->graph);
		struct pg_synthesis_job *parent = pg_synthesis_plain_rule_inputs(&synthesis,
			PG_CONTEXT_EXTEND, first, 2, (struct pg_synthesis_input[]){checked_input(empty), checked_input(universe)});
		const struct pg_source_scope *outer = pg_synthesis_bind(&synthesis, root, name, first, pending_input(parent));
		struct pg_synthesis_job *domain = pg_synthesis_plain_rule_inputs(&synthesis,
			PG_UNIVERSE_FORM, NULL, 1, &(struct pg_synthesis_input){.pending = pg_synthesis_pending(parent)});
		struct pg_synthesis_job *extension = pg_synthesis_plain_rule_inputs(&synthesis,
			PG_CONTEXT_EXTEND, second, 2, (struct pg_synthesis_input[]){pending_input(parent), pending_input(domain)});
		size_t jobs = synthesis.jobs.count;
		const struct pg_source_scope *inner = pg_synthesis_bind(&synthesis, outer, name, second, pending_input(extension));
		assert(outer && inner && synthesis.jobs.count == jobs);
		assert(inner->context.pending == pg_synthesis_pending(extension));
		struct pg_synthesis_job *consumer = request(&synthesis, inner, "main:=x;");
		size_t proofs = typing->proofs.count;
		pg_synthesis_advance(&synthesis, 0);
		assert(!pg_synthesis_scope_context(inner) && !pg_synthesis_result(consumer));
		assert(!synthesis.steps && typing->proofs.count == proofs);
		for (size_t limit = 0; pg_synthesis_status(consumer) == PG_SYNTHESIS_PENDING; ++limit) {
			assert(limit < 1000);
			pg_synthesis_advance(&synthesis, chunk);
		}
		assert(pg_synthesis_status(consumer) == PG_SYNTHESIS_DONE);
		assert(pg_synthesis_scope_context(inner) == pg_synthesis_result(extension));
		assert(pg_evidence_subject(pg_synthesis_result(consumer))->core == pg_reference(typing->graph, second));
		jobs = synthesis.jobs.count;
		assert(pg_synthesis_bind(&synthesis, outer, name, second, pending_input(extension)) == inner);
		assert(synthesis.jobs.count == jobs);
		/* The exact shape is not an acceptance certificate for an invalid domain. */
		const struct pg_object *bad = pg_binder(typing->graph);
		struct pg_synthesis_job *invalid = pg_synthesis_plain_rule_inputs(&synthesis,
			PG_CONTEXT_EXTEND, bad, 2, (struct pg_synthesis_input[]){checked_input(empty), checked_input(empty)});
		jobs = synthesis.jobs.count;
		const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis, root, name, bad, pending_input(invalid));
		assert(scope && scope->context.pending == pg_synthesis_pending(invalid) && synthesis.jobs.count == jobs);
		complete(&synthesis, request(&synthesis, scope, "main:=x;"), PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_scope_context(scope) && !pg_synthesis_result(invalid));
		/* A matching binder under a different parent still needs validation. */
		scope = pg_synthesis_bind(&synthesis, root, name, second, pending_input(extension));
		assert(scope && scope->context.pending != pg_synthesis_pending(extension));
		complete(&synthesis, request(&synthesis, scope, "main:=x;"), PG_SYNTHESIS_REJECTED);
		const struct pg_evidence *indices = pg_synthesis_result(parent);
		const struct pg_evidence *index_universe = pg_prove_universe(typing, indices, 0);
		const struct pg_object *family = pg_binder(typing->graph);
		struct pg_synthesis_job *family_context = pg_synthesis_plain_rule_inputs(&synthesis,
			PG_CONTEXT_FAMILY_EXTEND, family, 3, (struct pg_synthesis_input[]){
				checked_input(empty), checked_input(indices), checked_input(index_universe)});
		jobs = synthesis.jobs.count;
		scope = pg_synthesis_bind(&synthesis, root, name, family, pending_input(family_context));
		assert(scope && scope->context.pending == pg_synthesis_pending(family_context) && synthesis.jobs.count == jobs);
		const struct pg_evidence *formed = complete(&synthesis, family_context, PG_SYNTHESIS_DONE);
		assert(formed && pg_synthesis_scope_context(scope) == formed);
		assert(pg_synthesis_bind(&synthesis, root, name, family, pending_input(family_context)) == scope);
		const struct pg_object *bad_family = pg_binder(typing->graph);
		invalid = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_FAMILY_EXTEND,
			bad_family, 3, (struct pg_synthesis_input[]){checked_input(empty), checked_input(empty), checked_input(universe)});
		scope = pg_synthesis_bind(&synthesis, root, name, bad_family, pending_input(invalid));
		assert(scope && scope->context.pending == pg_synthesis_pending(invalid));
		complete(&synthesis, invalid, PG_SYNTHESIS_REJECTED);
		assert(!pg_synthesis_scope_context(scope));
		pg_synthesis_destroy(&synthesis);
		pg_whnf_work_destroy(&work);
	}
	puts("pending Context contracts: direct rules, delayed parents, invalid domains/families and exact scope checks passed");
}

static void annotation_inputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis, foreign;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_evidence *empty = pg_synthesis_scope_context(root);
	const struct pg_evidence *u0 = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *u1 = pg_prove_universe(typing, empty, 1);
	size_t jobs = synthesis.jobs.count;
	struct pg_synthesis_job *check = pg_synthesis_source_expect(&synthesis, root, checked_input(u0), checked_input(u1));
	assert(check && synthesis.jobs.count == jobs + 1);
	assert(pg_synthesis_work_role(check)->size == 2 * sizeof(struct pg_synthesis_job *));
	const struct pg_source_scope *scope;
	struct pg_synthesis_input term, type;
	assert(!pg_synthesis_source_expect_input(&synthesis, check, &scope, &term, &type));
	assert(scope == root && term.checked == u0 && type.checked == u1 && !term.pending && !type.pending);
	pg_synthesis_advance(&synthesis, 0);
	assert(!synthesis.steps && !pg_synthesis_result(check));
	const struct pg_evidence *result = complete(&synthesis, check, PG_SYNTHESIS_DONE);
	assert(result && pg_evidence_subject(result)->core == pg_universe(typing->graph, 0));
	jobs = synthesis.jobs.count;
	assert(pg_synthesis_source_expect(&synthesis, root, checked_input(u0), checked_input(u1)) == check);
	assert(synthesis.jobs.count == jobs);
	struct pg_synthesis_job *pending = request(&synthesis, root, "main:=@;");
	struct pg_synthesis_job *other = pg_synthesis_source_expect(&synthesis, root, pending_input(pending), checked_input(u1));
	assert(other && other != check && complete(&synthesis, other, PG_SYNTHESIS_DONE) == result);
	assert(pg_synthesis_source_expect(&synthesis, root, pending_input(pending), checked_input(u1)) == other);
	assert(!pg_synthesis_source_expect_input(&synthesis, other, &scope, &term, &type));
	assert(term.pending == pg_synthesis_pending(pending) && !term.checked && type.checked == u1);
	struct pg_synthesis_job *foreign_job = request(&foreign, pg_synthesis_root(&foreign), "main:=@;");
	jobs = synthesis.jobs.count;
	assert(!pg_synthesis_source_expect(&synthesis, root, (struct pg_synthesis_input){u0, pg_synthesis_pending(pending)}, checked_input(u1)));
	assert(!pg_synthesis_source_expect(&synthesis, root, pending_input(foreign_job), checked_input(u1)));
	assert(!pg_synthesis_source_expect(&synthesis, pg_synthesis_root(&foreign), checked_input(u0), checked_input(u1)));
	struct pg_typing foreign_typing;
	assert(!pg_typing_init(&foreign_typing, typing->graph));
	const struct pg_evidence *foreign_type = pg_prove_universe(&foreign_typing, pg_prove_empty_context(&foreign_typing), 1);
	assert(foreign_type && !pg_synthesis_source_expect(&synthesis, root, checked_input(u0), checked_input(foreign_type)));
	assert(synthesis.jobs.count == jobs);
	pg_typing_destroy(&foreign_typing);
	complete(&synthesis, pg_synthesis_source_expect(&synthesis, root, checked_input(u0), checked_input(u0)), PG_SYNTHESIS_REJECTED);
	/* Checked endpoints do not imply that their destination context is ready. */
	pending = request(&synthesis, root, "main:=@{unit:*;};");
	const struct pg_object *binder = pg_binder(typing->graph);
	struct pg_synthesis_job *extension = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EXTEND,
		binder, 2, (struct pg_synthesis_input[]){checked_input(empty), pending_input(pending)});
	struct pg_token name = {.kind = PG_TOKEN_IDENT, .text = "x", .length = 1};
	scope = pg_synthesis_bind(&synthesis, root, name, binder, pending_input(extension));
	check = pg_synthesis_source_expect(&synthesis, scope, checked_input(u0), checked_input(u1));
	assert(scope && check && !pg_synthesis_scope_context(scope));
	while (!pg_synthesis_scope_context(scope)) {
		assert(synthesis.ready && synthesis.steps < 10000);
		assert(pg_synthesis_status(check) == PG_SYNTHESIS_PENDING);
		pg_synthesis_advance(&synthesis, 1);
	}
	result = complete(&synthesis, check, PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(result) == pg_evidence_context(pg_synthesis_scope_context(scope)));
	assert(pg_evidence_subject(result)->core == pg_universe(typing->graph, 0));
	const struct pg_evidence *scoped = pg_prove_universe(typing, pg_synthesis_scope_context(scope), 0);
	complete(&synthesis, pg_synthesis_source_expect(&synthesis, root, checked_input(scoped), checked_input(u1)), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&foreign);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("annotations: direct checked inputs, immutable pending keys and context suspension passed");
}

static void family_reification(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *u1 = pg_prove_universe(typing, empty, 1);
	const struct pg_object *binder = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, binder, u1);
	const struct pg_evidence *family = pg_prove_family_abstraction(typing, context,
		pg_prove_value_type(typing, pg_prove_variable(typing, context, binder)));
	assert(family && pg_evidence_subject(family)->operand_count == 2);
	const struct pg_object *next = pg_binder(typing->graph);
	const struct pg_evidence *nested_context = pg_prove_context_extension(typing, context, next,
		pg_prove_projection(typing, context, u1));
	const struct pg_evidence *nested = pg_prove_family_abstraction(typing, context,
		pg_prove_family_abstraction(typing, nested_context,
			pg_prove_value_type(typing, pg_prove_variable(typing, nested_context, next))));
	const struct pg_evidence *u0 = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *partial = pg_prove_family_application(typing, nested, pg_prove_type_value(typing, u0));
	const struct pg_evidence *projected = pg_prove_projection(typing, context, family);
	const struct pg_evidence *cases[] = {family, partial, projected};
	const struct pg_evidence *contexts[] = {empty, empty, context};
	struct pg_typed_query *origin = pg_construction_origin_request(typing, partial);
	struct pg_typed_query *application = pg_application_body_request(typing, nested,
		pg_prove_type_value(typing, u0));
	assert(origin && application && !pg_typed_query_steps(origin) && !pg_typed_query_steps(application));
	int origin_completed = 0;
	for (size_t i = 0; i < 3; ++i) {
		struct pg_synthesis_input input = checked_input(cases[i]);
		size_t saved_jobs = synthesis.jobs.count, saved_proofs = typing->proofs.count;
		size_t saved_terms = typing->graph->terms.count, saved_occurrences = typing->occurrences.count;
		uint64_t before = synthesis.steps;
		struct pg_synthesis_input normalized = pg_synthesis_normalize_classifier(&synthesis,
			checked_input(contexts[i]), input);
		assert(normalized.checked == cases[i] && !normalized.pending);
		assert(pg_synthesis_input_result(normalized) == cases[i]);
		assert(pg_synthesis_normalize_classifier(&synthesis, checked_input(contexts[i]), input).checked == cases[i]);
		pg_synthesis_advance(&synthesis, 0);
		assert(saved_jobs == synthesis.jobs.count && saved_proofs == typing->proofs.count);
		assert(saved_terms == typing->graph->terms.count && saved_occurrences == typing->occurrences.count && before == synthesis.steps);
		struct pg_synthesis_input adapted = pg_synthesis_family_function(&synthesis, input);
		assert(adapted.pending && pg_synthesis_work_role(pg_pending_job(adapted.pending))->size == sizeof(void *) + sizeof(struct pg_synthesis_input));
		assert(adapted.pending == pg_synthesis_family_function(&synthesis, input).pending);
		uint64_t steps = synthesis.steps;
		uint64_t query_steps = pg_typed_query_steps(origin) + pg_typed_query_steps(application);
		pg_synthesis_advance(&synthesis, 0);
		assert(steps == synthesis.steps && !pg_synthesis_input_result(adapted));
		assert(query_steps == pg_typed_query_steps(origin) + pg_typed_query_steps(application));
		while (pg_synthesis_pending_status(adapted.pending) == PG_SYNTHESIS_PENDING) {
			int pending_origin = !origin->status;
			uint64_t before_origin = pg_typed_query_steps(origin);
			uint64_t before_application = pg_typed_query_steps(application);
			pg_synthesis_advance_pending(&synthesis, adapted.pending, 1);
			assert(pg_typed_query_steps(origin) + pg_typed_query_steps(application)
				<= before_origin + before_application + 1);
			if (i == 1 && pending_origin && origin->status) {
				assert(pg_typed_query_steps(origin) == before_origin + 1);
				assert(pg_typed_query_steps(application) == before_application);
				origin_completed = 1;
			}
			assert(synthesis.steps - steps < 10000);
		}
		const struct pg_evidence *function = pg_synthesis_input_result(adapted);
		assert(function && pg_evidence_judgement(function) == PG_JUDGEMENT_COMPUTATION);
		assert(!pg_pending_job(adapted.pending)->result);
		const struct pg_evidence *argument = pg_prove_type_value(typing, pg_prove_projection(typing, contexts[i], u0));
		const struct pg_evidence *applied = pg_prove_application(typing, function, argument);
		assert(applied);
		const struct pg_evidence *result = pg_prove_return_value(typing, normalize(&synthesis, contexts[i], applied));
		assert(result && pg_evidence_subject(result)->core == pg_universe(typing->graph, 0));
		struct pg_synthesis_input context_input = checked_input(contexts[i]);
		struct pg_synthesis_job *contract = pg_synthesis_family_contract(&synthesis, context_input, adapted);
		assert(contract && pg_synthesis_work_role(contract)->size == sizeof(void *) + sizeof(struct pg_synthesis_input));
		const struct pg_evidence *roundtrip = complete(&synthesis, contract, PG_SYNTHESIS_DONE);
		assert(roundtrip && pg_evidence_judgement(roundtrip) == PG_JUDGEMENT_TYPE_FAMILY);
		assert(!contract->result);
		assert(pg_alpha_equal(pg_evidence_classifier(roundtrip), pg_evidence_classifier(cases[i])) == 1);
		size_t domain_jobs = synthesis.jobs.count;
		struct pg_typed_query *parameter = pg_family_parameter_request(typing, cases[i], 0);
		assert(parameter && synthesis.jobs.count == domain_jobs);
		uint64_t parameter_steps = pg_typed_query_steps(parameter), domain_steps = synthesis.steps;
		assert(pg_synthesis_advance_pending(&synthesis, &parameter->pending, 0) == PG_SYNTHESIS_PENDING);
		assert(pg_typed_query_steps(parameter) == parameter_steps && synthesis.steps == domain_steps);
		const struct pg_evidence *parameter_scope = complete_pending(&synthesis, &parameter->pending, PG_SYNTHESIS_DONE);
		assert(parameter_scope && pg_evidence_rule(parameter_scope) == PG_CONTEXT_EXTEND);
		const struct pg_evidence *parameter_type = pg_context_declared_input(typing, parameter_scope);
		assert(pg_evidence_subject(parameter_type)->core == pg_universe(typing->graph, 1));
		assert(pg_evidence_context(parameter_type) == pg_evidence_context(contexts[i]));
		assert(pg_family_parameter_request(typing, cases[i], 0) == parameter);
		assert(pg_synthesis_advance_pending(&synthesis, &parameter->pending, 0) == PG_SYNTHESIS_DONE);
		assert(synthesis.jobs.count == domain_jobs);
		struct pg_synthesis_job *alias = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2,
			(struct pg_synthesis_input[]){context_input, input});
		struct pg_synthesis_input pending = pg_synthesis_family_function(&synthesis, pending_input(alias));
		assert(pending.pending && pending.pending == pg_synthesis_family_function(&synthesis, pending_input(alias)).pending);
		assert(complete_input(&synthesis, pending, PG_SYNTHESIS_DONE) == function);
		assert(!pg_pending_job(pending.pending)->result);
		pg_synthesis_advance(&synthesis, 64);
		size_t jobs = synthesis.jobs.count, proofs = typing->proofs.count, terms = typing->graph->terms.count;
		steps = synthesis.steps;
		assert(pg_synthesis_family_function(&synthesis, input).pending == adapted.pending);
		assert(pg_synthesis_family_function(&synthesis, pending_input(alias)).pending == pending.pending);
		assert(pg_synthesis_family_contract(&synthesis, context_input, adapted) == contract);
		pg_synthesis_advance(&synthesis, 64);
		assert(jobs == synthesis.jobs.count && proofs == typing->proofs.count && terms == typing->graph->terms.count);
		assert(steps == synthesis.steps);
	}
	assert(origin_completed && origin->status == 1 && application->status == 1);
	struct pg_synthesis_input context_input = checked_input(empty), input = checked_input(family);
	struct pg_synthesis_job *pending_context = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL);
	assert(pending_context);
	size_t requests = synthesis.jobs.count;
	uint64_t before = synthesis.steps;
	struct pg_synthesis_input delayed = pg_synthesis_normalize_classifier(&synthesis, pending_input(pending_context), input);
	assert(delayed.pending && !delayed.checked && synthesis.jobs.count == requests + 1);
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == before && !pg_synthesis_input_result(delayed));
	assert(complete(&synthesis, pg_pending_job(delayed.pending), PG_SYNTHESIS_DONE) == family);
	assert(pg_synthesis_normalize_classifier(&synthesis, pending_input(pending_context), input).pending == delayed.pending);
	struct pg_synthesis_input wrong_scope = pg_synthesis_normalize_classifier(&synthesis,
		pending_input(pending_context), checked_input(projected));
	assert(wrong_scope.pending && !wrong_scope.checked);
	complete(&synthesis, pg_pending_job(wrong_scope.pending), PG_SYNTHESIS_REJECTED);
	requests = synthesis.jobs.count;
	struct pg_synthesis_input invalid_context = pg_synthesis_normalize_classifier(&synthesis, checked_input(context), input);
	assert(!invalid_context.checked && !invalid_context.pending);
	assert(requests == synthesis.jobs.count);
	assert(complete(&synthesis, pg_synthesis_family_contract(&synthesis, context_input, input), PG_SYNTHESIS_DONE) == family);
	complete(&synthesis, pg_synthesis_family_contract(&synthesis,
		checked_input(context), input), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_input producer = pg_synthesis_family_function(&synthesis, input);
	struct pg_synthesis_input invalid = {.checked = family, .pending = pg_synthesis_pending(pg_pending_job(producer.pending))};
	struct pg_synthesis_input rejected = pg_synthesis_normalize_classifier(&synthesis, context_input, invalid);
	assert(!rejected.checked && !rejected.pending);
	assert(!pg_synthesis_family_function(&synthesis, invalid).pending && !pg_synthesis_family_function(&synthesis, invalid).checked);
	assert(!pg_synthesis_family_contract(&synthesis, invalid, input));
	struct pg_synthesis foreign;
	assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
	size_t jobs = foreign.jobs.count;
	rejected = pg_synthesis_normalize_classifier(&foreign, context_input, producer);
	assert(!rejected.checked && !rejected.pending);
	assert(!pg_synthesis_family_function(&foreign, producer).pending && !pg_synthesis_family_function(&foreign, producer).checked);
	assert(!pg_synthesis_family_contract(&foreign, context_input, producer));
	assert(!pg_synthesis_inductive_instance(&foreign, producer));
	assert(jobs == foreign.jobs.count);
	pg_synthesis_destroy(&foreign);
	const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, pg_synthesis_root(&synthesis),
		(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "F", .length = 1}, (struct pg_synthesis_input){.checked = family});
	assert(scope);
	struct pg_synthesis_job *wrong_domain = request(&synthesis, scope, "main := F #Int;");
	before = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == before && !pg_synthesis_result(wrong_domain));
	complete(&synthesis, wrong_domain, PG_SYNTHESIS_REJECTED);
	/* A selected declaration may be convertible but not alpha-equal to the
	 * argument classifier. The existing query and ordinary post-check suffice. */
	const struct pg_evidence *redex_type = pg_prove_value_type(typing,
		pg_prove_total_pure_value(typing, pg_prove_return_contract(typing, PG_TOTALITY_TOTAL,
			pg_prove_type_value(typing, u1))));
	assert(redex_type && pg_alpha_equal(pg_evidence_subject(redex_type)->core, pg_evidence_subject(u1)->core) != 1);
	const unsigned chunks[] = {1, 7, 64};
	for (size_t i = 0; i < sizeof(chunks) / sizeof(*chunks); ++i) {
		const struct pg_evidence *parameter_context = pg_prove_context_extension(typing, empty,
			pg_binder(typing->graph), redex_type);
		const struct pg_evidence *redex_family = pg_prove_family_abstraction(typing, parameter_context,
			pg_prove_projection(typing, parameter_context, u0));
		assert(redex_family);
		const struct pg_source_scope *named = pg_synthesis_name(&synthesis, pg_synthesis_root(&synthesis),
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "D", .length = 1}, checked_input(redex_family));
		struct pg_synthesis_job *call = request(&synthesis, named, "main := D (@);");
		uint64_t before_call = synthesis.steps;
		struct pg_typed_query *parameter = pg_family_parameter_request(typing, redex_family, 0);
		uint64_t before_query = pg_typed_query_steps(parameter);
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == before_call && pg_typed_query_steps(parameter) == before_query);
		while (pg_synthesis_status(call) == PG_SYNTHESIS_PENDING) {
			assert(synthesis.steps - before_call < 10000);
			uint64_t before_slice = synthesis.steps, query_slice = pg_typed_query_steps(parameter);
			pg_synthesis_advance(&synthesis, chunks[i]);
			assert(synthesis.steps - before_slice <= chunks[i]);
			assert(pg_typed_query_steps(parameter) - query_slice <= chunks[i]);
		}
		assert(pg_synthesis_status(call) == PG_SYNTHESIS_DONE && parameter->status == 1);
		assert(pg_context_declared_input(typing, pg_typed_query_result(parameter)) == redex_type);
		same_judgement(normalize(&synthesis, empty, pg_synthesis_result(call)), u0);
	}
	const struct pg_evidence *quoted = complete(&synthesis, request(&synthesis, scope, "main := &F;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *call = pg_prove_application(typing, pg_prove_force(typing, quoted),
		pg_prove_type_value(typing, pg_prove_universe(typing, empty, 0)));
	assert(call);
	const struct pg_evidence *returned = pg_prove_return_value(typing, normalize(&synthesis, empty, call));
	assert(returned && pg_evidence_subject(returned)->core == pg_universe(typing->graph, 0));
	pg_synthesis_destroy(&synthesis);
	for (uint64_t cutoff = 0; ; ++cutoff) {
		assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
		struct pg_synthesis_input adapted = pg_synthesis_family_function(&synthesis,
			checked_input(projected));
		struct pg_synthesis_job *contract = pg_synthesis_family_contract(&synthesis,
			checked_input(context), adapted);
		pg_synthesis_advance(&synthesis, cutoff);
		int done = pg_synthesis_status(contract) == PG_SYNTHESIS_DONE;
		assert(done || pg_synthesis_status(contract) == PG_SYNTHESIS_PENDING);
		pg_synthesis_destroy(&synthesis);
		assert(cutoff < 1000);
		if (done) break;
	}
	pg_whnf_work_destroy(&work);
	puts("family reification: retained declaration inputs are not mistaken for nominal data");
}

static void resolved_family_requests(struct pg_typing *typing)
{
	static const struct pg_synthesis_work_class producer = {
		.pending = PG_PENDING_SYNTHESIS, .advance = receipt_producer_step};
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *universe = pg_prove_universe(typing, empty, 1);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, pg_binder(typing->graph), universe);
	const struct pg_evidence *family = pg_prove_family_abstraction(typing, context,
		pg_prove_value_type(typing, pg_prove_variable(typing, context, pg_evidence_context(context)->binder)));
	assert(family);
	size_t jobs = synthesis.jobs.count;
	assert(pg_synthesis_family_function(&synthesis, checked_input(universe)).checked == universe);
	assert(synthesis.jobs.count == jobs && !synthesis.steps);
	const void *first_key[] = {family, &first_key}, *second_key[] = {family, &second_key};
	struct pg_synthesis_job *first = pg_synthesis_work_request(&synthesis, &producer, 2, first_key);
	struct pg_synthesis_job *second = pg_synthesis_work_request(&synthesis, &producer, 2, second_key);
	struct pg_synthesis_input owner = pg_synthesis_family_function(&synthesis, pending_input(first));
	struct pg_synthesis_input other = pg_synthesis_family_function(&synthesis, pending_input(second));
	assert(owner.pending && other.pending && owner.pending != other.pending && synthesis.jobs.count == jobs + 4);
	assert(pg_synthesis_advance_pending(&synthesis, owner.pending, 0) == PG_SYNTHESIS_PENDING && !synthesis.steps);
	while (!synthesis.resolved_requests.count) {
		pg_synthesis_advance_pending(&synthesis, owner.pending, 1);
		assert(synthesis.steps < 1000);
	}
	jobs = synthesis.jobs.count;
	uint64_t steps = synthesis.steps;
	assert(pg_synthesis_family_function(&synthesis, checked_input(family)).pending == owner.pending);
	assert(jobs == synthesis.jobs.count && steps == synthesis.steps);
	const struct pg_evidence *result = complete_input(&synthesis, owner, PG_SYNTHESIS_DONE);
	assert(result && pg_evidence_judgement(result) == PG_JUDGEMENT_COMPUTATION);
	jobs = synthesis.jobs.count;
	assert(complete_input(&synthesis, other, PG_SYNTHESIS_DONE) == result);
	assert(jobs == synthesis.jobs.count);
	assert(!pg_pending_job(owner.pending)->result && !pg_pending_job(other.pending)->result);
	assert(forwarded_output(pg_pending_job(other.pending)).pending == owner.pending);
	assert(pg_synthesis_family_function(&synthesis, pending_input(first)).pending == owner.pending);
	assert(pg_synthesis_family_function(&synthesis, pending_input(second)).pending == other.pending);
	const struct pg_evidence *scoped = pg_prove_projection(typing, context, family);
	assert(scoped && pg_evidence_subject(scoped)->core == pg_evidence_subject(family)->core);
	struct pg_synthesis_input distinct = pg_synthesis_family_function(&synthesis, checked_input(scoped));
	assert(distinct.pending && distinct.pending != owner.pending);
	const struct pg_evidence *projected = complete_input(&synthesis, distinct, PG_SYNTHESIS_DONE);
	assert(projected && pg_evidence_context(projected) == pg_evidence_context(context));
	const void *contract_key[] = {result, &contract_key};
	struct pg_synthesis_job *function = pg_synthesis_work_request(&synthesis, &producer, 2, contract_key);
	struct pg_synthesis_job *contract = pg_synthesis_family_contract(&synthesis, checked_input(empty), pending_input(function));
	assert(contract);
	while (!forwarded_output(contract).pending && !forwarded_output(contract).checked) {
		pg_synthesis_advance(&synthesis, 1);
		assert(synthesis.steps < 10000);
	}
	assert(!contract->result);
	jobs = synthesis.jobs.count;
	steps = synthesis.steps;
	assert(pg_synthesis_family_contract(&synthesis, checked_input(empty), checked_input(result)) == contract);
	assert(jobs == synthesis.jobs.count && steps == synthesis.steps);
	const struct pg_evidence *roundtrip = complete(&synthesis, contract, PG_SYNTHESIS_DONE);
	assert(roundtrip && pg_evidence_judgement(roundtrip) == PG_JUDGEMENT_TYPE_FAMILY);
	assert(!contract->result);
	assert(pg_synthesis_family_contract(&synthesis, checked_input(empty), pending_input(function)) == contract);
	struct pg_synthesis_job *wrong = pg_synthesis_family_contract(&synthesis, checked_input(context), checked_input(result));
	assert(wrong && wrong != contract);
	complete(&synthesis, wrong, PG_SYNTHESIS_REJECTED);
	steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 100);
	assert(steps == synthesis.steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("resolved family requests: one construction owner, borrowed outputs, direct checked values and exact scopes passed");
}

static void graded_application(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_IMPLICIT_THUNK));
	const struct pg_evidence *empty = pg_prove_empty_context(typing);
	const struct pg_evidence *u0 = pg_prove_universe(typing, empty, 0);
	const struct pg_evidence *u1 = pg_prove_universe(typing, empty, 1);
	const struct pg_evidence *argument = pg_prove_type_value(typing, u0);
	const struct pg_object *x = pg_binder(typing->graph);
	const struct pg_evidence *context = pg_prove_context_extension(typing, empty, x, u1);
	const struct pg_effect_row *row = pg_effect_row(typing->graph, 0, NULL);
	for (enum pg_totality grade = PG_TOTALITY_UNSPECIFIED; grade <= PG_TOTALITY_TOTAL; ++grade) {
		for (size_t effectful = 0; effectful < 2; ++effectful) {
			const struct pg_effect_row *effects = effectful ? pg_effect_row(typing->graph, 1,
				(const struct pg_object *[]){&pg_return_operation}) : row;
			/* Logical callees must use the same checked family contract as
			 * ordinary callees, including its effect and termination boundary. */
			const struct pg_object *index = pg_binder(typing->graph), *callback = pg_binder(typing->graph);
			const struct pg_evidence *index_context = pg_prove_context_extension(typing, empty, index, u0);
			const struct pg_evidence *callback_type = pg_prove_thunk_type(typing,
				pg_prove_pi(typing, index_context,
					pg_prove_computation_type(typing, grade, effects,
						pg_prove_projection(typing, index_context, u0))));
			const struct pg_evidence *callback_context = pg_prove_context_extension(typing, empty, callback, callback_type);
			const struct pg_source_scope *callback_scope = pg_synthesis_bind(&synthesis, pg_synthesis_root(&synthesis),
				(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "f", .length = 1}, callback, checked_input(callback_context));
			assert(callback_scope);
			complete(&synthesis, program(&synthesis, callback_scope,
				"D:=\\F:@->@=>F; applied:=D f;"),
				effectful ? PG_SYNTHESIS_REJECTED : grade == PG_TOTALITY_TOTAL ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_UNSUPPORTED);
			const struct pg_evidence *type = pg_prove_computation_type(typing, grade, effects, u1);
			const struct pg_object *m = pg_binder(typing->graph);
			const struct pg_evidence *scope = pg_prove_context_extension(typing, empty, m,
				pg_prove_thunk_type(typing, type));
			const struct pg_evidence *neutral = pg_prove_force(typing, pg_prove_variable(typing, scope, m));
			assert(neutral && !pg_prove_return_value(typing, neutral));
			struct pg_synthesis_job *result_job = pg_synthesis_return(&synthesis, scope, neutral);
			const struct pg_evidence *result = complete(&synthesis, result_job,
				grade == PG_TOTALITY_TOTAL && !effectful ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_UNSUPPORTED);
			assert(pg_synthesis_return(&synthesis, scope, neutral) == result_job);
			if (!result) continue;
			assert(pg_evidence_rule(result) == PG_TOTAL_PURE_VALUE);
			assert(pg_evidence_classifier(result) == pg_evidence_subject(u1)->core);
			const struct pg_evidence *substitution = pg_prove_substitution_pair(typing,
				pg_prove_substitution_projection(typing, empty, empty), scope,
				pg_prove_thunk(typing, pg_prove_return_contract(typing, grade, argument)));
			const struct pg_evidence *specialized = pg_prove_reindex(typing, substitution, result);
			assert(specialized);
			same_judgement(normalize(&synthesis, empty, specialized), argument);
		}
		const struct pg_evidence *body = pg_prove_return_contract(typing, grade, pg_prove_variable(typing, context, x));
		const struct pg_evidence *f = pg_prove_lambda(typing,
			pg_prove_pi(typing, context, pg_prove_classifier(typing, context, body)), body);
		const struct pg_evidence *producer = pg_prove_return_contract(typing, grade,
			pg_prove_thunk(typing, f));
		assert(f && producer);
		const char *names[] = {"f", "Arg", "Producer"};
		const struct pg_evidence *proofs[] = {f, argument, producer};
		const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
		for (size_t i = 0; i < 3; ++i)
			scope = pg_synthesis_name(&synthesis, scope,
				(struct pg_token){.kind = PG_TOKEN_IDENT, .text = names[i], .length = strlen(names[i])}, (struct pg_synthesis_input){.checked = proofs[i]});
		const char *sources[] = {
			"main := f Arg;", "main := f (f Arg);",
			"main := { x := f Arg; f x; };", "main := Producer Arg;"
		};
		for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
			const struct pg_evidence *call = complete(&synthesis, request(&synthesis, scope, sources[i]), PG_SYNTHESIS_DONE);
			enum pg_totality actual;
			const struct pg_term *result;
			assert(call && pg_pure_computation_type_view(pg_evidence_classifier(call), &actual, &result));
			assert(actual == grade && result == pg_evidence_subject(u1)->core);
			const struct pg_evidence *returned = pg_prove_return_value(typing, normalize(&synthesis, empty, call));
			assert(returned && pg_evidence_subject(returned)->core == pg_evidence_subject(argument)->core);
			for (enum pg_totality target = PG_TOTALITY_UNSPECIFIED; target <= PG_TOTALITY_TOTAL; ++target) {
				const struct pg_evidence *type = pg_prove_computation_type(typing, target, row, u1);
				struct pg_synthesis_job *check = pg_synthesis_expect_inputs(&synthesis,
					(struct pg_synthesis_input){.checked = call}, (struct pg_synthesis_input){.checked = type});
				const struct pg_evidence *checked = complete(&synthesis, check,
					grade >= target ? PG_SYNTHESIS_DONE : PG_SYNTHESIS_REJECTED);
				if (checked) assert(pg_evidence_classifier(checked) == pg_evidence_subject(type)->core);
			}
		}
		struct pg_synthesis_job *flag = request(&synthesis, scope, "Flag:=@{yes:*; no:*;};");
		complete(&synthesis, flag, PG_SYNTHESIS_DONE);
		scope = pg_synthesis_name(&synthesis, scope,
			(struct pg_token){.kind = PG_TOKEN_IDENT, .text = "Flag", .length = 4}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(flag)});
		const char *branches[] = {
			"main:=\\b:Flag=>b @yes=>f Arg @no=>Arg;",
			"main:=\\b:Flag=>b @yes=>Arg @no=>f Arg;"
		};
		for (size_t i = 0; i < 2; ++i) {
			const struct pg_evidence *match = complete(&synthesis, request(&synthesis, scope, branches[i]), PG_SYNTHESIS_DONE);
			const struct pg_term *domain, *codomain, *result;
			const struct pg_object *binder;
			enum pg_totality actual;
			assert(pg_pi_view(pg_evidence_classifier(match), &domain, &binder, &codomain));
			assert(pg_pure_computation_type_view(codomain, &actual, &result));
			assert(actual == grade && result == pg_evidence_subject(u1)->core);
		}
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	puts("graded source application: sequencing and Match preserve guarantees; post-checks only weaken");
}

static uint64_t match_result_inputs(size_t chunk)
{
	struct pg_graph graph;
	struct pg_typing owner, *typing = &owner;
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_graph_init(&graph) && !pg_typing_init(typing, &graph));
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const char *prefix = "Nat:=@{zero:*; succ:*->*;};"
		"Positive:=@\\n:Nat=>{step:(k:Nat)->* (Nat.succ k);};";
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	struct pg_synthesis_job *definitions = program(&synthesis, scope, prefix);
	complete(&synthesis, definitions, PG_SYNTHESIS_DONE);
	const struct pg_token names[] = {
		{.kind = PG_TOKEN_IDENT, .text = "Nat", .length = 3},
		{.kind = PG_TOKEN_IDENT, .text = "Positive", .length = 8}
	};
	for (size_t i = 0; i < 2; ++i)
		scope = pg_synthesis_name(&synthesis, scope, names[i],
			pending_input(pg_synthesis_definition(definitions, names[i])));
	assert(scope);
	/* Only an application equation supplies the carrier of a fully refuted
	 * Match. Its absent branch body must never be accepted or type-checked. */
	struct pg_synthesis_job *applied = request(&synthesis, scope,
		"main:=(\\f:(edge:Positive Nat.zero)->Nat=>Nat.zero)"
		" &(&(\\edge:Positive Nat.zero=>edge @step n=>Missing));");
	const struct pg_source_scope *input_scope;
	const struct pg_syntax *application;
	assert(!pg_synthesis_source_input(&synthesis, applied, &input_scope, &application));
	assert(input_scope == scope && application->kind == PG_SYNTAX_APPLICATION);
	assert(applied == pg_synthesis_source_application(&synthesis, scope, application));
	assert(pg_synthesis_work_role(applied)->size == 15 * sizeof(void *));
	assert(applied->input_count == 2 && applied->inputs[0] == scope && applied->inputs[1] == application);
	assert(!applied->result && !forwarded_output(applied).pending);
	assert(!pg_synthesis_application_callable(NULL) && !pg_synthesis_callable(&synthesis, NULL).source);
	struct pg_synthesis foreign;
	assert(!pg_synthesis_init(&foreign, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_source_application(&foreign, scope, application));
	assert(pg_synthesis_source_input(&foreign, applied, &input_scope, &application) == -1);
	pg_synthesis_destroy(&foreign);
	assert(!pg_synthesis_source_input(&synthesis, applied, &input_scope, &application));
	struct pg_synthesis_job *no_inputs = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_EMPTY, NULL, 0, NULL);
	assert(!pg_synthesis_application_callable(no_inputs) && !pg_synthesis_is_match(no_inputs));
	assert(!pg_synthesis_match_result_input(&synthesis, no_inputs, NULL));
	assert(!pg_synthesis_match_result_input(&synthesis, NULL, NULL));
	/* Establish the carrier before proposing competing equations. Creation
	 * order alone does not order their independently checked dependencies. */
	complete(&synthesis, applied, PG_SYNTHESIS_DONE);
	const char *alternate = "main:=(\\g:(edge:Positive Nat.zero)->Nat=>Nat.zero) Missing;";
	struct pg_parser parser;
	struct pg_definition definition;
	pg_parser_init(&parser, typing->graph, alternate, strlen(alternate));
	assert(pg_parser_next(&parser, &definition) == 1);
	struct pg_syntax *shared = pg_alloc(typing->graph, sizeof(*shared));
	assert(shared);
	*shared = *definition.expression;
	shared->right = application->right;
	struct pg_synthesis_job *second = pg_synthesis_request(&synthesis, scope, shared);
	assert(second && second != applied);
	/* A second carrier on the same Match must reject, not overwrite the
	 * first caller's equation or invalidate its successful checking. */
	const char *conflict = "main:=(\\g:(edge:Positive Nat.zero)->Positive Nat.zero=>Nat.zero) Missing;";
	pg_parser_init(&parser, typing->graph, conflict, strlen(conflict));
	assert(pg_parser_next(&parser, &definition) == 1);
	struct pg_syntax *conflicting = pg_alloc(typing->graph, sizeof(*conflicting));
	assert(conflicting);
	*conflicting = *definition.expression;
	conflicting->right = application->right;
	struct pg_synthesis_job *third = pg_synthesis_request(&synthesis, scope, conflicting);
	assert(third && third != second && third != applied);
	uint64_t initial_steps = synthesis.steps;
	size_t initial_jobs = synthesis.jobs.count, initial_proofs = typing->proofs.count;
	const struct pg_evidence *initial_result = pg_synthesis_result(applied);
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == initial_steps && synthesis.jobs.count == initial_jobs);
	assert(typing->proofs.count == initial_proofs && pg_synthesis_result(applied) == initial_result);
	while (synthesis.ready) {
		assert(synthesis.steps - initial_steps < 10000);
		uint64_t before = synthesis.steps;
		pg_synthesis_advance(&synthesis, chunk);
		assert(synthesis.steps - before <= chunk);
	}
	assert(pg_synthesis_status(applied) == PG_SYNTHESIS_DONE && pg_synthesis_result(applied));
	assert(pg_synthesis_status(second) == PG_SYNTHESIS_DONE && pg_synthesis_result(second));
	assert(pg_synthesis_status(third) == PG_SYNTHESIS_REJECTED && !pg_synthesis_result(third));
	assert(!applied->result && !second->result && !third->result);
	struct pg_synthesis_input checked_output = forwarded_output(applied);
	assert(checked_output.pending && pg_synthesis_input_result(checked_output) == pg_synthesis_result(applied));
	size_t retained_jobs = synthesis.jobs.count, retained_proofs = typing->proofs.count;
	assert(pg_synthesis_source_application(&synthesis, scope, application) == applied);
	assert(pg_synthesis_input_result(forwarded_output(applied)) == pg_synthesis_result(applied));
	assert(synthesis.jobs.count == retained_jobs && typing->proofs.count == retained_proofs);
	uint64_t equation_steps = synthesis.steps;
	const struct pg_evidence *result = complete(&synthesis,
		pg_synthesis_nf(&synthesis, pg_synthesis_scope_context(scope), pg_synthesis_result(applied)), PG_SYNTHESIS_DONE);
	const struct pg_evidence *zero = complete(&synthesis,
		request(&synthesis, scope, "main:=Nat.zero;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(result)->core == pg_application(typing->graph,
		pg_reference(typing->graph, &pg_return_operation), pg_evidence_subject(zero)->core));
	size_t matches = 0;
	for (size_t bucket = 0; bucket < synthesis.jobs.capacity; ++bucket)
		for (struct pg_index_entry *entry = synthesis.jobs.buckets[bucket]; entry; entry = entry->next) {
			struct pg_synthesis_job *match = (void *)entry;
			const struct pg_source_scope *input_scope;
			const struct pg_syntax *syntax;
			if (pg_synthesis_source_input(&synthesis, match, &input_scope, &syntax) ||
				syntax->kind != PG_SYNTAX_ELIMINATION) continue;
			++matches;
			for (size_t i = 0; i < synthesis.jobs.capacity; ++i)
				for (struct pg_index_entry *e = synthesis.jobs.buckets[i]; e; e = e->next) {
					const struct pg_synthesis_job *candidate = (const void *)e;
					/* Neither a result slot nor an application equation has
					 * an independent Job above the actual Match. */
					assert(candidate->input_count != 2 || candidate->inputs[0] != match);
				}
		}
	assert(matches == 1);
	const char *nested[] = {
		"main:=(\\f:(tag:Nat)->(edge:Positive Nat.zero)->Nat=>Nat.zero)"
		" &(\\tag:Nat=>\\edge:Positive Nat.zero=>edge @step n=>Missing);",
		"main:=(\\f:(edge:Positive Nat.zero)->Nat=>Nat.zero)"
		" &(&(\\edge:Positive Nat.zero=>Nat.zero));",
		"main:=(\\f:(edge:Positive Nat.zero)->Nat=>Nat.zero)"
		" &(&(&(\\edge:Positive Nat.zero=>edge @step n=>Missing)));",
		"main:=(\\f:(tag:Nat)->(edge:Positive Nat.zero)->Positive tag=>Nat.zero)"
		" &(\\tag:Nat=>\\edge:Positive Nat.zero=>edge @step n=>Missing);"
	};
	for (size_t i = 0; i < sizeof(nested) / sizeof(*nested); ++i) {
		struct pg_synthesis_job *call = request(&synthesis, scope, nested[i]);
		complete(&synthesis, call, PG_SYNTHESIS_DONE);
		const struct pg_syntax *syntax;
		assert(!pg_synthesis_source_input(&synthesis, call, &input_scope, &syntax));
		struct pg_synthesis_job *operand = pg_synthesis_request(&synthesis, input_scope, syntax->right);
		for (size_t bucket = 0; bucket < synthesis.jobs.capacity; ++bucket)
			for (struct pg_index_entry *e = synthesis.jobs.buckets[bucket]; e; e = e->next) {
				const struct pg_synthesis_job *candidate = (const void *)e;
				assert(candidate->input_count != 2 || candidate->inputs[0] != operand);
			}
	}
	/* :: awaits synthesis; it must not assign the missing result classifier. */
	struct pg_synthesis_job *asserted = request(&synthesis, scope,
		"main:=&(&(\\edge:Positive Nat.zero=>edge @step n=>Missing))"
		" :: (edge:Positive Nat.zero)->Nat;");
	for (unsigned i = 0; synthesis.ready; ++i) {
		assert(i < 10000);
		pg_synthesis_advance(&synthesis, 1);
	}
	assert(pg_synthesis_status(asserted) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(asserted));
	complete(&synthesis, request(&synthesis, scope,
		"main:=(\\f:(edge:Positive Nat.zero)->Nat=>Nat.zero)"
		" &(&(\\edge:Positive (Nat.succ Nat.zero)=>Nat.zero));"), PG_SYNTHESIS_REJECTED);
	const char *invalid[] = {"main:=&Nat.zero;", "main:=&(&Nat.zero);",
		"main:=&(&(\\edge:Positive Nat.zero=>Missing));"};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i)
		complete(&synthesis, request(&synthesis, scope, invalid[i]), PG_SYNTHESIS_REJECTED);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
	pg_typing_destroy(typing);
	pg_graph_destroy(&graph);
	return equation_steps;
}

static void domain_preparation_outputs(struct pg_typing *typing)
{
	struct pg_whnf_work work;
	struct pg_synthesis synthesis;
	assert(!pg_whnf_work_init(&work, typing->graph));
	assert(!pg_synthesis_init(&synthesis, typing, &work, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *scope = pg_synthesis_root(&synthesis);
	while (synthesis.ready) pg_synthesis_advance(&synthesis, 1);
	const char *sources[] = {"f:=\\x:@ => x;", "f:=\\x:((\\T:@ => T) (@{unit:*;})) => x;", "f:=\\x:(@->@) => x;"};
	for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
		const struct pg_syntax *syntax = expression_syntax(typing->graph, sources[i]);
		struct pg_synthesis_job *binding = pg_synthesis_binding(&synthesis, scope, syntax);
		struct pg_synthesis_job *annotation = pg_synthesis_request(&synthesis, scope, syntax->left);
		struct pg_synthesis_job *domain = NULL;
		for (size_t bucket = 0; bucket < synthesis.jobs.capacity; ++bucket)
			for (struct pg_index_entry *entry = synthesis.jobs.buckets[bucket]; entry; entry = entry->next) {
				struct pg_synthesis_job *candidate = (void *)entry;
				if (candidate->input_count == 2 && candidate->inputs[0] == scope && candidate->inputs[1] == annotation) {
					assert(!domain);
					domain = candidate;
				}
			}
		assert(binding && domain && pg_synthesis_work_role(domain)->output);
		while (domain->status == PG_SYNTHESIS_PENDING) {
			assert(synthesis.steps < 10000);
			pg_synthesis_advance(&synthesis, 1);
		}
		struct pg_synthesis_input output = forwarded_output(domain);
		assert(output.pending && !domain->result && pg_synthesis_status(domain) == PG_SYNTHESIS_PENDING);
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance_pending(&synthesis, pg_synthesis_pending(domain), 0);
		assert(synthesis.steps == steps && !pg_synthesis_result(domain));
		const struct pg_evidence *context = complete(&synthesis, binding, PG_SYNTHESIS_DONE);
		assert(context && pg_synthesis_result(domain) == pg_synthesis_input_result(output) && !domain->result);
		assert(pg_synthesis_binding(&synthesis, scope, syntax) == binding);
	}
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&work);
}

static void graph_owner_outputs(void)
{
	struct pg_graph graph;
	struct pg_typing typing, foreign;
	struct pg_whnf_work reduction;
	struct pg_synthesis synthesis, other;
	assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
	assert(!pg_typing_init(&foreign, &graph) && !pg_whnf_work_init(&reduction, &graph));
	assert(!pg_synthesis_init(&synthesis, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	assert(!pg_synthesis_init(&other, &typing, &reduction, PG_DEFINITION_EXPLICIT_THUNK));
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	const struct pg_evidence *bool_type = complete(&synthesis,
		request(&synthesis, root, "B:=@{f:*;t:*;};"), PG_SYNTHESIS_DONE);
	const struct pg_source_scope *scope = pg_synthesis_name(&synthesis, root,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="B", .length=1}, checked_input(bool_type));
	assert(scope);
	const struct pg_evidence *function = complete(&synthesis,
		request(&synthesis, scope, "id:=\\b:B=>b @f=>B.f @t=>B.t;"), PG_SYNTHESIS_DONE);
	size_t jobs = synthesis.jobs.count, terms = graph.terms.count, proofs = typing.proofs.count;
	struct pg_synthesis_job *owner = pg_synthesis_function_graph(&synthesis, function, NULL);
	assert(owner && synthesis.jobs.count == jobs + 1);
	assert(pg_synthesis_function_graph(&synthesis, function, NULL) == owner);
	assert(graph.terms.count == terms && typing.proofs.count == proofs);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(steps == synthesis.steps && !owner->result && !pg_synthesis_result(owner));
	assert(!forwarded_output(owner).checked);
	const struct pg_evidence *formation = complete(&synthesis, owner, PG_SYNTHESIS_DONE);
	assert(formation && !owner->result);
	const struct pg_evidence *declaration;
	const struct pg_source_scope *exports;
	const struct pg_synthesis_graph_names *names;
	assert(pg_synthesis_graph_source(owner, &declaration, &exports, &names) == 1 && declaration);
	const struct pg_data_schema *schema = pg_evidence_inductive_schema(declaration);
	assert(schema && pg_data_constructor_count(schema) == 2);
	const struct pg_evidence *receipts[2];
	for (size_t i = 0; i < 2; ++i) {
		const struct pg_object *constructor = pg_data_constructor(pg_data_schema_layout(schema), i);
		receipts[i] = pg_data_schema_result(schema, constructor);
		assert(pg_evidence_owned_by(receipts[i], &typing));
		assert(pg_evidence_judgement(receipts[i]) == PG_JUDGEMENT_SUBSTITUTION);
	}
	assert(forwarded_output(owner).checked == formation);
	assert(!forwarded_output(owner).pending);
	assert(pg_pending_result(pg_synthesis_pending(owner)) == formation);
	jobs = synthesis.jobs.count; terms = graph.terms.count; proofs = typing.proofs.count;
	steps = synthesis.steps;
	assert(pg_synthesis_function_graph(&synthesis, function, NULL) == owner);
	assert(pg_synthesis_result(owner) == formation && steps == synthesis.steps);
	assert(jobs == synthesis.jobs.count && terms == graph.terms.count && proofs == typing.proofs.count);
	/* A copied scheduler result is not the authority. Consumers borrow the
	 * checked formation, including an ordinary projection rule. */
	struct pg_synthesis_input inputs[] = {checked_input(pg_prove_empty_context(&typing)), pending_input(owner)};
	struct pg_synthesis_job *consumer = pg_synthesis_plain_rule_inputs(&synthesis, PG_CONTEXT_PROJECTION, NULL, 2, inputs);
	assert(complete(&synthesis, consumer, PG_SYNTHESIS_DONE));
	assert(!owner->result && pg_synthesis_result(owner) == formation);
	const struct pg_evidence *wrong = pg_prove_universe(&foreign, pg_prove_empty_context(&foreign), 0);
	assert(!pg_synthesis_function_graph(&synthesis, wrong, NULL));
	assert(!pg_synthesis_function_graph(&synthesis, function, pg_synthesis_request(&other,
		pg_synthesis_root(&other), &(struct pg_syntax){.kind=PG_SYNTAX_ATOM, .token={.kind='@'}})));
	scope = pg_synthesis_name(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="id", .length=2}, checked_input(function));
	struct pg_synthesis_job *reference = request(&synthesis, scope, "r:=@id;");
	assert(reference && !pg_synthesis_result(reference));
	steps = synthesis.steps;
	pg_synthesis_advance_pending(&synthesis, pg_synthesis_pending(reference), 0);
	assert(steps == synthesis.steps && !pg_synthesis_result(reference));
	while (reference->status == PG_SYNTHESIS_PENDING) {
		assert(synthesis.steps - steps < 10000 && !forwarded_output(reference).pending);
		pg_synthesis_advance(&synthesis, 1);
	}
	borrowed_result(reference, pg_synthesis_result(reference));
	assert(reference->status == PG_SYNTHESIS_DONE && pg_synthesis_result(reference));
	for (size_t i = 0; i < 2; ++i)
		assert(pg_data_schema_result(schema, pg_data_constructor(pg_data_schema_layout(schema), i)) == receipts[i]);
	const struct pg_object *parameter = pg_binder(&graph), *associated = pg_binder(&graph);
	const struct pg_evidence *empty = pg_synthesis_scope_context(root);
	const struct pg_evidence *extension = pg_prove_context_extension(&typing, empty, parameter,
		pg_prove_universe(&typing, empty, 0));
	scope = pg_synthesis_scope_bind(&synthesis, root,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="f", .length=1}, parameter,
		checked_input(extension), NULL, NULL, PG_SOURCE_UNASSOCIATED);
	complete(&synthesis, request(&synthesis, scope, "r:=@f;"), PG_SYNTHESIS_REJECTED);
	extension = pg_prove_context_extension(&typing, extension, associated,
		pg_prove_universe(&typing, extension, 0));
	scope = pg_synthesis_scope_bind(&synthesis, scope,
		(struct pg_token){.kind=PG_TOKEN_IDENT, .text="fg", .length=2}, associated,
		checked_input(extension), parameter, NULL, PG_SOURCE_GRAPH);
	struct pg_synthesis_job *leaf = request(&synthesis, scope, "r:=@f;");
	const struct pg_evidence *variable = complete(&synthesis, leaf, PG_SYNTHESIS_DONE);
	assert(leaf->result == variable && pg_evidence_rule(variable) == PG_VARIABLE);
	assert(pg_evidence_subject(variable)->core == pg_reference(&graph, associated));
	assert(!forwarded_output(leaf).checked && !forwarded_output(leaf).pending);
	struct pg_synthesis_job *missing = request(&synthesis, scope, "r:=@missing;");
	complete(&synthesis, missing, PG_SYNTHESIS_UNSUPPORTED);
	assert(!missing->result && !forwarded_output(missing).pending);
	pg_synthesis_destroy(&other);
	pg_synthesis_destroy(&synthesis);
	assert(pg_evidence_owned_by(formation, &typing));
	pg_whnf_work_destroy(&reduction);
	pg_typing_destroy(&foreign); pg_typing_destroy(&typing); pg_graph_destroy(&graph);
}

static void named_case_scope_borrowing(void)
{
	const char *source = "Nat:=@{zero:*;succ:*->*;};NatList:=@{nil:*;cons:Nat->*->*;};"
		"length:=\\xs:NatList=>xs @nil=>Nat.zero @cons head tail=>{tailLength:=*tail;Nat.succ tailLength;};"
		"length_graph:=\\xs:NatList=>xs @(self=>@length self (length self))"
		" @nil=>(@length).nil @cons head tail=>(@length).cons head tail (length tail) *tail;"
		"one:=NatList.cons Nat.zero NatList.nil;two:=NatList.cons Nat.zero one;"
		"consume:=\\input:NatList=>\\output:Nat=>\\graph:@length input output=>output;"
		"select:=\\input:NatList=>\\output:Nat=>\\graph:@length input output=>graph"
		" @nil=>Nat.zero @cons {tail;tailLength:=recursive;}=>Nat.succ (consume tail recursive @recursive);"
		"main:=select two (length two) (length_graph two);expected:=Nat.succ (Nat.succ Nat.zero);";
	uint64_t steps = 0;
	const uint64_t chunks[] = {1, 7, 64};
	for (size_t i = 0; i < sizeof(chunks) / sizeof(*chunks); ++i) {
		struct pg_graph graph;
		struct pg_typing typing;
		struct pg_whnf_work normalization;
		struct pg_synthesis synthesis;
		assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
		assert(!pg_whnf_work_init(&normalization, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &normalization, PG_DEFINITION_IMPLICIT_THUNK));
		struct pg_synthesis_job *root = program(&synthesis, pg_synthesis_root(&synthesis), source);
		pg_synthesis_advance(&synthesis, 0);
		assert(!synthesis.steps && !pg_synthesis_result(root));
		while (synthesis.ready) {
			assert(synthesis.steps < 100000);
			pg_synthesis_advance(&synthesis, chunks[i]);
		}
		assert(pg_synthesis_status(root) == PG_SYNTHESIS_DONE);
		if (!steps) steps = synthesis.steps;
		assert(synthesis.steps == steps);
		const struct pg_evidence *context = pg_prove_empty_context(&typing);
		const struct pg_evidence *main = pg_synthesis_result(pg_synthesis_definition(root,
			(struct pg_token){.text="main", .length=4}));
		const struct pg_evidence *expected = pg_synthesis_result(pg_synthesis_definition(root,
			(struct pg_token){.text="expected", .length=8}));
		/* The selected recursive proof must keep the association to its value,
		 * and positional branch names must retain their original lexical owner. */
		same_judgement(complete(&synthesis, pg_synthesis_reduction_request(&synthesis,
			checked_input(context), checked_input(main), PG_REDUCTION_NF, 1), PG_SYNTHESIS_DONE),
			complete(&synthesis, pg_synthesis_reduction_request(&synthesis,
			checked_input(context), checked_input(expected), PG_REDUCTION_NF, 1), PG_SYNTHESIS_DONE));
		pg_synthesis_destroy(&synthesis);
		assert(pg_evidence_owned_by(main, &typing) && pg_evidence_subject(main));
		pg_whnf_work_destroy(&normalization);
		pg_typing_destroy(&typing);
		pg_graph_destroy(&graph);
	}
}

static void motive_frontier_lifetime(void)
{
	/* Cancel across preparation/scan boundaries; completed receipts outlive
	 * both the traversal scratch and the synthesis owner. */
	const uint64_t cuts[] = {0, 128, 256, 384, 512, 640};
	const char *source = "Nat:=@{zero:*;succ:*->*;};"
		"go:=\\n:Nat=>n @zero=>Nat.zero @succ k=>{prior:=*k;Nat.succ prior;};"
		"main:=go (Nat.succ Nat.zero);expected:=Nat.succ Nat.zero;";
	uint64_t finished = 0;
	for (size_t i = 0; i < 2 * sizeof(cuts) / sizeof(*cuts); ++i) {
		struct pg_graph graph;
		struct pg_typing typing;
		struct pg_whnf_work normalization;
		struct pg_synthesis synthesis;
		assert(!pg_graph_init(&graph) && !pg_typing_init(&typing, &graph));
		assert(!pg_whnf_work_init(&normalization, &graph));
		assert(!pg_synthesis_init(&synthesis, &typing, &normalization, PG_DEFINITION_IMPLICIT_THUNK));
		struct pg_synthesis_job *root = program(&synthesis, pg_synthesis_root(&synthesis), source);
		pg_synthesis_advance(&synthesis, cuts[i / 2]);
		uint64_t steps = synthesis.steps;
		pg_synthesis_advance(&synthesis, 0);
		assert(synthesis.steps == steps);
		const struct pg_evidence *receipt = NULL;
		if (i % 2) {
			while (synthesis.ready) {
				assert(synthesis.steps < 20000);
				pg_synthesis_advance(&synthesis, i == 1 ? 1 : 7);
			}
			assert(root->status == PG_SYNTHESIS_DONE);
			if (!finished) finished = synthesis.steps;
			assert(synthesis.steps == finished);
			receipt = pg_synthesis_result(pg_synthesis_definition(root,
				(struct pg_token){.text="main", .length=4}));
			assert(receipt && pg_evidence_owned_by(receipt, &typing));
			const struct pg_evidence *expected = pg_synthesis_result(pg_synthesis_definition(root,
				(struct pg_token){.text="expected", .length=8}));
			const struct pg_evidence *context = pg_prove_empty_context(&typing);
			same_judgement(complete(&synthesis, pg_synthesis_reduction_request(&synthesis,
				checked_input(context), checked_input(receipt), PG_REDUCTION_NF, 1), PG_SYNTHESIS_DONE),
				complete(&synthesis, pg_synthesis_reduction_request(&synthesis,
				checked_input(context), checked_input(expected), PG_REDUCTION_NF, 1), PG_SYNTHESIS_DONE));
		}
		pg_synthesis_destroy(&synthesis);
		if (receipt) assert(pg_evidence_owned_by(receipt, &typing) && pg_evidence_subject(receipt));
		pg_whnf_work_destroy(&normalization);
		pg_typing_destroy(&typing);
		pg_graph_destroy(&graph);
	}
}

static void effect_join_frontier(struct pg_typing *typing)
{
	struct pg_whnf_work normalization;
	assert(!pg_whnf_work_init(&normalization, typing->graph));
	struct pg_effect_inference effects;
	assert(!pg_effect_inference_init(&effects, typing->graph));
	static const struct pg_object labels[2] = {{.kind = PG_SEMANTIC_OBJECT}, {.kind = PG_SEMANTIC_OBJECT}};
	const struct pg_effect_row *empty = pg_effect_row(typing->graph, 0, NULL);
	const struct pg_effect_row *rows[2];
	for (size_t i = 0; i < 2; ++i) rows[i] = pg_effect_row(typing->graph, 1,
		(const struct pg_object *[]){&labels[i]});
	struct pg_effect_equation *source = pg_effect_equation(&effects, rows[0]);
	const struct pg_term *root = pg_effect_join_term(typing->graph,
		pg_reference(typing->graph, pg_effect_equation_parameter(&effects, source)),
		pg_effect_reference(typing->graph, rows[1]));
	for (size_t i = 0; i < 512; ++i) root = pg_effect_join_term(typing->graph, root, root);
	size_t terms = typing->graph->terms.count, proofs = typing->proofs.count;
	struct pg_synthesis solvers[2];
	struct pg_effect_equation *targets[2];
	for (size_t i = 0; i < 2; ++i) {
		assert(!pg_synthesis_init(&solvers[i], typing, &normalization, PG_DEFINITION_IMPLICIT_THUNK));
		targets[i] = pg_effect_equation(&effects, empty);
		struct pg_synthesis_job *job = pg_synthesis_row_contribution(&solvers[i], &effects, targets[i], rows[0], root);
		assert(job && solvers[i].jobs.count == 1 && !solvers[i].steps);
		pg_synthesis_advance(&solvers[i], 0);
		assert(effects.dependencies.count == 2 * i && !solvers[i].steps);
		pg_synthesis_advance(&solvers[i], 512);
		assert(pg_synthesis_status(job) == PG_SYNTHESIS_PENDING && solvers[i].jobs.count == 1);
		assert(pg_synthesis_row_contribution(&solvers[i], &effects, targets[i], rows[0], root) == job);
		while (pg_synthesis_status(job) == PG_SYNTHESIS_PENDING) {
			assert(solvers[i].steps < 1600);
			pg_synthesis_advance(&solvers[i], i ? 1600 : 1);
		}
		assert(pg_synthesis_status(job) == PG_SYNTHESIS_DONE && !pg_synthesis_result(job));
		assert(solvers[i].jobs.count == 1 && !solvers[i].free_waiters);
		assert(typing->graph->terms.count == terms && typing->proofs.count == proofs);
		assert(!pg_effect_inference_result(&effects, targets[i]));
		/* The next solver starts from the same still-open definition, not a
		 * copied inference queue or accepted result. */
		if (!i) assert(effects.dependencies.count == 2);
	}
	assert(solvers[0].steps == solvers[1].steps && solvers[0].steps == 1541);
	assert(effects.dependencies.count == 4);
	struct pg_synthesis interrupted;
	assert(!pg_synthesis_init(&interrupted, typing, &normalization, PG_DEFINITION_IMPLICIT_THUNK));
	struct pg_synthesis_job *pending = pg_synthesis_row_contribution(&interrupted, &effects, targets[0], empty, root);
	pg_synthesis_advance(&interrupted, 100);
	assert(pg_synthesis_status(pending) == PG_SYNTHESIS_PENDING && interrupted.jobs.count == 1);
	pg_effect_inference_seal(&effects);
	pg_synthesis_advance(&interrupted, 1);
	assert(pg_synthesis_status(pending) == PG_SYNTHESIS_REJECTED);
	while (!pg_effect_inference_advance(&effects, 1)) {}
	for (size_t i = 0; i < 2; ++i) {
		assert(pg_effect_inference_result(&effects, targets[i]) == rows[1]);
		pg_synthesis_destroy(&solvers[i]);
	}
	pg_synthesis_destroy(&interrupted);
	pg_effect_inference_destroy(&effects);
	pg_whnf_work_destroy(&normalization);
}

int main(void)
{
	struct pg_graph graph;
	struct pg_typing typing;
	struct pg_whnf_work beta;
	struct pg_synthesis synthesis;
	assert(pg_graph_init(&graph) == 0);
	assert(pg_typing_init(&typing, &graph) == 0);
	effect_join_frontier(&typing);
	named_case_scope_borrowing();
	motive_frontier_lifetime();
	owner_work_storage(&typing);
	graph_owner_outputs();
	pending_index_transport();
	pending_index_inputs(&typing);
	accepted_structures(&typing);
	transparent_structural_inputs(&typing);
	borrowed_subject_shapes(&typing);
	direct_body_inputs(&typing);
	direct_name_inputs(&typing);
	source_body_kinds(&typing);
	source_preparation_subscription(&typing);
	sequence_structure_choice(&typing);
	graded_application(&typing);
	family_reification(&typing);
	effect_equations(&typing);
	pending_effect_contexts(&typing);
	pending_pi_scan(&typing);
	accepted_context_structure(&typing);
	application_substitution_sharing(&typing);
	effect_expectations(&typing);
	synthesis_cancellation();
	derivation_owner_cancellation();
	identity_owner_cancellation();
	composition_sharing();
	lift_sharing();
	synthesis_lifetime(&typing);
	scope_inputs(&typing);
	pending_context_contracts(&typing);
	effect_owner_inputs(&typing);
	annotation_inputs(&typing);
	accepted_inputs(&typing);
	pending_names(&typing);
	reference_export_owners(&typing);
	source_imports(&typing);
	source_telescopes(&typing);
	block_allocations(&typing);
	source_schemas(&typing);
	source_declarations(&typing);
	definition_selections(&typing);
	retained_module_inputs(&typing);
	definition_owner_inputs(&typing);
	lexical_owner_storage(&typing);
	source_oracle_owners(&typing);
	literal_rule_inputs(&typing);
	fair_work(&typing);
	dependency_failures(&typing);
	endpoint_jobs(&typing);
	substitution_jobs(&typing);
	direct_checked_inputs(&typing);
	reindex_frontier_sharing();
	identity_classifier_queries();
	direct_classifier_inputs(&typing);
	classifier_query_lifetime();
	direct_inductive_inputs(&typing);
	direct_rule_inputs(&typing);
	direct_export_inputs(&typing);
	direct_context_consumers(&typing);
	direct_application_inputs(&typing);
	square_template_jobs(&typing);
	dependent_cube_substitution(&typing);
	dependent_application_jobs(&typing);
	constant_telescope_results(&typing);
	recursive_field_aliases(&typing);
	uint64_t equation_steps = match_result_inputs(1);
	assert(match_result_inputs(7) == equation_steps);
	assert(match_result_inputs(64) == equation_steps);
	puts("Match result inputs: concurrent applications, nested propagation, zero and split fuel, independent post-check passed");
	identity_instance_jobs(&typing);
	cube_application_jobs(&typing, 1);
	cube_application_jobs(&typing, 2);
	open_eliminator_conversion(&typing);
	resolved_conversion_requests(&typing);
	resolved_normalization_requests(&typing);
	resolved_inductive_requests(&typing);
	borrowed_outputs(&typing);
	derivation_preparation_outputs(&typing);
	domain_preparation_outputs(&typing);
	resolved_family_requests(&typing);
	shared_conversion_jobs(&typing);
	conversion_owner_cancellation();
	library_levels(&typing);
	named_identity(&typing);
	named_transport(&typing);
	data_cases(&typing);
	substitution_prefix_rebase(&typing);
	source_actions(&typing);
	family_transport(&typing);
	selected_instances(&typing);
	function_eta(&typing);
	assert(pg_whnf_work_init(&beta, &graph) == 0);
	assert(pg_synthesis_init(&synthesis, &typing, &beta, PG_DEFINITION_IMPLICIT_THUNK) == 0);
	const struct pg_source_scope *root = pg_synthesis_root(&synthesis);
	struct pg_synthesis_job *polymorphic = request(&synthesis, root, "id := \\A : @ => \\x : A => x;");
	pg_synthesis_advance(&synthesis, 0);
	assert(pg_synthesis_status(polymorphic) == PG_SYNTHESIS_PENDING);
	const struct pg_evidence *identity = complete(&synthesis, polymorphic, PG_SYNTHESIS_DONE);
	assert(pg_evidence_judgement(identity) == PG_JUDGEMENT_COMPUTATION);
	const struct pg_term *domain, *codomain;
	const struct pg_object *binder;
	assert(pg_pi_view(pg_evidence_classifier(identity), &domain, &binder, &codomain));
	assert(domain == pg_universe(&graph, 0));
	assert(pg_pi_view(codomain, &domain, &binder, &codomain));
	assert(total_return_type_view(codomain, &codomain) && codomain == domain);
	const struct pg_evidence *empty = pg_prove_empty_context(&typing);
	const struct pg_evidence *universe = pg_prove_universe(&typing, empty, 0);
	const struct pg_object *a = pg_binder(&graph), *x = pg_binder(&graph);
	const struct pg_evidence *a_context = pg_prove_context_extension(&typing, empty, a, universe);
	struct pg_token a_name = {.kind = PG_TOKEN_IDENT, .length = 1, .text = "A"};
	struct pg_token x_name = {.kind = PG_TOKEN_IDENT, .length = 1, .text = "x"};
	const struct pg_source_scope *a_scope = pg_synthesis_bind(&synthesis, root, a_name, a, checked_input(a_context));
	const struct pg_evidence *a_type = pg_prove_variable(&typing, a_context, a);
	const struct pg_evidence *typed_application = pg_prove_application(&typing,
		pg_prove_projection(&typing, a_context, identity), a_type);
	const struct pg_evidence *typed_reduct = normalize(&synthesis, a_context, typed_application);
	assert(typed_reduct && pg_evidence_subject(typed_reduct)->core->kind == PG_LAMBDA);
	assert(pg_evidence_subject(typed_application)->core->kind == PG_APPLICATION);
	assert(pg_alpha_equal(pg_evidence_classifier(typed_application), pg_evidence_classifier(typed_reduct)) == 1);
	size_t reduction_terms = graph.terms.count, reduction_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) assert(normalize(&synthesis, a_context, typed_application) == typed_reduct);
	assert(graph.terms.count == reduction_terms && typing.proofs.count == reduction_proofs);
	const struct pg_evidence *x_context = pg_prove_context_extension(&typing, a_context, x, a_type);
	const struct pg_evidence *x_value = pg_prove_variable(&typing, x_context, x);
	const struct pg_evidence *second_application = pg_prove_application(&typing,
		pg_prove_projection(&typing, x_context, typed_reduct), x_value);
	const struct pg_evidence *second_reduct = normalize(&synthesis, x_context, second_application);
	const struct pg_evidence *return_x = pg_prove_return_contract(&typing, PG_TOTALITY_TOTAL, x_value);
	assert(second_reduct && pg_evidence_subject(second_reduct)->core == pg_evidence_subject(return_x)->core);
	assert(pg_evidence_classifier(second_reduct) == pg_evidence_classifier(return_x));
	const struct pg_evidence *images[] = {pg_prove_variable(&typing, x_context, a), x_value};
	const struct pg_evidence *sigma = pg_prove_substitution(&typing, x_context, x_context, 2, images);
	const struct pg_evidence *twice_reindexed = pg_prove_reindex(&typing, sigma,
		pg_prove_projection(&typing, x_context, typed_reduct));
	const struct pg_evidence *third_application = pg_prove_application(&typing, twice_reindexed, x_value);
	const struct pg_evidence *third_reduct = normalize(&synthesis, x_context, third_application);
	assert(third_reduct && pg_evidence_subject(third_reduct)->core == pg_evidence_subject(return_x)->core);
	const struct pg_evidence *reindexed_application = pg_prove_reindex(&typing, sigma, second_application);
	const struct pg_evidence *reindexed_reduct = normalize(&synthesis, x_context, reindexed_application);
	assert(reindexed_reduct && pg_evidence_subject(reindexed_reduct)->core == pg_evidence_subject(return_x)->core);
	const struct pg_evidence *projected_application = pg_prove_projection(&typing, x_context, typed_application);
	const struct pg_evidence *projected_reduct = normalize(&synthesis, x_context, projected_application);
	assert(projected_reduct && pg_alpha_equal(pg_evidence_subject(projected_reduct)->core,
		pg_evidence_subject(typed_reduct)->core) == 1);
	reduction_terms = graph.terms.count;
	reduction_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(normalize(&synthesis, x_context, second_application) == second_reduct);
		assert(normalize(&synthesis, x_context, third_application) == third_reduct);
		assert(normalize(&synthesis, x_context, reindexed_application) == reindexed_reduct);
		assert(normalize(&synthesis, x_context, projected_application) == projected_reduct);
	}
	assert(graph.terms.count == reduction_terms && typing.proofs.count == reduction_proofs);
	const struct pg_source_scope *scope = pg_synthesis_bind(&synthesis, a_scope, x_name, x, checked_input(x_context));
	application_allocations(&synthesis, scope, pg_prove_projection(&typing, x_context, typed_reduct), return_x);
	/* Negative Identity discovery is also shared, not restarted per call. */
	const struct pg_evidence *ordinary_domains[] = {
		pg_context_declared_input(&typing, a_context), pg_context_declared_input(&typing, x_context)};
	for (size_t i = 0; i < 2; ++i) {
		size_t jobs = synthesis.jobs.count;
		struct pg_pending *discovered = pg_synthesis_identity_formation(&synthesis,
			checked_input(ordinary_domains[i]));
		assert(pg_synthesis_pending_status(discovered) == PG_SYNTHESIS_UNSUPPORTED);
		assert(!pg_pending_result(discovered) && synthesis.jobs.count == jobs);
	}
	const struct pg_object *ih = pg_binder(&graph);
	const struct pg_evidence *ih_type = pg_prove_thunk_type(&typing,
		pg_prove_classifier(&typing, x_context, return_x));
	const struct pg_evidence *ih_context = pg_prove_context_extension(&typing, x_context, ih, ih_type);
	struct pg_synthesis_job *field_context = pg_synthesis_plain_rule_inputs(&synthesis,
		PG_CONTEXT_EXTEND, x, 2, (struct pg_synthesis_input[]){checked_input(a_context), checked_input(ordinary_domains[1])});
	const struct pg_source_scope *pending_field = pg_synthesis_bind(&synthesis,
		a_scope, x_name, x, pending_input(field_context));
	assert(pending_field && ih_context);
	const struct pg_source_scope *ih_scope = pg_synthesis_bind_hypothesis(&synthesis,
		pending_field, x, ih, checked_input(ih_context));
	assert(ih_scope && ih_scope == pg_synthesis_bind_hypothesis(&synthesis,
		pending_field, x, ih, checked_input(ih_context)));
	const struct pg_source_scope *bad_ih_scope = pg_synthesis_bind_hypothesis(&synthesis,
		pending_field, pg_binder(&graph), ih, checked_input(ih_context));
	assert(bad_ih_scope && bad_ih_scope != ih_scope);
	struct pg_synthesis_job *ih_job = request(&synthesis, ih_scope, "r:=*x;");
	const struct pg_evidence *ih_result = complete(&synthesis, ih_job, PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(ih_result)->core == pg_evidence_subject(
		pg_prove_force(&typing, pg_prove_variable(&typing, ih_context, ih)))->core);
	complete(&synthesis, request(&synthesis, bad_ih_scope, "r:=*x;"), PG_SYNTHESIS_REJECTED);
	assert(!pg_synthesis_bind_hypothesis(&synthesis, pending_field, NULL, ih,
		checked_input(ih_context)));
	identity_contents(&typing, &beta, x_context, second_application, x_value, sigma);
	normalization_jobs(&typing, x_context, second_application, x_value);
	const struct pg_evidence *deep_body = return_x;
	for (size_t i = 0; i < 120; ++i)
		deep_body = pg_prove_return(&typing, pg_prove_thunk(&typing, deep_body));
	const struct pg_evidence *deep_pi = pg_prove_pi(&typing, x_context,
		pg_prove_classifier(&typing, x_context, deep_body));
	const struct pg_evidence *deep_function = pg_prove_projection(&typing, x_context,
		pg_prove_lambda(&typing, deep_pi, deep_body));
	const struct pg_evidence *deep_application = pg_prove_application(&typing, deep_function, x_value);
	struct pg_synthesis_job *deep_step = pg_synthesis_normalize(&synthesis, x_context, deep_application);
	assert(deep_step && !pg_synthesis_result(deep_step));
	pg_synthesis_advance(&synthesis, 1);
	assert(pg_whnf_status(pg_whnf_request(&beta, &pg_pure_policy,
		pg_evidence_subject(deep_application)->core)) == PG_EVAL_PENDING);
	pg_synthesis_advance(&synthesis, 32);
	assert(pg_synthesis_status(deep_step) == PG_SYNTHESIS_PENDING);
	assert(!pg_synthesis_result(deep_step));
	for (size_t i = 0; pg_synthesis_status(deep_step) == PG_SYNTHESIS_PENDING; ++i) {
		assert(i < 1000);
		pg_synthesis_advance(&synthesis, 11);
	}
	const struct pg_evidence *deep_result = pg_synthesis_result(deep_step);
	assert(deep_result && pg_evidence_subject(deep_result)->core == pg_evidence_subject(deep_body)->core);
	assert(deep_result == normalize(&synthesis, x_context, deep_application));
	assert(pg_synthesis_normalize(&synthesis, x_context, deep_application) == deep_step);
	const struct pg_evidence *delayed_type = pg_prove_thunk_type(&typing,
		pg_prove_return_type(&typing, pg_prove_variable(&typing, x_context, a)));
	const struct pg_object *m = pg_binder(&graph);
	const struct pg_evidence *m_context = pg_prove_context_extension(&typing, x_context, m, delayed_type);
	const struct pg_evidence *m_value = pg_prove_variable(&typing, m_context, m);
	assert(!pg_prove_thunk_computation(&typing, m_value));
	complete(&synthesis, pg_synthesis_unthunk(&synthesis, m_context, m_value), PG_SYNTHESIS_UNSUPPORTED);
	const struct pg_evidence *neutral_force = pg_prove_force(&typing, m_value);
	assert(!pg_prove_return_value(&typing, neutral_force));
	complete(&synthesis, pg_synthesis_return(&synthesis, m_context, neutral_force), PG_SYNTHESIS_UNSUPPORTED);
	/* A Universe result does not make a computation itself a type/value. */
	const struct pg_evidence *universe_type = pg_prove_universe(&typing, x_context, 0);
	const struct pg_evidence *universe_computation_type = pg_prove_return_type(&typing, universe_type);
	const struct pg_evidence *universe_thunk_type = pg_prove_thunk_type(&typing, universe_computation_type);
	const struct pg_object *family_result = pg_binder(&graph);
	const struct pg_evidence *family_context = pg_prove_context_extension(&typing, x_context, family_result, universe_thunk_type);
	const struct pg_evidence *open_type_computation = pg_prove_force(&typing, pg_prove_variable(&typing, family_context, family_result));
	assert(open_type_computation);
	assert(!pg_prove_value_type(&typing, open_type_computation));
	assert(!pg_prove_type_value(&typing, open_type_computation));
	assert(!pg_prove_return_value(&typing, open_type_computation));
	const struct pg_evidence *type_code = pg_prove_variable(&typing, x_context, a);
	const struct pg_evidence *returned_type = pg_prove_return(&typing, type_code);
	assert(returned_type && !pg_prove_value_type(&typing, returned_type));
	assert(pg_prove_value_type(&typing, pg_prove_return_value(&typing, returned_type)));
	const struct pg_evidence *delayed_x = pg_prove_thunk(&typing,
		pg_prove_effect_subsumption(&typing, return_x, pg_prove_thunk_content(&typing, delayed_type)));
	const struct pg_evidence *m_images[] = {pg_prove_variable(&typing, x_context, a), x_value, delayed_x};
	const struct pg_evidence *m_substitution = pg_prove_substitution(&typing, m_context, x_context, 3, m_images);
	const struct pg_evidence *substituted_m = pg_prove_reindex(&typing, m_substitution, m_value);
	same_judgement(substituted_m, delayed_x);
	assert(pg_evidence_rule(substituted_m) == PG_REINDEX);
	assert(pg_evidence_premise(substituted_m, 1) == m_value);
	const struct pg_evidence *substituted_code = complete(&synthesis,
		pg_synthesis_unthunk(&synthesis, x_context, substituted_m), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(substituted_code)->core == pg_evidence_subject(return_x)->core);
	const struct pg_evidence *substituted_force = pg_prove_reindex(&typing, m_substitution, pg_prove_force(&typing, m_value));
	const struct pg_evidence *distributed_force = pg_prove_force(&typing, substituted_m);
	same_judgement(substituted_force, distributed_force);
	const struct pg_evidence *distributed_application = pg_prove_application(&typing,
		pg_prove_reindex(&typing, sigma, pg_evidence_for_subject(&typing,
			pg_evidence_subject(second_application)->operands[0], NULL)),
		pg_prove_reindex(&typing, sigma, x_value));
	same_judgement(reindexed_application, distributed_application);
	const struct pg_evidence *m_fold = pg_prove_fold(&typing, pg_prove_force(&typing, m_value),
		pg_prove_projection(&typing, m_context, typed_reduct));
	const struct pg_evidence *substituted_fold = pg_prove_reindex(&typing, m_substitution, m_fold);
	const struct pg_evidence *distributed_fold = pg_prove_fold(&typing, substituted_force,
		pg_prove_reindex(&typing, m_substitution, pg_evidence_premise(m_fold, 1)));
	same_judgement(substituted_fold, distributed_fold);
	struct pg_synthesis_job *substituted_return = pg_synthesis_return(&synthesis, x_context, substituted_force);
	const struct pg_evidence *substituted_result = complete(&synthesis, substituted_return, PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(substituted_result)->core == pg_reference(&graph, x));
	assert(pg_evidence_classifier(substituted_result) == pg_reference(&graph, a));
	assert(pg_evidence_rule(substituted_force) == PG_REINDEX);
	const struct pg_evidence *extended_m = pg_prove_context_extension(&typing, m_context,
		pg_binder(&graph), pg_prove_variable(&typing, m_context, a));
	const struct pg_evidence *extended_images[] = {m_images[0], m_images[1], m_images[2], x_value};
	const struct pg_evidence *extended_substitution = pg_prove_substitution(&typing,
		extended_m, x_context, 4, extended_images);
	const struct pg_evidence *weakened_force = pg_prove_projection(&typing, extended_m,
		pg_prove_force(&typing, m_value));
	const struct pg_evidence *substituted_weakening = pg_prove_reindex(&typing, extended_substitution, weakened_force);
	same_judgement(substituted_weakening, substituted_force);
	assert(pg_evidence_premise(substituted_weakening, 1) == weakened_force);
	const struct pg_evidence *weakening_result = complete(&synthesis,
		pg_synthesis_return(&synthesis, x_context, substituted_weakening), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(weakening_result)->core == pg_reference(&graph, x));
	assert(pg_evidence_classifier(weakening_result) == pg_reference(&graph, a));
	size_t weakening_proofs = typing.proofs.count, weakening_terms = graph.terms.count;
	for (size_t i = 0; i < 20; ++i)
		assert(pg_prove_reindex(&typing, extended_substitution, weakened_force) == substituted_weakening);
	assert(typing.proofs.count == weakening_proofs && graph.terms.count == weakening_terms);
	const struct pg_evidence *nested_result = complete(&synthesis,
		pg_synthesis_return(&synthesis, x_context, substituted_fold), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(nested_result)->core == pg_reference(&graph, x));
	assert(pg_evidence_classifier(nested_result) == pg_reference(&graph, a));
	struct pg_synthesis_job *substituted_force_step = pg_synthesis_normalize(&synthesis, x_context, substituted_force);
	const struct pg_evidence *force_step_result = complete(&synthesis, substituted_force_step, PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(force_step_result)->core == pg_evidence_subject(return_x)->core);
	assert(pg_evidence_rule(substituted_force) == PG_REINDEX);
	uint64_t image_steps = synthesis.steps;
	assert(pg_synthesis_return(&synthesis, x_context, substituted_force) == substituted_return);
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == image_steps);
	const struct pg_evidence *a_images[] = {a_type};
	const struct pg_evidence *a_substitution = pg_prove_substitution(&typing, a_context, a_context, 1, a_images);
	const struct pg_evidence *reindexed_polymorphic = pg_prove_reindex(&typing, a_substitution, typed_application);
	struct pg_synthesis_job *polymorphic_step = pg_synthesis_normalize(&synthesis, a_context, reindexed_polymorphic);
	const struct pg_evidence *polymorphic_result = complete(&synthesis, polymorphic_step, PG_SYNTHESIS_DONE);
	assert(pg_alpha_equal(pg_evidence_classifier(polymorphic_result), pg_evidence_classifier(reindexed_polymorphic)) == 1);
	assert(pg_alpha_equal(pg_evidence_subject(polymorphic_result)->core, pg_evidence_subject(typed_reduct)->core) == 1);
	image_steps = synthesis.steps;
	assert(pg_synthesis_normalize(&synthesis, a_context, reindexed_polymorphic) == polymorphic_step);
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == image_steps);
	struct pg_synthesis_job *callee_step = pg_synthesis_normalize(&synthesis, x_context, projected_application);
	const struct pg_evidence *outer_application = pg_prove_application(&typing, projected_application, x_value);
	struct pg_synthesis_job *outer_step = pg_synthesis_normalize(&synthesis, x_context, outer_application);
	assert(callee_step && outer_step);
	pg_synthesis_advance(&synthesis, 1);
	assert(!pg_synthesis_result(outer_step));
	assert(pg_synthesis_status(callee_step) == PG_SYNTHESIS_DONE);
	const struct pg_evidence *other_application = pg_prove_application(&typing, projected_application,
		pg_prove_reindex(&typing, sigma, x_value));
	struct pg_synthesis_job *other_step = pg_synthesis_normalize(&synthesis, x_context, other_application);
	assert(other_application == outer_application);
	assert(other_step && other_step == outer_step);
	pg_synthesis_advance(&synthesis, 1);
	assert(!pg_synthesis_result(other_step));
	const struct pg_evidence *outer_reduct = complete(&synthesis, outer_step, PG_SYNTHESIS_DONE);
	const struct pg_evidence *other_reduct = complete(&synthesis, other_step, PG_SYNTHESIS_DONE);
	assert(other_reduct == outer_reduct);
	assert(pg_evidence_normalization(other_reduct) == pg_evidence_normalization(outer_reduct));
	same_judgement(other_reduct, outer_reduct);
	assert(outer_reduct == normalize(&synthesis, x_context, outer_application));
	complete(&synthesis, callee_step, PG_SYNTHESIS_DONE);
	uint64_t shared_steps = synthesis.steps;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_synthesis_normalize(&synthesis, x_context, projected_application) == callee_step);
		assert(pg_synthesis_normalize(&synthesis, x_context, outer_application) == outer_step);
		pg_synthesis_advance(&synthesis, 100);
	}
	assert(synthesis.steps == shared_steps);
	assert(!pg_synthesis_normalize(&synthesis, a_context, outer_application));
	size_t evaluation_jobs = synthesis.jobs.count;
	struct pg_synthesis_job *shared_return = pg_synthesis_return(&synthesis, x_context, second_application);
	assert(shared_return && pg_synthesis_status(shared_return) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_work_role(shared_return)->size == 2 * sizeof(void *) && !pg_synthesis_body_input(shared_return).checked
		&& !pg_synthesis_body_input(shared_return).pending);
	assert(synthesis.jobs.count == evaluation_jobs + 1);
	assert(pg_synthesis_return(&synthesis, x_context, second_application) == shared_return);
	uint64_t evaluation_steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 0);
	assert(synthesis.steps == evaluation_steps && !pg_synthesis_result(shared_return));
	pg_synthesis_advance(&synthesis, 1);
	assert(pg_synthesis_status(shared_return) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_return(&synthesis, x_context, second_application) == shared_return);
	const struct pg_evidence *shared_value = complete(&synthesis, shared_return, PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(shared_value)->core == pg_reference(&graph, x));
	assert(pg_evidence_classifier(shared_value) == pg_reference(&graph, a));
	evaluation_steps = synthesis.steps;
	reduction_terms = graph.terms.count;
	reduction_proofs = typing.proofs.count;
	for (size_t i = 0; i < 100; ++i) {
		assert(pg_synthesis_return(&synthesis, x_context, second_application) == shared_return);
		pg_synthesis_advance(&synthesis, 100);
	}
	assert(synthesis.steps == evaluation_steps);
	assert(graph.terms.count == reduction_terms && typing.proofs.count == reduction_proofs);
	assert(!pg_synthesis_return(&synthesis, a_context, second_application));
	assert(!pg_synthesis_return(&synthesis, x_context, x_value));
	assert(!pg_synthesis_return(&synthesis, NULL, second_application));
	struct pg_synthesis_job *other_return = pg_synthesis_return(&synthesis, x_context, reindexed_application);
	assert(other_return && other_return != shared_return);
	assert(pg_evidence_subject(complete(&synthesis, other_return, PG_SYNTHESIS_DONE))->core == pg_reference(&graph, x));
	const struct pg_evidence *extra_context = pg_prove_context_extension(&typing, x_context,
		pg_binder(&graph), pg_prove_variable(&typing, x_context, a));
	const struct pg_evidence *projected_input = pg_prove_projection(&typing, extra_context, second_application);
	assert(pg_evidence_subject(projected_input)->core == pg_evidence_subject(second_application)->core);
	struct pg_synthesis_job *projected_return = pg_synthesis_return(&synthesis, extra_context, projected_input);
	assert(projected_return && projected_return != shared_return);
	assert(pg_evidence_context(complete(&synthesis, projected_return, PG_SYNTHESIS_DONE)) == pg_evidence_context(extra_context));
	struct pg_typing foreign_typing;
	assert(pg_typing_init(&foreign_typing, &graph) == 0);
	const struct pg_evidence *foreign_context = pg_prove_empty_context(&foreign_typing);
	const struct pg_evidence *foreign_value = pg_prove_type_value(&foreign_typing,
		pg_prove_universe(&foreign_typing, foreign_context, 0));
	assert(!pg_synthesis_return(&synthesis, foreign_context,
		pg_prove_return(&foreign_typing, foreign_value)));
	pg_typing_destroy(&foreign_typing);
	struct pg_parser shared_parser;
	struct pg_definition shared_definition;
	const char *shared_source = "main := \\y : ((\\T : @ => T) A) => y;";
	pg_parser_init(&shared_parser, &graph, shared_source, strlen(shared_source));
	assert(pg_parser_next(&shared_parser, &shared_definition) == 1);
	struct pg_syntax *shared_copy = pg_alloc(&graph, sizeof(*shared_copy));
	assert(shared_copy);
	*shared_copy = *shared_definition.expression;
	struct pg_synthesis_job *first_consumer = pg_synthesis_request(&synthesis, scope, shared_definition.expression);
	struct pg_synthesis_job *second_consumer = pg_synthesis_request(&synthesis, scope, shared_copy);
	assert(first_consumer != second_consumer);
	complete(&synthesis, first_consumer, PG_SYNTHESIS_DONE);
	complete(&synthesis, second_consumer, PG_SYNTHESIS_DONE);
	const struct pg_evidence *shared_input = pg_synthesis_result(pg_synthesis_request(&synthesis, scope,
		shared_definition.expression->left));
	evaluation_jobs = synthesis.jobs.count;
	struct pg_synthesis_job *type_producer = pg_synthesis_return(&synthesis, x_context, shared_input);
	assert(type_producer && pg_synthesis_status(type_producer) == PG_SYNTHESIS_DONE);
	assert(synthesis.jobs.count == evaluation_jobs);
	const struct pg_evidence *computed_domain = complete(&synthesis, request(&synthesis, scope,
		"main := \\y : ((\\T : @ => T) A) => y;"), PG_SYNTHESIS_DONE);
	assert(pg_pi_view(pg_evidence_classifier(computed_domain), &domain, &binder, &codomain));
	assert(domain == pg_reference(&graph, a));
	const struct pg_evidence *computed_codomain = complete(&synthesis, request(&synthesis, scope,
		"main := A -> ((\\T : @ => T) A);"), PG_SYNTHESIS_DONE);
	assert(pg_pi_view(pg_evidence_subject(computed_codomain)->core, &domain, &binder, &codomain));
	assert(total_return_type_view(codomain, &codomain) && codomain == pg_reference(&graph, a));
	const char *checked_types[] = {
		"main := \\y : (((\\T : @ => T) A) :: @) => y;",
		"main := \\y : ((\\T : @ => (T :: @)) A) => y;",
		"main := \\y : ((\\T : @ => ((\\S : @ => S) T) :: @) A) => y;"
	};
	for (size_t i = 0; i < sizeof(checked_types) / sizeof(*checked_types); ++i) {
		const struct pg_evidence *checked_type = complete(&synthesis,
			request(&synthesis, scope, checked_types[i]), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_classifier(checked_type), pg_evidence_classifier(computed_domain)) == 1);
	}
	const struct pg_evidence *computed_expect = complete(&synthesis, request(&synthesis, scope,
		"main := x :: ((\\T : @ => T) ((\\S : @ => S) A));"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(computed_expect)->core == pg_reference(&graph, x));
	assert(pg_evidence_classifier(computed_expect) == pg_reference(&graph, a));
	const struct pg_evidence *computed_function_domain = complete(&synthesis, request(&synthesis, scope,
		"main := \\y : ((\\T : @ => \\S : @ => S) A A) => y;"), PG_SYNTHESIS_DONE);
	assert(pg_pi_view(pg_evidence_classifier(computed_function_domain), &domain, &binder, &codomain));
	assert(domain == pg_reference(&graph, a));
	complete(&synthesis, request(&synthesis, scope,
		"main := \\y : ((\\z : A => z) x) => y;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *original_quote = pg_prove_thunk(&typing, computed_domain);
	const struct pg_evidence *original_return = pg_prove_return(&typing, original_quote);
	const struct pg_evidence *target_quote_type = pg_prove_thunk_type(&typing,
		pg_prove_classifier(&typing, x_context, computed_function_domain));
	const struct pg_evidence *target_return_type = pg_prove_return_type(&typing, target_quote_type);
	assert(pg_evidence_classifier(original_quote) != pg_evidence_subject(target_quote_type)->core);
	struct pg_conversion return_conversion;
	assert(pg_conversion_init(&return_conversion, &beta, pg_evidence_classifier(original_return),
		pg_evidence_subject(target_return_type)->core) == 0);
	while (pg_conversion_advance(&return_conversion, 1) == PG_CONVERSION_PENDING) {}
	assert(pg_conversion_status(&return_conversion) == PG_CONVERSION_EQUAL);
	const struct pg_evidence *converted_return = pg_prove_conversion(&typing, original_return,
		target_return_type, pg_conversion_certificate(&return_conversion));
	pg_conversion_destroy(&return_conversion);
	assert(converted_return);
	struct pg_synthesis_job *converted_value_job = pg_synthesis_return(&synthesis, x_context, converted_return);
	const struct pg_evidence *converted_value = complete(&synthesis, converted_value_job, PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(converted_value) == PG_RETURN_VALUE);
	assert(pg_evidence_classifier(converted_value) == pg_evidence_subject(target_quote_type)->core);
	assert(pg_alpha_equal(pg_evidence_subject(converted_value)->core, pg_evidence_subject(original_quote)->core) == 1);
	assert(pg_evidence_classifier(original_quote) != pg_evidence_classifier(converted_value));
	assert(!pg_evidence_subject(converted_value)->operand_count);
	assert(pg_evidence_subject(converted_value)->origin == pg_evidence_subject(original_quote));
	assert(pg_evidence_subject(original_quote)->operands[0] == pg_evidence_subject(computed_domain));
	assert(pg_evidence_subject(converted_value)->type == pg_evidence_subject(target_quote_type));
	assert(pg_evidence_premise(converted_value, 0) == converted_return);
	/* This boundary's origin is the child, not the inverted computation. */
	assert(pg_evidence_retained_premise_count(converted_value) == 1);
	assert(pg_evidence_conversion(converted_return));
	struct pg_synthesis_job *unthunk_job = pg_synthesis_unthunk(&synthesis, x_context, converted_value);
	assert(unthunk_job && pg_synthesis_status(unthunk_job) == PG_SYNTHESIS_PENDING);
	assert(pg_synthesis_work_role(unthunk_job)->size == pg_synthesis_work_role(shared_return)->size && pg_synthesis_work_role(unthunk_job) != pg_synthesis_work_role(shared_return));
	const struct pg_evidence *unthunked = complete(&synthesis, unthunk_job, PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(unthunked) == PG_THUNK_COMPUTATION);
	assert(pg_alpha_equal(pg_evidence_subject(unthunked)->core, pg_evidence_subject(computed_domain)->core) == 1);
	assert(pg_thunk_type_view(pg_evidence_classifier(converted_value), &codomain));
	assert(pg_evidence_classifier(unthunked) == codomain);
	assert(pg_evidence_premise(unthunked, 0) == converted_value);
	const struct pg_evidence *force_converted = pg_prove_force(&typing, converted_value);
	const struct pg_evidence *force_result = complete(&synthesis,
		pg_synthesis_normalize(&synthesis, x_context, force_converted), PG_SYNTHESIS_DONE);
	same_judgement(force_result, unthunked);
	assert(pg_evidence_premise(force_result, 0) == force_converted);
	const struct pg_evidence *converted_application = pg_prove_application(&typing, unthunked, x_value);
	const struct pg_evidence *converted_application_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, x_context, converted_application), PG_SYNTHESIS_DONE);
	assert(pg_evidence_subject(converted_application_value)->core == pg_reference(&graph, x));
	assert(pg_evidence_classifier(converted_application_value) == pg_reference(&graph, a));
	assert(pg_evidence_classifier(force_result) == pg_evidence_classifier(force_converted));
	assert(!pg_synthesis_unthunk(&synthesis, x_context, force_converted));
	assert(!pg_synthesis_unthunk(&synthesis, a_context, converted_value));
	const struct pg_evidence *projected_conversion = pg_prove_projection(&typing, extra_context, converted_return);
	const struct pg_evidence *projected_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, extra_context, projected_conversion), PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(projected_value) == pg_evidence_context(extra_context));
	assert(pg_evidence_classifier(projected_value) == pg_evidence_classifier(converted_value));
	const struct pg_evidence *projected_code = complete(&synthesis,
		pg_synthesis_unthunk(&synthesis, extra_context, projected_value), PG_SYNTHESIS_DONE);
	assert(pg_evidence_context(projected_code) == pg_evidence_context(extra_context));
	assert(pg_evidence_classifier(projected_code) == pg_evidence_classifier(unthunked));
	const struct pg_evidence *reindexed_conversion = pg_prove_reindex(&typing, sigma, converted_return);
	const struct pg_evidence *reindexed_value = complete(&synthesis,
		pg_synthesis_return(&synthesis, x_context, reindexed_conversion), PG_SYNTHESIS_DONE);
	assert(pg_return_type_view(pg_evidence_classifier(reindexed_conversion), &codomain));
	assert(pg_alpha_equal(pg_evidence_classifier(reindexed_value), codomain) == 1);
	const struct pg_evidence *reindexed_code = complete(&synthesis,
		pg_synthesis_unthunk(&synthesis, x_context, reindexed_value), PG_SYNTHESIS_DONE);
	assert(pg_thunk_type_view(pg_evidence_classifier(reindexed_value), &codomain));
	assert(pg_alpha_equal(pg_evidence_classifier(reindexed_code), codomain) == 1);
	uint64_t conversion_steps = synthesis.steps;
	assert(pg_synthesis_return(&synthesis, x_context, converted_return) == converted_value_job);
	assert(pg_synthesis_unthunk(&synthesis, x_context, converted_value) == unthunk_job);
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == conversion_steps);
	struct pg_synthesis_job *batched_type = request(&synthesis, scope,
		"main := \\y : ((\\T : @ => \\S : @ => S) A A) => y;");
	pg_synthesis_advance(&synthesis, 0);
	assert(pg_synthesis_status(batched_type) == PG_SYNTHESIS_PENDING);
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(batched_type) == PG_SYNTHESIS_DONE);
	assert(pg_alpha_equal(pg_evidence_subject(pg_synthesis_result(batched_type))->core,
		pg_evidence_subject(computed_function_domain)->core) == 1);
	assert(pg_alpha_equal(pg_evidence_classifier(pg_synthesis_result(batched_type)),
		pg_evidence_classifier(computed_function_domain)) == 1);
	complete(&synthesis, request(&synthesis, scope,
		"main := missing :: ((\\T : @ => T) A);"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\f : @ -> @ => \\y : f A => y;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *application = complete(&synthesis,
		request(&synthesis, scope, "main := (\\y : A => y) x;"), PG_SYNTHESIS_DONE);
	struct pg_eval machine;
	pg_computation_eval_init(&machine, &graph, pg_evidence_subject(application)->core);
	assert(pg_eval_advance(&machine, 100) == PG_EVAL_WHNF);
	const struct pg_term *expected = pg_application(&graph, pg_reference(&graph, &pg_return_operation), pg_reference(&graph, x));
	assert(pg_eval_readback(&machine, &graph) == expected);
	pg_eval_destroy(&machine);
	const struct pg_evidence *typed_steps[] = {second_application, third_application, reindexed_application,
		outer_application, distributed_application, distributed_force, distributed_fold};
	for (size_t i = 0; i < sizeof(typed_steps) / sizeof(*typed_steps); ++i) {
		pg_computation_eval_init(&machine, &graph, pg_evidence_subject(typed_steps[i])->core);
		assert(pg_eval_advance(&machine, 100) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&machine, &graph) == pg_evidence_subject(return_x)->core);
		pg_eval_destroy(&machine);
	}
	const struct pg_evidence *sequenced_higher = complete(&synthesis, request(&synthesis, scope,
		"main := (\\f : A -> A => f x) { &(\\y : A => y); };"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(sequenced_higher) == PG_FOLD_ELIM);
	const struct pg_evidence *sequence_body = pg_evidence_for_subject(&typing,
		pg_evidence_subject(pg_evidence_premise(sequenced_higher, 1))->operands[0], NULL);
	assert(pg_evidence_rule(sequence_body) == PG_APP_ELIM);
	assert(pg_evidence_rule(pg_evidence_for_subject(&typing,
		pg_evidence_subject(sequence_body)->operands[1], NULL)) == PG_TYPE_CONVERSION);
	pg_computation_eval_init(&machine, &graph, pg_evidence_subject(sequenced_higher)->core);
	assert(pg_eval_advance(&machine, 300) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, &graph) == expected);
	pg_eval_destroy(&machine);
	complete(&synthesis, request(&synthesis, scope,
		"main := (\\f : A -> A => f x) { &(\\y : A => A); };"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *checked = complete(&synthesis,
		request(&synthesis, scope, "main := (\\y : A => y) :: A -> A;"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(checked) == PG_TYPE_CONVERSION);
	struct pg_parser annotation_parser;
	struct pg_definition annotation_definition;
	const char annotation_source[] = "main := x :: A;";
	pg_parser_init(&annotation_parser, &graph, annotation_source, strlen(annotation_source));
	assert(pg_parser_next(&annotation_parser, &annotation_definition) == 1);
	const struct pg_syntax *annotation = annotation_definition.expression;
	struct pg_synthesis_job *annotation_term = pg_synthesis_request(&synthesis, scope, annotation->left);
	struct pg_synthesis_job *annotation_type = pg_synthesis_request(&synthesis, scope, annotation->right);
	struct pg_synthesis_job *direct_annotation = pg_synthesis_source_expect(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_term)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_type)});
	assert(direct_annotation && !pg_synthesis_result(direct_annotation));
	assert(!pg_synthesis_source_expect(&synthesis, NULL, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_term)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_type)}));
	assert(!pg_synthesis_source_expect(&synthesis, scope, (struct pg_synthesis_input){}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_type)}));
	assert(!pg_synthesis_source_expect(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_term)}, (struct pg_synthesis_input){}));
	const struct pg_evidence *annotation_result = complete(&synthesis,
		pg_synthesis_request(&synthesis, scope, annotation), PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(direct_annotation) == annotation_result);
	assert(!direct_annotation->result && forwarded_output(direct_annotation).pending);
	assert(pg_synthesis_input_result(forwarded_output(direct_annotation)) == annotation_result);
	size_t annotation_jobs = synthesis.jobs.count;
	assert(pg_synthesis_source_expect(&synthesis, scope, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_term)}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(annotation_type)}) == direct_annotation);
	assert(synthesis.jobs.count == annotation_jobs);
	complete(&synthesis, request(&synthesis, scope, "main := (\\y : A => missing) :: A -> A;"), PG_SYNTHESIS_REJECTED);
	struct pg_synthesis_job *rejected_annotation = request(&synthesis, scope, "main := x :: @;");
	complete(&synthesis, rejected_annotation, PG_SYNTHESIS_REJECTED);
	assert(!rejected_annotation->result && !pg_synthesis_result(rejected_annotation));
	complete(&synthesis, request(&synthesis, scope, "main := &(\\y : A => y);"), PG_SYNTHESIS_DONE);
	complete(&synthesis, request(&synthesis, scope, "main := (&(\\y : A => y)) x;"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *higher = complete(&synthesis,
		request(&synthesis, scope, "main := (\\f : A -> A => f x) &(\\y : A => y);"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(higher) == PG_APP_ELIM);
	const struct pg_evidence *converted_argument = pg_evidence_for_subject(&typing,
		pg_evidence_subject(higher)->operands[1], NULL);
	assert(pg_evidence_rule(converted_argument) == PG_TYPE_CONVERSION);
	const struct pg_conversion_certificate *conversion = pg_evidence_conversion(converted_argument);
	assert(conversion && pg_conversion_left(conversion) != pg_conversion_right(conversion));
	pg_computation_eval_init(&machine, &graph, pg_evidence_subject(higher)->core);
	assert(pg_eval_advance(&machine, 200) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, &graph) == expected);
	pg_eval_destroy(&machine);
	complete(&synthesis,
		request(&synthesis, scope, "main := (\\f : A -> A => f x) &(\\y : A => A);"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *sequenced = complete(&synthesis,
		request(&synthesis, scope, "main := (\\y : A => y) ((\\y : A => y) x);"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(sequenced) == PG_FOLD_ELIM);
	pg_computation_eval_init(&machine, &graph, pg_evidence_subject(sequenced)->core);
	assert(pg_eval_advance(&machine, 200) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, &graph) == expected);
	pg_eval_destroy(&machine);
	complete(&synthesis, request(&synthesis, scope,
		"main := \\z : A => (\\y : A => y) ((\\y : A => y) z);"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *curried = complete(&synthesis, request(&synthesis, scope,
		"main := ((\\u : A => \\v : A => v) ((\\y : A => y) x)) x;"), PG_SYNTHESIS_DONE);
	pg_computation_eval_init(&machine, &graph, pg_evidence_subject(curried)->core);
	assert(pg_eval_advance(&machine, 300) == PG_EVAL_WHNF);
	assert(pg_eval_readback(&machine, &graph) == expected);
	pg_eval_destroy(&machine);
	const struct pg_evidence *typed_programs[] = {application, higher, sequenced_higher, sequenced, curried};
	for (size_t i = 0; i < sizeof(typed_programs) / sizeof(*typed_programs); ++i) {
		const struct pg_evidence *value = complete(&synthesis,
			pg_synthesis_return(&synthesis, x_context, typed_programs[i]), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(value)->core == pg_reference(&graph, x));
		assert(pg_evidence_classifier(value) == pg_reference(&graph, a));
	}
	complete(&synthesis, request(&synthesis, root, "Nat := @{zero:*; succ:*->*;};"), PG_SYNTHESIS_DONE);
	const char *blocks[] = {
		"main := { alias := x; alias; };",
		"main := { first := (\\y : A => y) x; second := (\\y : A => y) first; second; };",
		"main := { selected := x; dead := missing; }.selected;",
		"main := { x := x; x; };",
		"main := { x; (\\y : A => y) x; };",
		"main := { result : A := (\\y : A => y) x; result; };",
		"main := { outer := { inner := x; inner; }; outer; };",
		"main := { f := &(\\y : A => y); f x; };",
		"main := { f := \\y : A => y; f x; };",
		"main := { f := (\\y : A => \\z : A => y) x; f x; };",
		"main := (\\f : A -> A => f x) (\\y : A => y);",
		"main := { &(\\y : A => y); } x;",
		"main := (&{ &(\\y : A => y); }) x;",
		"main := { &(\\y : A => y); } { x; };",
		"main := { &(\\f : A -> A => f x); } { &(\\y : A => y); };"
	};
	for (size_t i = 0; i < sizeof(blocks) / sizeof(*blocks); ++i) {
		const struct pg_evidence *block = complete(&synthesis, request(&synthesis, scope, blocks[i]), PG_SYNTHESIS_DONE);
		pg_computation_eval_init(&machine, &graph, pg_evidence_subject(block)->core);
		assert(pg_eval_advance(&machine, 500) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&machine, &graph) == expected);
		pg_eval_destroy(&machine);
		const struct pg_evidence *value = complete(&synthesis,
			pg_synthesis_return(&synthesis, x_context, block), PG_SYNTHESIS_DONE);
		assert(pg_evidence_subject(value)->core == pg_reference(&graph, x));
		assert(pg_evidence_classifier(value) == pg_reference(&graph, a));
	}
	const struct pg_evidence *discarded_values = complete(&synthesis, request(&synthesis, scope,
		"main := { x; x; x; };"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(discarded_values) == PG_RETURN_INTRO);
	assert(pg_evidence_subject(discarded_values)->core == expected);
	const struct pg_evidence *discarded_computation = complete(&synthesis, request(&synthesis, scope,
		"main := { (\\y : A => y) x; x; };"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(discarded_computation) == PG_FOLD_ELIM);
	complete(&synthesis, request(&synthesis, scope,
		"main := { missing; x; };"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope, "main := { temp := x; }.missing;"), PG_SYNTHESIS_REJECTED);
	const struct pg_evidence *ordered = complete(&synthesis, request(&synthesis, scope,
		"main := { &(\\y : A => y); } { x; };"), PG_SYNTHESIS_DONE);
	assert(pg_evidence_rule(ordered) == PG_FOLD_ELIM);
	assert(pg_evidence_rule(pg_evidence_premise(ordered, 0)) == PG_RETURN_INTRO);
	const struct pg_evidence *argument_fold = pg_evidence_for_subject(&typing,
		pg_evidence_subject(pg_evidence_premise(ordered, 1))->operands[0], NULL);
	assert(pg_evidence_rule(argument_fold) == PG_FOLD_ELIM);
	assert(pg_evidence_rule(pg_evidence_premise(argument_fold, 0)) == PG_CONTEXT_PROJECTION);
	const struct pg_evidence *ordered_app = pg_evidence_for_subject(&typing,
		pg_evidence_subject(pg_evidence_premise(argument_fold, 1))->operands[0], NULL);
	assert(pg_evidence_rule(ordered_app) == PG_APP_ELIM);
	const struct pg_evidence *callee_projection = pg_evidence_for_subject(&typing,
		pg_evidence_subject(ordered_app)->operands[0], NULL);
	assert(pg_evidence_rule(callee_projection) == PG_CONTEXT_PROJECTION);
	assert(pg_evidence_rule(pg_evidence_premise(callee_projection, 1)) == PG_FORCE_ELIM);
	complete(&synthesis, request(&synthesis, scope, "main := { x; } x;"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope,
		"main := { &(\\y : A => y); } { A; };"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope, "main := { temp := x; temp := x; temp; };"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope, "main := { temp : @ := x; temp; };"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, request(&synthesis, scope, "main := { !x; };"), PG_SYNTHESIS_UNSUPPORTED);
	complete(&synthesis, request(&synthesis, scope, "main := &{ x; };"), PG_SYNTHESIS_DONE);
	const struct pg_evidence *dependent_block = complete(&synthesis, request(&synthesis, scope,
		"main := { B := A; \\y : B => y; };"), PG_SYNTHESIS_DONE);
	assert(pg_pi_view(pg_evidence_classifier(dependent_block), &domain, &binder, &codomain));
	assert(domain == pg_reference(&graph, a));
	assert(total_return_type_view(codomain, &codomain) && codomain == domain);
	const char *dependent_computations[] = {
		"main := { B := (\\T : @ => T) A; \\y : B => y; };",
		"main := { B := (\\T : @ => T) A; C := (\\T : @ => T) B; \\y : C => y; };",
		"main := (\\B : @ => \\y : B => y) ((\\T : @ => T) A);"
	};
	for (size_t i = 0; i < sizeof(dependent_computations) / sizeof(*dependent_computations); ++i) {
		const struct pg_evidence *result = complete(&synthesis,
			request(&synthesis, scope, dependent_computations[i]), PG_SYNTHESIS_DONE);
		assert(pg_alpha_equal(pg_evidence_classifier(result), pg_evidence_classifier(dependent_block)) == 1);
		pg_computation_eval_init(&machine, &graph, pg_evidence_subject(result)->core);
		assert(pg_eval_advance(&machine, 1000) == PG_EVAL_WHNF);
		const struct pg_term *function_result = pg_eval_readback(&machine, &graph);
		pg_eval_destroy(&machine);
		assert(function_result && function_result->kind == PG_LAMBDA);
		pg_computation_eval_init(&machine, &graph, pg_application(&graph, function_result, pg_reference(&graph, x)));
		assert(pg_eval_advance(&machine, 1000) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&machine, &graph) == expected);
		pg_eval_destroy(&machine);
	}
	/* A checked family application produces a type, not a Fold input. */
	complete(&synthesis, request(&synthesis, scope,
		"main := \\f : A -> @ => { B := f x; \\y : B => y; };"), PG_SYNTHESIS_DONE);
	const char *modules[] = {
		"{{ main := id x; id := \\y:A=>y; }}.main",
		"{{ main :: A -> A; main := id; id := \\y:A=>y; }}.main",
		"{{ id := \\y:Alias=>y; Alias:=A; main:=id x; }}.main",
		"{{ main:=alias x; alias:=id; id:=\\y:A=>y; }}.main",
		"{{ main:=id result; result:=id x; id:=\\y:A=>y; }}.main",
		"{{ main:=id alias; alias:=result; result:=id x; id:=\\y:A=>y; }}.main",
		"{{ main:={v:=result; id v;}; result:=id x; id:=\\y:A=>y; }}.main",
		"{{ main:=(\\f:A->A=>f x) &id; id:=\\y:A=>y; }}.main",
		"{{ main:=id (result::A); result:=id x; id:=\\y:A=>y; }}.main"
	};
	for (size_t i = 0; i < sizeof(modules) / sizeof(*modules); ++i) {
		const struct pg_evidence *result = complete(&synthesis, program(&synthesis, scope, modules[i]), PG_SYNTHESIS_DONE);
		assert(result && pg_evidence_judgement(result) == PG_JUDGEMENT_VALUE);
		const struct pg_evidence *run = pg_prove_force(&typing, result);
		if (i == 1) run = pg_prove_application(&typing, run, pg_prove_variable(&typing, x_context, x));
		assert(run);
		pg_computation_eval_init(&machine, &graph, pg_evidence_subject(run)->core);
		assert(pg_eval_advance(&machine, 500) == PG_EVAL_WHNF);
		assert(pg_eval_readback(&machine, &graph) == expected);
		pg_eval_destroy(&machine);
	}
	/* Explicitly quoted returning computations are not silently run to satisfy
	 * an argument type. Definition adaptation is not expected-type coercion. */
	complete(&synthesis, program(&synthesis, scope,
		"{{main:=id delayed; delayed:=&{x;}; id:=\\y:A=>y;}}.main"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, program(&synthesis, scope,
		"{{main:=id &(id x); id:=\\y:A=>y;}}.main"), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, program(&synthesis, scope, "id:=\\y:A=>y; id::A->A;"), PG_SYNTHESIS_DONE);
	struct pg_synthesis_job *library = program(&synthesis, scope, "left:=id; right:=id; id:=\\y:A=>y;");
	struct pg_token left_name = {.text="left", .length=4}, right_name = {.text="right", .length=5};
	size_t before_indexing = synthesis.jobs.count, before_terms = graph.terms.count;
	pg_synthesis_advance(&synthesis, 1);
	assert(synthesis.jobs.count == before_indexing + 1 && graph.terms.count == before_terms);
	assert(!pg_synthesis_definition(library, left_name));
	pg_synthesis_advance(&synthesis, 1);
	assert(synthesis.jobs.count == before_indexing + 2 && graph.terms.count == before_terms);
	assert(pg_synthesis_definition(library, left_name));
	assert(!pg_synthesis_definition(library, right_name));
	assert(pg_synthesis_status(pg_synthesis_definition(library, left_name)) == PG_SYNTHESIS_PENDING);
	assert(!complete(&synthesis, library, PG_SYNTHESIS_DONE));
	struct pg_synthesis_job *left_alias = pg_synthesis_definition(library, left_name);
	struct pg_synthesis_job *right_alias = pg_synthesis_definition(library, right_name);
	assert(left_alias && right_alias && pg_synthesis_status(left_alias) == PG_SYNTHESIS_DONE);
	assert(pg_synthesis_result(left_alias) == pg_synthesis_result(right_alias));
	assert(!pg_synthesis_definition(library, x_name));
	const struct pg_syntax shared_body = {.kind=PG_SYNTAX_ATOM, .token=x_name};
	const struct pg_syntax_item shared_entries[] = {
		{.name=left_name, .expression=&shared_body, .operation=PG_TOKEN_ASSIGN},
		{.name=right_name, .expression=&shared_body, .operation=PG_TOKEN_ASSIGN}
	};
	const struct pg_syntax shared_root = {.kind=PG_SYNTAX_DEFINITIONS, .items=shared_entries, .item_count=2};
	struct pg_synthesis_job *shared = pg_synthesis_request(&synthesis, scope, &shared_root);
	assert(!complete(&synthesis, shared, PG_SYNTHESIS_DONE));
	assert(pg_synthesis_definition(shared, left_name) == pg_synthesis_definition(shared, right_name));
	complete(&synthesis, program(&synthesis, scope, ""), PG_SYNTHESIS_DONE);
	const char *invalid_modules[] = {
		"{{main:=x; main:=A;}}.main", "{{main:=x;}}.missing",
		"{{main:=x; other:=missing;}}.main", "{{main:=x; main::@;}}.main",
		"missing::A;", "{{main::A; main:=missing;}}.main"
	};
	for (size_t i = 0; i < sizeof(invalid_modules) / sizeof(*invalid_modules); ++i)
		complete(&synthesis, program(&synthesis, scope, invalid_modules[i]), PG_SYNTHESIS_REJECTED);
	complete(&synthesis, program(&synthesis, scope, "import Library;"), PG_SYNTHESIS_UNSUPPORTED);
	struct pg_synthesis_job *cycle = program(&synthesis, scope, "{{main:=other; other:=main;}}.main");
	pg_synthesis_advance(&synthesis, 1000);
	assert(pg_synthesis_status(cycle) == PG_SYNTHESIS_PENDING && !pg_synthesis_result(cycle));
	assert(!synthesis.ready);
	const struct pg_synthesis_job *member = pg_synthesis_cycle(cycle);
	assert(member && pg_synthesis_dependency(member));
	const struct pg_synthesis_job *cursor = member;
	unsigned cycle_length = 0;
	do {
		assert(pg_synthesis_status(cursor) == PG_SYNTHESIS_PENDING);
		assert(!pg_synthesis_result(cursor));
		cursor = pg_synthesis_dependency(cursor);
		assert(cursor && ++cycle_length < 20);
	} while (cursor != member);
	uint64_t stopped_steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 1000);
	assert(synthesis.steps == stopped_steps && pg_synthesis_cycle(cycle) == member);
	struct pg_synthesis strict;
	assert(pg_synthesis_init(&strict, &typing, &beta, PG_DEFINITION_EXPLICIT_THUNK) == 0);
	const struct pg_source_scope *strict_root = pg_synthesis_root(&strict);
	const struct pg_source_scope *strict_a = pg_synthesis_bind(&strict, strict_root, a_name, a, checked_input(a_context));
	const struct pg_source_scope *strict_scope = pg_synthesis_bind(&strict, strict_a, x_name, x, checked_input(x_context));
	complete(&strict, program(&strict, strict_scope, "{{main:={x;};}}.main"), PG_SYNTHESIS_REJECTED);
	complete(&strict, program(&strict, strict_scope, "{{main:=&{x;};}}.main"), PG_SYNTHESIS_DONE);
	complete(&strict, program(&strict, strict_scope, "{{main:=x;}}.main"), PG_SYNTHESIS_DONE);
	complete(&strict, request(&strict, strict_scope, "main:={f:=\\y:A=>y; f x;};"), PG_SYNTHESIS_REJECTED);
	complete(&strict, request(&strict, strict_scope, "main:=(\\f:A->A=>f x) (\\y:A=>y);"), PG_SYNTHESIS_UNSUPPORTED);
	pg_synthesis_destroy(&strict);
	uint64_t steps = synthesis.steps;
	pg_synthesis_advance(&synthesis, 100);
	assert(synthesis.steps == steps);
	pg_synthesis_destroy(&synthesis);
	pg_whnf_work_destroy(&beta);
	pg_typing_destroy(&typing);
	pg_graph_destroy(&graph);
	puts("source synthesis: pending jobs, raw nested lambdas, application, quotation and post-synthesis expectation passed");
}
