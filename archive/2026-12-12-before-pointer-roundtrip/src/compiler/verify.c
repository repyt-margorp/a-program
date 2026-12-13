#include "verify.h"
#include "memory.h"
#include "store.h"

#include <stdint.h>
#include <stdlib.h>

static const char control_owner, data_owner, context_proof_owner;
struct ir_result_index { struct ir_table table; const struct ir_term *head; size_t epoch; };
struct export_frame { const struct ir_term *term; unsigned next; int safe, owned; };
struct ir_exportability {
	struct ir_table programs, nodes;
	struct export_frame *stack;
	size_t capacity, epoch;
};
struct ir_verification {
	struct ir_verifier *verifier;
	struct ir_compute work;
	struct ir_result_index index;
	const struct ir_term *certificate;
	struct ir_root_scope roots;
};

static const struct ir_term *apply(struct ir_graph *graph, const struct ir_term *head,
	size_t count, const struct ir_term *const *arguments)
{
	for (size_t i = 0; head && i < count; ++i) head = ir_application(graph, head, arguments[i]);
	return head;
}

static const struct ir_term *intrinsic(struct ir_language *language, const char *name, const void *owner)
{
	const struct ir_object *object = ir_object_create(language->graph, IR_SEMANTIC, owner, NULL);
	const struct ir_term *term = object ? ir_reference(language->graph, object) : NULL;
	return term && ir_language_register(language, name, term) ? term : NULL;
}

static const struct ir_proof_rule *find_rule(const struct ir_verifier *verifier, const struct ir_term *certificate)
{
	const struct ir_term *head = certificate;
	while (head && head->kind == IR_APPLICATION) head = head->as.application.function;
	for (size_t i = 0; i < verifier->rule_count; ++i)
		if (head == verifier->rules[i].operation) return &verifier->rules[i];
	return NULL;
}

static const struct ir_term *define(struct ir_verifier *verifier, const struct ir_term *operation,
	enum ir_proof_kind kind, size_t arity, size_t premise_count, void *state,
	int (*conclude)(void *, struct ir_verifier *, const struct ir_term *const *, const struct ir_sequent *, struct ir_conclusion *))
{
	if (verifier->active || !operation || operation->kind != IR_REFERENCE || !ir_language_name(verifier->language, operation->as.reference) ||
		find_rule(verifier, operation) || !conclude || premise_count > arity ||
		arity > SIZE_MAX/sizeof(const struct ir_term *) || premise_count > SIZE_MAX/sizeof(struct ir_sequent)) return NULL;
	if (!ir_reserve((void **)&verifier->rules, &verifier->rule_capacity,
		verifier->rule_count + 1, sizeof(*verifier->rules))) return NULL;
	if (kind == IR_PROOF_PROGRAM) {
		struct ir_exportability *analysis = verifier->exportability;
		if (!analysis || !ir_table_put(&analysis->programs, operation->as.reference, NULL, 0, operation)) return NULL;
		ir_table_clear(&analysis->nodes);
	}
	verifier->rules[verifier->rule_count++] = (struct ir_proof_rule){operation, arity, premise_count, kind, state, conclude};
	return operation;
}

const struct ir_term *ir_verifier_register(struct ir_verifier *verifier, const char *name,
	const void *owner, size_t arity, size_t premise_count, void *state,
	int (*conclude)(void *, struct ir_verifier *, const struct ir_term *const *, const struct ir_sequent *, struct ir_conclusion *))
{
	if (verifier->active || !owner || !conclude || premise_count > arity ||
		arity > SIZE_MAX/sizeof(const struct ir_term *) || premise_count > SIZE_MAX/sizeof(struct ir_sequent)) return NULL;
	return define(verifier, intrinsic(verifier->language, name, owner), IR_PROOF_RULE, arity, premise_count, state, conclude);
}

const struct ir_term *ir_verifier_program(struct ir_verifier *verifier, const struct ir_term *operation,
	size_t arity, size_t premise_count, void *state,
	int (*conclude)(void *, struct ir_verifier *, const struct ir_term *const *, const struct ir_sequent *, struct ir_conclusion *))
{
	return define(verifier, operation, IR_PROOF_PROGRAM, arity, premise_count, state, conclude);
}

int ir_verifier_exportable(const struct ir_verifier *verifier, const struct ir_term *term)
{
	struct ir_exportability *analysis = verifier->exportability;
	if (!analysis) return -1;
	size_t epoch = ir_graph_epoch(verifier->language->graph);
	if (analysis->epoch != epoch) { ir_table_clear(&analysis->nodes); analysis->epoch = epoch; }
	if (!term || !analysis->programs.count) return 1;
	struct ir_entry *old = ir_table_find(&analysis->nodes, term, NULL, 0);
	if (old && old->first) return old->value != NULL;
	struct ir_table foreign = {0};
	size_t count = 0;
	int result = -1;
	if (!ir_reserve((void **)&analysis->stack, &analysis->capacity, 1, sizeof(*analysis->stack))) goto done;
	analysis->stack[count++] = (struct export_frame){.term = term};
	while (count) {
		struct export_frame *frame = &analysis->stack[count - 1];
		term = frame->term;
		if (!frame->next) {
			old = ir_table_find(&analysis->nodes, term, NULL, 0);
			if (!old || !old->first) old = ir_table_find(&foreign, term, NULL, 0);
			if (old && old->first) {
				result = old->value != NULL; --count;
				if (count && !result) analysis->stack[count - 1].safe = 0;
				continue;
			}
			frame->owned = ir_graph_owns(verifier->language->graph, term);
			frame->safe = 1; frame->next = 1;
			if (term->kind == IR_REFERENCE) {
				old = ir_table_find(&analysis->programs, term->as.reference, NULL, 0);
				frame->safe = !old || !old->first;
			}
		}
		const struct ir_term *child = NULL;
		if (frame->safe) {
			if (term->kind == IR_LAMBDA && frame->next == 1) {
				child = term->as.lambda.body; ++frame->next;
			} else if (term->kind == IR_APPLICATION && frame->next <= 2) {
				child = frame->next++ == 1 ? term->as.application.function : term->as.application.argument;
			}
		}
		if (child) {
			if (!ir_reserve((void **)&analysis->stack, &analysis->capacity, count + 1, sizeof(*analysis->stack))) { result = -1; goto done; }
			analysis->stack[count++] = (struct export_frame){.term = child};
			continue;
		}
		result = frame->safe;
		/* Publish only completed structural facts. No foreign key survives this
		 * call; no cached entry says that a certificate proves its conclusion. */
		if (!ir_table_put(frame->owned ? &analysis->nodes : &foreign, term, NULL, 0, result ? term : NULL)) {
			result = -1; goto done;
		}
		--count;
		if (count && !result) analysis->stack[count - 1].safe = 0;
	}
done:
	free(foreign.entries); return result;
}

const struct ir_term *ir_proof(struct ir_verifier *verifier, const struct ir_term *operation,
	size_t count, const struct ir_term *const *arguments)
{
	const struct ir_proof_rule *rule = find_rule(verifier, operation);
	return rule && rule->operation == operation && count == rule->arity && (!count || arguments)
		? apply(verifier->language->graph, operation, count, arguments) : NULL;
}

int ir_proof_find(const struct ir_verifier *verifier, const struct ir_term *certificate,
	int (*select)(void *, const struct ir_proof_rule *, const struct ir_term *const *),
	void *state, const struct ir_term **match)
{
	if (!match) return 0;
	*match = NULL;
	if (!verifier || !certificate || !select) return 0;
	const struct ir_term **stack = NULL, **arguments = NULL;
	size_t count = 0, capacity = 0, argument_capacity = 0;
	struct ir_table seen = {0};
	int result = -1;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = certificate;
	while (count) {
		const struct ir_term *term = stack[--count], *head;
		struct ir_entry *visited = ir_table_find(&seen, term, NULL, 0);
		if (visited && visited->first) continue;
		if (!ir_table_put(&seen, term, NULL, 0, term)) goto done;
		const struct ir_proof_rule *rule = find_rule(verifier, term);
		if (!rule || rule->kind != IR_PROOF_RULE) continue;
		if (!ir_reserve((void **)&arguments, &argument_capacity, rule->arity, sizeof(*arguments))) goto done;
		if (!ir_spine(term, rule->arity, &head, arguments)) continue;
		int selected = select(state, rule, arguments);
		if (selected < 0) goto done;
		if (selected) { *match = term; result = 1; goto done; }
		if (rule->premise_count > SIZE_MAX - count) { ir_memory_fail(); goto done; }
		if (!ir_reserve((void **)&stack, &capacity, count + rule->premise_count, sizeof(*stack))) goto done;
		/* require returns its second premise. Prefer that conclusion during
		 * descriptive lookup; the guard remains searchable and independently
		 * checked by the ordinary native verifier. */
		if (rule->operation == verifier->proof_require && rule->premise_count == 2) {
			stack[count++] = arguments[0]; stack[count++] = arguments[1];
		} else for (size_t i = rule->premise_count; i; --i) stack[count++] = arguments[i - 1];
	}
	result = 0;
done:
	free(stack); free(arguments); free(seen.entries); return result;
}

int ir_verifier_compute(struct ir_verifier *verifier, struct ir_rule rule)
{
	if (verifier->active || !rule.owner || !rule.reduce) return 0;
	for (size_t i = 0; i < verifier->computation_count; ++i)
		if (verifier->computations[i].owner == rule.owner) return 0;
	if (!ir_reserve((void **)&verifier->computations, &verifier->computation_capacity,
		verifier->computation_count + 1, sizeof(*verifier->computations))) return 0;
	verifier->computations[verifier->computation_count++] = rule; return 1;
}

const struct ir_term *ir_sequent_term(struct ir_verifier *verifier, const struct ir_sequent *sequent)
{
	if ((unsigned)sequent->kind >= IR_JUDGEMENT_COUNT || !sequent->context || !sequent->subject || !sequent->classifier) return NULL;
	return apply(verifier->language->graph, verifier->sequent, 4,
		(const struct ir_term *[]){verifier->sorts[sequent->kind], sequent->context, sequent->subject, sequent->classifier});
}

int ir_sequent_view(const struct ir_verifier *verifier, const struct ir_term *term, struct ir_sequent *output)
{
	const struct ir_term *head, *arguments[4];
	if (!ir_spine(term, 4, &head, arguments) || head != verifier->sequent) return 0;
	for (size_t i = 0; i < IR_JUDGEMENT_COUNT; ++i) {
		if (arguments[0] != verifier->sorts[i]) continue;
		if (output) *output = (struct ir_sequent){(enum ir_judgement)i, arguments[1], arguments[2], arguments[3]};
		return 1;
	}
	return 0;
}

const struct ir_term *ir_context_extend(struct ir_verifier *verifier, const struct ir_term *context,
	const struct ir_term *type, const struct ir_object *binder)
{
	if (!binder || binder->kind != IR_BINDER) return NULL;
	return apply(verifier->language->graph, verifier->context_extend, 3,
		(const struct ir_term *[]){context, type, ir_reference(verifier->language->graph, binder)});
}

int ir_context_view(const struct ir_verifier *verifier, const struct ir_term *term,
	const struct ir_term **parent, const struct ir_term **type, const struct ir_object **binder)
{
	const struct ir_term *head, *arguments[3];
	if (!ir_spine(term, 3, &head, arguments) || head != verifier->context_extend ||
		arguments[2]->kind != IR_REFERENCE || arguments[2]->as.reference->kind != IR_BINDER) return 0;
	if (parent) *parent = arguments[0];
	if (type) *type = arguments[1];
	if (binder) *binder = arguments[2]->as.reference;
	return 1;
}

int ir_verifier_extend(struct ir_verifier *verifier, size_t count, const struct ir_rule *rules)
{
	if (verifier->active || (count && !rules)) return 0;
	for (size_t i = 0; i < count; ++i) {
		size_t j = 0;
		while (j < verifier->computation_count && verifier->computations[j].owner != rules[i].owner) ++j;
		if (j == verifier->computation_count) { if (!ir_verifier_compute(verifier, rules[i])) return 0; }
		else if (verifier->computations[j].state != rules[i].state || verifier->computations[j].reduce != rules[i].reduce) return 0;
	}
	return 1;
}

int ir_same_context(const struct ir_sequent *left, const struct ir_sequent *right)
{
	return ir_alpha_equal(left->context, right->context) == 1;
}

int ir_value_judgement(const struct ir_sequent *value)
{
	return value->kind == IR_VALUE || value->kind == IR_VALUE_TYPE;
}

static int empty_context(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state; (void)arguments; (void)premises;
	*output = (struct ir_sequent){IR_CONTEXT, verifier->empty_context, verifier->empty_context, verifier->no_classifier};
	return 1;
}

static int extend_context(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state;
	if (premises[0].kind != IR_CONTEXT || premises[1].kind != IR_VALUE_TYPE || !ir_same_context(&premises[0], &premises[1]) ||
		arguments[2]->kind != IR_REFERENCE || arguments[2]->as.reference->kind != IR_BINDER) return 0;
	const struct ir_object *binder = arguments[2]->as.reference;
	const struct ir_term *context = premises[0].subject, *parent;
	const struct ir_object *prior;
	while (context != verifier->empty_context) {
		if (!ir_context_view(verifier, context, &parent, NULL, &prior) || prior == binder) return 0;
		context = parent;
	}
	context = ir_context_extend(verifier, premises[0].subject, premises[1].subject, binder);
	if (!context) return -1;
	*output = (struct ir_sequent){IR_CONTEXT, context, context, verifier->no_classifier};
	return 1;
}

static int variable(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state;
	if (premises[0].kind != IR_CONTEXT || arguments[1]->kind != IR_REFERENCE || arguments[1]->as.reference->kind != IR_BINDER) return 0;
	const struct ir_term *context = premises[0].subject, *parent, *type;
	const struct ir_object *binder;
	while (context != verifier->empty_context) {
		if (!ir_context_view(verifier, context, &parent, &type, &binder)) return 0;
		if (binder == arguments[1]->as.reference) {
			*output = (struct ir_sequent){IR_VALUE, premises[0].subject, arguments[1], type}; return 1;
		}
		context = parent;
	}
	return 0;
}

static int claim(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state;
	if (arguments[1] != verifier->sorts[premises[0].kind] || ir_alpha_equal(arguments[2], premises[0].context) != 1 ||
		ir_alpha_equal(arguments[3], premises[0].subject) != 1 || ir_alpha_equal(arguments[4], premises[0].classifier) != 1) return 0;
	*output = premises[0]; return 1;
}

static int require(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state; (void)verifier; (void)arguments;
	/* A guard validates the first certificate without importing assumptions
	 * into the second. The selected conclusion has its own full derivation. */
	*output = premises[1]; return 1;
}

static int weaken(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	struct ir_sequent *output = &conclusion->sequent;
	(void)state; (void)arguments;
	if (premises[0].kind == IR_CONTEXT || premises[0].kind == IR_DATA || premises[1].kind != IR_CONTEXT) return 0;
	const struct ir_term *context = premises[1].subject, *parent;
	for (;;) {
		int equal = ir_alpha_equal(context, premises[0].context);
		if (equal < 0) return -1;
		if (equal) break;
		if (context == verifier->empty_context || !ir_context_view(verifier, context, &parent, NULL, NULL)) return 0;
		context = parent;
	}
	*output = premises[0]; output->context = premises[1].subject; return 1;
}

/* Context regularity belongs to logical rules, never to computed data. */
static int context_of(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)state; (void)arguments;
	if (premises[0].kind == IR_DATA) return 0;
	conclusion->sequent = (struct ir_sequent){IR_CONTEXT, premises[0].context, premises[0].context, verifier->no_classifier}; return 1;
}

static int context_parent(void *state, struct ir_verifier *verifier, const struct ir_term *const *arguments,
	const struct ir_sequent *premises, struct ir_conclusion *conclusion)
{
	(void)state; (void)arguments;
	const struct ir_term *parent;
	if (premises[0].kind != IR_CONTEXT || !ir_context_view(verifier, premises[0].subject, &parent, NULL, NULL)) return 0;
	conclusion->sequent = (struct ir_sequent){IR_CONTEXT, parent, parent, verifier->no_classifier}; return 1;
}

int ir_verifier_init(struct ir_verifier *verifier, struct ir_language *language)
{
	*verifier = (struct ir_verifier){.language = language};
	verifier->exportability = ir_calloc(1, sizeof(*verifier->exportability));
	if (!verifier->exportability) return 0;
	const char *names[] = {"check_v1", "check_rule_v1", "sequent_v1", "premises_empty_v1", "premise_v1", "pending_v1", "work_empty_v1",
		"context_empty_v1", "context_extend_v1", "no_classifier_v1"};
	const struct ir_term **slots[] = {&verifier->check, &verifier->rule, &verifier->sequent, &verifier->empty_results,
		&verifier->premise, &verifier->pending, &verifier->empty_work, &verifier->empty_context, &verifier->context_extend, &verifier->no_classifier};
	for (size_t i = 0; i < sizeof(slots)/sizeof(*slots); ++i) {
		*slots[i] = intrinsic(language, names[i], i < 2 ? &control_owner : &data_owner);
		if (!*slots[i]) return 0;
	}
	verifier->commit = intrinsic(language, "check_commit_v1", &control_owner);
	if (!verifier->commit) return 0;
	const char *sorts[] = {"context_judgement_v1", "value_type_judgement_v1", "computation_type_judgement_v1",
		"value_judgement_v1", "computation_judgement_v1", "local_judgement_v1", "data_judgement_v1"};
	for (size_t i = 0; i < IR_JUDGEMENT_COUNT; ++i) {
		verifier->sorts[i] = intrinsic(language, sorts[i], &data_owner);
		if (!verifier->sorts[i]) return 0;
	}
	verifier->proof_empty_context = ir_verifier_register(verifier, "proof_context_empty_v1", &context_proof_owner, 0, 0, NULL, empty_context);
	verifier->proof_context_extend = ir_verifier_register(verifier, "proof_context_extend_v1", &context_proof_owner, 3, 2, NULL, extend_context);
	verifier->proof_variable = ir_verifier_register(verifier, "proof_variable_v1", &context_proof_owner, 2, 1, NULL, variable);
	verifier->proof_claim = ir_verifier_register(verifier, "proof_claim_v1", &context_proof_owner, 5, 1, NULL, claim);
	verifier->proof_require = ir_verifier_register(verifier, "proof_require_v1", &context_proof_owner, 2, 2, NULL, require);
	verifier->proof_weaken = ir_verifier_register(verifier, "proof_weaken_v1", &context_proof_owner, 2, 2, NULL, weaken);
	verifier->proof_context_of = ir_verifier_register(verifier, "proof_context_of_v1", &context_proof_owner, 1, 1, NULL, context_of);
	verifier->proof_context_parent = ir_verifier_register(verifier, "proof_context_parent_v1", &context_proof_owner, 1, 1, NULL, context_parent);
	return verifier->proof_empty_context && verifier->proof_context_extend && verifier->proof_variable && verifier->proof_claim &&
		verifier->proof_require && verifier->proof_weaken && verifier->proof_context_of && verifier->proof_context_parent && ir_verifier_compute(verifier, ir_verifier_rule(verifier));
}

int ir_verifier_destroy(struct ir_verifier *verifier)
{
	if (verifier->active) return 0;
	if (verifier->exportability) {
		free(verifier->exportability->programs.entries);
		free(verifier->exportability->nodes.entries);
		free(verifier->exportability->stack);
		free(verifier->exportability);
	}
	free(verifier->rules); free(verifier->computations);
	*verifier = (struct ir_verifier){0}; return 1;
}

struct proof_frame {
	const struct ir_term *certificate;
	const struct ir_proof_rule *rule;
	const struct ir_term **arguments;
	size_t next;
	int *state;
};

/* Build a shared certificate DAG's topological work list. This is structural
 * preparation, not proof validation or recursive evaluation. The completed
 * public step leaves all subsequent work/memo data in ordinary IR. */
static const struct ir_term *prepare(struct ir_verifier *verifier, const struct ir_term *certificate)
{
	struct ir_graph *scratch = ir_graph_create();
	struct proof_frame *stack = NULL;
	const struct ir_term **ordered = NULL;
	size_t count = 0, capacity = 0, ordered_count = 0, ordered_capacity = 0;
	struct ir_table states = {0};
	const struct ir_term *work = NULL;
	if (!scratch || !ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct proof_frame){.certificate = certificate};
	while (count) {
		struct proof_frame *frame = &stack[count - 1];
		if (!frame->state) {
			struct ir_entry *old = ir_table_find(&states, frame->certificate, NULL, 0);
			if (old && old->first) {
				if (*(const int *)old->value == 1) goto done;
				--count; continue;
			}
			frame->rule = find_rule(verifier, frame->certificate);
			if (!frame->rule) goto done;
			frame->arguments = frame->rule->arity ? ir_graph_allocate(scratch, frame->rule->arity*sizeof(*frame->arguments)) : NULL;
			frame->state = ir_graph_allocate(scratch, sizeof(*frame->state));
			if (!frame->state || (frame->rule->arity && !frame->arguments) ||
				!ir_spine(frame->certificate, frame->rule->arity, NULL, frame->arguments)) goto done;
			*frame->state = 1;
			if (!ir_table_put(&states, frame->certificate, NULL, 0, frame->state)) goto done;
		}
		if (frame->next < frame->rule->premise_count) {
			const struct ir_term *child = frame->arguments[frame->next++];
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct proof_frame){.certificate = child}; continue;
		}
		if (!ir_reserve((void **)&ordered, &ordered_capacity, ordered_count + 1, sizeof(*ordered))) goto done;
		ordered[ordered_count++] = frame->certificate; *frame->state = 2; --count;
	}
	work = verifier->empty_work;
	for (size_t i = ordered_count; work && i; --i)
		work = apply(verifier->language->graph, verifier->pending, 2, (const struct ir_term *[]){ordered[i - 1], work});
done:
	free(stack); free(ordered); free(states.entries); ir_graph_destroy(scratch); return work;
}

static int index_results(struct ir_verifier *verifier, const struct ir_term *results, struct ir_table *index)
{
	const struct ir_term *head, *items[3];
	struct ir_result_index *cache = verifier->active_index;
	if (cache && cache->epoch != ir_graph_epoch(verifier->language->graph)) {
		ir_table_clear(&cache->table); cache->head = NULL;
		cache->epoch = ir_graph_epoch(verifier->language->graph);
	}
	if (cache && cache->head == results) return 1;
	const struct ir_term *original = results, *stop = cache ? cache->head : NULL;
	if (cache) cache->head = NULL;
	if (!stop || !ir_spine(results, 3, &head, items) || head != verifier->premise || items[0] != stop) {
		ir_table_clear(index); stop = verifier->empty_results;
	}
	while (results != stop) {
		struct ir_entry *old = ir_table_find(index, results, NULL, 1);
		if ((old && old->first) || !ir_spine(results, 3, &head, items) || head != verifier->premise ||
			!ir_sequent_view(verifier, items[2], NULL)) goto invalid;
		old = ir_table_find(index, items[1], NULL, 0);
		if ((old && old->first) || !ir_table_put(index, results, NULL, 1, results) ||
			!ir_table_put(index, items[1], NULL, 0, items[2])) goto invalid;
		results = items[0];
	}
	if (cache) cache->head = original;
	return 1;
invalid:
	ir_table_clear(index); return 0;
}

static const struct ir_term *commit(struct ir_verifier *verifier, const struct ir_term *work,
	const struct ir_term *results, const struct ir_term *root, const struct ir_term *certificate, const struct ir_term *sequent)
{
	struct ir_sequent result;
	const struct ir_proof_rule *rule = find_rule(verifier, certificate);
	if (!rule || !ir_sequent_view(verifier, sequent, &result) ||
		(rule->kind == IR_PROOF_PROGRAM && result.kind != IR_DATA) ||
		(result.kind == IR_DATA && result.context != verifier->empty_context)) return NULL;
	struct ir_graph *graph = verifier->language->graph;
	const struct ir_term *memo = apply(graph, verifier->premise, 3, (const struct ir_term *[]){results, certificate, sequent});
	return memo ? apply(graph, verifier->rule, 3, (const struct ir_term *[]){work, memo, root}) : NULL;
}

static int reduce(void *state, struct ir_graph *graph, const struct ir_term *term, struct ir_reduction *out)
{
	struct ir_verifier *verifier = state;
	const struct ir_term *head, *arguments[5];
	if (ir_spine(term, 5, &head, arguments) && head == verifier->commit) {
		if (!ir_sequent_view(verifier, arguments[4], NULL)) { out->argument = 4; return 2; }
		out->term = commit(verifier, arguments[0], arguments[1], arguments[2], arguments[3], arguments[4]);
		return out->term ? 1 : -1;
	}
	if (ir_spine(term, 1, &head, arguments) && head == verifier->check) {
		const struct ir_term *work = prepare(verifier, arguments[0]);
		if (!work) return -1;
		out->term = apply(graph, verifier->rule, 3, (const struct ir_term *[]){work, verifier->empty_results, arguments[0]});
		return out->term ? 1 : -1;
	}
	if (!ir_spine(term, 3, &head, arguments) || head != verifier->rule) return 0;
	struct ir_table temporary_index = {0};
	struct ir_table *index = verifier->active_index ? &verifier->active_index->table : &temporary_index;
	const struct ir_term **operands = NULL;
	struct ir_sequent *premises = NULL;
	int result = -1;
	if (!index_results(verifier, arguments[1], index)) goto done;
	if (arguments[0] == verifier->empty_work) {
		struct ir_entry *root = ir_table_find(index, arguments[2], NULL, 0);
		if (!root || !root->first) goto done;
		out->term = root->value; result = 1; goto done;
	}
	const struct ir_term *work[2];
	if (!ir_spine(arguments[0], 2, &head, work) || head != verifier->pending) goto done;
	const struct ir_proof_rule *rule = find_rule(verifier, work[0]);
	if (!rule) goto done;
	operands = rule->arity ? ir_malloc(rule->arity*sizeof(*operands)) : NULL;
	premises = rule->premise_count ? ir_malloc(rule->premise_count*sizeof(*premises)) : NULL;
	if ((rule->arity && !operands) || (rule->premise_count && !premises) || !ir_spine(work[0], rule->arity, NULL, operands)) goto done;
	for (size_t i = 0; i < rule->premise_count; ++i) {
		struct ir_entry *premise = ir_table_find(index, operands[i], NULL, 0);
		if (!premise || !premise->first || !ir_sequent_view(verifier, premise->value, &premises[i])) goto done;
	}
	struct ir_conclusion conclusion = {0};
	int action = rule->conclude(rule->state, verifier, operands, premises, &conclusion);
	if (action < 0) { result = -2; goto done; }
	if (action == 1) out->term = commit(verifier, work[1], arguments[1], arguments[2], work[0], ir_sequent_term(verifier, &conclusion.sequent));
	else if (action == 2 && conclusion.computation)
		out->term = apply(graph, verifier->commit, 5, (const struct ir_term *[]){work[1], arguments[1], arguments[2], work[0], conclusion.computation});
	else goto done;
	result = out->term ? 1 : -1;
done:
	free(temporary_index.entries); free(operands); free(premises); return result;
}

struct ir_rule ir_verifier_rule(struct ir_verifier *verifier)
{
	return (struct ir_rule){&control_owner, verifier, reduce};
}

static int verification_roots(void *state, int (*visit)(void *, const struct ir_term *), void *work)
{
	struct ir_verification *verification = state;
	return visit(work, verification->certificate) && visit(work, verification->work.term);
}

struct ir_verification *ir_verification_start(struct ir_verifier *verifier, const struct ir_term *certificate)
{
	if (!verifier || !certificate || verifier->active == SIZE_MAX) return NULL;
	struct ir_verification *verification = ir_malloc(sizeof(*verification));
	if (!verification) return NULL;
	const struct ir_term *request = ir_application(verifier->language->graph, verifier->check, certificate);
	if (!request) { free(verification); return NULL; }
	*verification = (struct ir_verification){.verifier = verifier, .certificate = certificate};
	ir_compute_init(&verification->work, verifier->language->graph, verifier->computations, verifier->computation_count, request, IR_WEAK_HEAD);
	if (!ir_graph_roots_begin(verifier->language->graph, &verification->roots, verification, verification_roots)) {
		free(verification); return NULL;
	}
	++verifier->active;
	return verification;
}

void ir_verification_destroy(struct ir_verification *verification)
{
	if (!verification) return;
	ir_graph_roots_end(&verification->roots);
	--verification->verifier->active; free(verification->index.table.entries); free(verification);
}

enum ir_compute_status ir_verification_advance(struct ir_verification *verification, uint64_t budget)
{
	struct ir_verifier *verifier = verification->verifier;
	struct ir_result_index *previous = verifier->active_index;
	verifier->active_index = &verification->index;
	enum ir_compute_status status = ir_compute_advance(&verification->work, budget);
	verifier->active_index = previous; return status;
}

enum ir_compute_status ir_verification_observe(struct ir_verification *verification)
{
	struct ir_compute *work = &verification->work;
	if (work->status != IR_COMPUTE_PENDING) return work->status;
	const struct ir_identity_source *identities = ir_graph_identity_view(work->graph);
	struct ir_verifier *verifier = verification->verifier;
	struct ir_result_index *previous = verifier->active_index;
	verifier->active_index = &verification->index;
	size_t mark = identities ? identities->mark(identities->state) : 0;
	const struct ir_term *next = NULL;
	int action = ir_compute_step(work->graph, work->rules, work->rule_count, work->term, work->mode, &next);
	if (identities && !identities->finish(identities->state, mark, 0) && action != -2) action = -1;
	verifier->active_index = previous;
	if (action != 1) work->status = action == 0 ? IR_COMPUTE_DONE : action == 2 ? IR_COMPUTE_BLOCKED : action == -2 ? IR_COMPUTE_FAULT : IR_COMPUTE_ERROR;
	return work->status;
}

uint64_t ir_verification_steps(const struct ir_verification *verification) { return verification->work.steps; }
const struct ir_term *ir_verification_residual(const struct ir_verification *verification) { return verification->work.term; }

const struct ir_term *ir_verification_failure(const struct ir_verification *verification)
{
	if (verification->work.status != IR_COMPUTE_ERROR) return NULL;
	const struct ir_term *head, *arguments[3], *pending[2];
	struct ir_verifier *verifier = verification->verifier;
	if (ir_spine(verification->work.term, 3, &head, arguments) && head == verifier->rule &&
		ir_spine(arguments[0], 2, &head, pending) && head == verifier->pending) return pending[0];
	if (ir_spine(verification->work.term, 1, &head, arguments) && head == verifier->check) return arguments[0];
	const struct ir_term *commit_arguments[5];
	if (ir_spine(verification->work.term, 5, &head, commit_arguments) && head == verifier->commit) return commit_arguments[3];
	return NULL;
}

int ir_verification_result(const struct ir_verification *verification, struct ir_sequent *result)
{
	return verification->work.status == IR_COMPUTE_DONE &&
		ir_sequent_view(verification->verifier, verification->work.term, result);
}
