#include "compute.h"
#include "store.h"
#include "memory.h"

#include <stdlib.h>

int ir_spine(const struct ir_term *term, size_t arity,
	const struct ir_term **head, const struct ir_term **arguments)
{
	size_t count = arity;
	while (term && term->kind == IR_APPLICATION) {
		if (!count) return 0;
		if (arguments) arguments[count - 1] = term->as.application.argument;
		--count;
		term = term->as.application.function;
	}
	if (count || !term) return 0;
	if (head) *head = term;
	return 1;
}

enum edge { BODY, FUNCTION, ARGUMENT };
struct frame {
	const struct ir_term *term;
	const struct ir_term *invalid;
	enum ir_compute_mode mode;
	enum edge edge;
	int phase, demand;
};

/* A neutral strict operand is not a returned runtime value. Strong
 * normalization can retain its enclosing elimination and visit its operands;
 * weak-head execution and explicit owner blocking keep their waiting state. */
static int neutral_demand(struct frame *stack, size_t *count)
{
	for (size_t i = *count; i; --i) {
		/* An alternative waits for success/failure; a neutral primary must
		 * not expose its inactive fallback during strong normalization. */
		if (stack[i - 1].invalid) return 0;
		if (stack[i - 1].mode != IR_NORMAL_FORM || stack[i - 1].phase != 3) continue;
		stack[i - 1].phase = 4; *count = i; return 1;
	}
	return 0;
}

static const struct ir_term *reconstruct(struct ir_graph *graph, const struct frame *stack,
	size_t parents, const struct ir_term *answer)
{
	for (size_t i = parents; answer && i; --i) {
		const struct frame *parent = &stack[i - 1];
		if (parent->edge == BODY) answer = ir_lambda(graph, parent->term->as.lambda.binder, answer);
		else if (parent->edge == FUNCTION) answer = ir_application(graph, answer, parent->term->as.application.argument);
		else answer = ir_application(graph, parent->term->as.application.function, answer);
	}
	return answer;
}

static int owner_reduce(struct ir_graph *graph, const struct ir_rule *rules, size_t count,
	const struct ir_term *term, struct ir_reduction *reduction)
{
	const struct ir_term *head = term;
	while (head->kind == IR_APPLICATION) head = head->as.application.function;
	if (head->kind != IR_REFERENCE || head->as.reference->kind != IR_SEMANTIC) return 0;
	for (size_t i = 0; i < count; ++i) {
		if (rules[i].owner == head->as.reference->owner)
			return rules[i].reduce ? rules[i].reduce(rules[i].state, graph, term, reduction) : -1;
	}
	return 0;
}

int ir_compute_step(struct ir_graph *graph, const struct ir_rule *rules, size_t rule_count,
	const struct ir_term *term, enum ir_compute_mode mode, const struct ir_term **output)
{
	if (!graph || !term || !output || (rule_count && !rules) ||
		(mode != IR_WEAK_HEAD && mode != IR_NORMAL_FORM)) return -1;
	struct ir_memory_scope memory; ir_memory_begin(&memory, SIZE_MAX);
	const struct ir_identity_source *identities = ir_graph_identity_view(graph);
	size_t identity_mark = identities ? identities->mark(identities->state) : 0;
	const struct ir_term *committed = NULL;
	struct frame *stack = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table normal = {0};
	int result = -1;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct frame){.term = term, .mode = mode};
	while (count) {
		struct frame *frame = &stack[count - 1];
		term = frame->term;
		if (frame->phase == 4) {
			frame->phase = 1; frame->edge = FUNCTION;
			struct frame child = {.term = term->as.application.function, .mode = IR_NORMAL_FORM};
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = child; continue;
		}
		if (!frame->phase) {
			struct ir_entry *known = ir_table_find(&normal, term, NULL, frame->mode);
			if (known && known->first) {
				if (frame->demand) {
					if (neutral_demand(stack, &count)) continue;
					result = 2; goto done;
				}
				--count; continue;
			}
			struct ir_reduction reduction = {0};
			int action = ir_beta(graph, term, &reduction.term);
			if (!action) action = owner_reduce(graph, rules, rule_count, term, &reduction);
			if (action == -2) { result = -2; goto done; }
			if (action == -1 && !memory.failed) {
				for (size_t i = count; i; --i) {
					if (!stack[i - 1].invalid) continue;
					committed = reconstruct(graph, stack, i - 1, stack[i - 1].invalid);
					if (committed) result = 1;
					goto done;
				}
			}
			if (action < 0 || action > 3) goto done;
			if (action == 3) { result = 2; goto done; }
			if (action == 1) {
				committed = reconstruct(graph, stack, count - 1, reduction.term);
				if (committed) result = 1;
				goto done;
			}
			if (action == 2) {
				size_t arity = 0;
				const struct ir_term *head = term;
				while (head->kind == IR_APPLICATION) { ++arity; head = head->as.application.function; }
				if (reduction.argument >= arity) goto done;
				frame->invalid = reduction.invalid;
				/* Retain a reconstruction path only; intermediate applications
				 * are not evaluated instead of the explicitly demanded operand. */
				size_t functions = arity - reduction.argument - 1;
				for (;;) {
					stack[count - 1].phase = 3;
					stack[count - 1].edge = functions ? FUNCTION : ARGUMENT;
					const struct ir_term *child = functions ? term->as.application.function : term->as.application.argument;
					if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
					stack[count++] = (struct frame){.term = child, .mode = IR_WEAK_HEAD, .demand = !functions};
					term = child;
					if (!functions) break;
					--functions;
				}
				continue;
			}
			if (term->kind == IR_LAMBDA && frame->mode == IR_NORMAL_FORM) {
				frame->phase = 1; frame->edge = BODY;
				struct frame child = {.term = term->as.lambda.body, .mode = frame->mode};
				if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
				stack[count++] = child; continue;
			}
			if (term->kind == IR_APPLICATION) {
				frame->phase = 1; frame->edge = FUNCTION;
				struct frame child = {.term = term->as.application.function, .mode = frame->mode};
				if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
				stack[count++] = child; continue;
			}
		} else if (frame->phase == 1 && term->kind == IR_APPLICATION && frame->mode == IR_NORMAL_FORM) {
			frame->phase = 2; frame->edge = ARGUMENT;
			struct frame child = {.term = term->as.application.argument, .mode = frame->mode};
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = child; continue;
		}
		if (!ir_table_put(&normal, term, NULL, frame->mode, term)) goto done;
		if (frame->demand) {
			if (neutral_demand(stack, &count)) continue;
			result = 2; goto done;
		}
		--count;
	}
	result = 0;
done:
	free(stack);
	free(normal.entries);
	if (ir_memory_end(&memory)) result = -2;
	if (identities && !identities->finish(identities->state, identity_mark, result == 1) && result != -2) result = -1;
	if (result == 1) *output = committed;
	return result;
}

void ir_compute_init(struct ir_compute *work, struct ir_graph *graph, const struct ir_rule *rules,
	size_t count, const struct ir_term *term, enum ir_compute_mode mode)
{
	*work = (struct ir_compute){.graph = graph, .rules = rules, .rule_count = count,
		.term = term, .mode = mode, .status = IR_COMPUTE_PENDING};
}

enum ir_compute_status ir_compute_advance(struct ir_compute *work, uint64_t budget)
{
	while (budget && work->status == IR_COMPUTE_PENDING) {
		if (work->steps == UINT64_MAX) { work->status = IR_COMPUTE_FAULT; break; }
		if (!ir_graph_collect_boundary(work->graph, work->term)) { work->status = IR_COMPUTE_FAULT; break; }
		const struct ir_term *answer = NULL;
		int status = ir_compute_step(work->graph, work->rules, work->rule_count, work->term, work->mode, &answer);
		if (status == 1) { work->term = answer; ++work->steps; --budget; }
		else work->status = status == 0 ? IR_COMPUTE_DONE : status == 2 ? IR_COMPUTE_BLOCKED : status == -2 ? IR_COMPUTE_FAULT : IR_COMPUTE_ERROR;
	}
	return work->status;
}
