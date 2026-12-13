#include "elaboration.h"
#include "store.h"
#include "memory.h"

#include <stdlib.h>

struct code_frame {
	const struct ir_term *descriptor, *operation;
	const struct ir_proof_rule *rule;
	const struct ir_term **arguments, **selected;
	struct ir_sequent original;
	uint64_t inputs, calls;
	size_t next;
	int entered, principal;
};

static const struct ir_proof_rule *operation_rule(struct ir_elaboration *source, const struct ir_term *operation)
{
	struct ir_verifier *v = source->inferred->verifier;
	for (size_t i = 0; i < v->rule_count; ++i)
		if (v->rules[i].operation == operation && v->rules[i].kind == IR_PROOF_RULE) return &v->rules[i];
	return NULL;
}

void ir_elaboration_code_inputs(struct ir_elaboration *source, const struct ir_proof_rule *rule,
	uint64_t *code, uint64_t *calls)
{
	*code = *calls = 0;
	if (rule->premise_count > 64) return;
	const struct ir_term *head = rule->operation;
	if (head == source->inferred->verifier->proof_weaken || head == source->conversion->proof_convert ||
		head == source->conversion->proof_normalize) *code = 1;
	else if (head == source->inferred->verifier->proof_require) *code = UINT64_C(1) << (rule->premise_count - 1);
	else for (size_t i = 0; i < source->owner_count; ++i) {
		const struct ir_elaboration_owner *owner = &source->owners[i];
		if (owner->code_inputs && owner->code_inputs(owner->state, rule, code, calls)) break;
	}
}

/* This reads a proposal through inert conversion guards. It performs no
 * comparison and cannot turn a pending conditional conclusion into evidence. */
static int proposed_sequent(struct ir_elaboration *source, const struct ir_term *term, struct ir_sequent *sequent)
{
	const struct ir_term *head, *arguments[3];
	while (ir_spine(term, 3, &head, arguments) && head == source->conversion->compare) term = arguments[0];
	return ir_sequent_view(source->inferred->verifier, term, sequent);
}

int ir_elaboration_code_pair(struct ir_elaboration *source, const struct ir_term *descriptor,
	int (*select)(void *, const struct ir_term *, const struct ir_term **), void *state,
	int (*observe)(void *, const struct ir_term *, const struct ir_term *, size_t, const struct ir_sequent *, const struct ir_term *, const struct ir_term **),
	void *observation_state, const struct ir_term **code, const struct ir_term **observation)
{
	struct code_frame *stack = NULL;
	size_t count = 0, capacity = 0;
	struct ir_table memo[2] = {{0}, {0}}; int result = -1;
	size_t views = observe ? 2 : 1;
	if (!ir_reserve((void **)&stack, &capacity, 1, sizeof(*stack))) goto done;
	stack[count++] = (struct code_frame){.descriptor = descriptor};
	while (count) {
		struct code_frame *f = &stack[count - 1];
		struct ir_entry *entry = ir_table_find(&memo[0], f->descriptor, NULL, 0);
		if (entry && entry->first) { free(f->arguments); free(f->selected); --count; continue; }
		if (!f->entered) {
			if (!ir_inferred_view(source->inferred, f->descriptor, NULL, &f->original)) { result = 0; goto done; }
			const struct ir_term *original, *head, *argument;
			if (ir_inferred_binding_view(source->inferred, f->descriptor, NULL, &original)) {
				f->arguments = ir_malloc(sizeof(*f->arguments));
				if (!f->arguments) goto done;
				f->arguments[0] = original; f->inputs = 1; f->principal = 1;
			} else {
				int status = ir_inferred_derivation_view(source->inferred, f->descriptor, &f->operation);
				if (status < 0) goto done;
				if (!status) {
					const struct ir_term *fields[3];
					if (ir_spine(f->descriptor, 3, &head, fields) && head == source->inferred->detailed) { result = 0; goto done; }
				}
				if (status) {
					/* The common elaboration boundary adds an outer normalization
					 * to a native operation containing typed premise descriptors. */
					if (ir_spine(f->operation, 1, &head, &argument) && head == source->conversion->proof_normalize)
						f->operation = argument;
					head = f->operation;
					while (head->kind == IR_APPLICATION) head = head->as.application.function;
					f->rule = operation_rule(source, head);
					if (f->rule && f->rule->premise_count <= 64) {
						f->arguments = ir_malloc((f->rule->arity ? f->rule->arity : 1) * sizeof(*f->arguments));
						if (!f->arguments) goto done;
						if (!ir_spine(f->operation, f->rule->arity, &head, f->arguments)) { result = 0; goto done; }
						ir_elaboration_code_inputs(source, f->rule, &f->inputs, &f->calls);
						f->principal = head == source->inferred->verifier->proof_weaken ||
							head == source->conversion->proof_convert || head == source->conversion->proof_normalize ||
							head == source->inferred->verifier->proof_require;
					} else f->rule = NULL;
				}
			}
			if (select && f->calls) {
				f->selected = ir_calloc(f->rule->premise_count, sizeof(*f->selected));
				if (!f->selected) goto done;
				for (size_t i = 0; i < f->rule->premise_count; ++i) if (f->calls & (UINT64_C(1) << i)) {
					const struct ir_term *replacement = NULL;
					int selected = select(state, f->arguments[i], &replacement);
					if (selected < 0) { result = selected == -2 ? -1 : 0; goto done; }
					if (selected && !replacement) { result = 0; goto done; }
					if (selected) f->selected[i] = replacement;
				}
			}
			f->entered = 1;
		}
		size_t limit = f->rule ? f->rule->premise_count : f->principal ? 1 : 0;
		while (f->next < limit && (!(f->inputs & (UINT64_C(1) << f->next)) || (f->selected && f->selected[f->next]))) ++f->next;
		if (f->next < limit) {
			const struct ir_term *child = f->arguments[f->next++];
			if (!ir_reserve((void **)&stack, &capacity, count + 1, sizeof(*stack))) goto done;
			stack[count++] = (struct code_frame){.descriptor = child}; continue;
		}
		for (size_t view = 0; view < views; ++view) {
			const struct ir_term *subject = f->original.subject;
			struct ir_sequent *premises = NULL;
			if (f->inputs) {
				premises = ir_calloc(limit, sizeof(*premises));
				if (!premises) goto done;
				int changed = 0, valid = 1;
				for (size_t i = 0; i < limit; ++i) {
					if (!ir_inferred_view(source->inferred, f->arguments[i], NULL, &premises[i]) &&
						!ir_inferred_claim_view(source->inferred, f->arguments[i], &premises[i])) { valid = 0; break; }
					if (!(f->inputs & (UINT64_C(1) << i))) continue;
					const struct ir_term *replacement = f->selected ? f->selected[i] : NULL;
					if (view && replacement) {
						const struct ir_term *observed = NULL;
						int status = observe(observation_state, f->arguments[i], NULL, 0, NULL, replacement, &observed);
						if (status < 0 || (status && !observed)) {
							free(premises); result = status == -2 ? -1 : 0; goto done;
						}
						if (status) replacement = observed;
					}
					if (!replacement) {
						entry = ir_table_find(&memo[view], f->arguments[i], NULL, 0);
						if (!entry || !entry->first) { valid = 0; break; }
						replacement = entry->value;
					}
					changed |= replacement != premises[i].subject; premises[i].subject = replacement;
				}
				if (!valid) { free(premises); result = 0; goto done; }
				if (changed && f->principal) {
					for (size_t i = 0; i < limit; ++i) if (f->inputs & (UINT64_C(1) << i)) subject = premises[i].subject;
				} else if (changed) {
					const struct ir_term **parameters = ir_malloc(f->rule->arity * sizeof(*parameters));
					if (!parameters) { free(premises); goto done; }
					for (size_t i = 0; i < f->rule->arity; ++i) {
						parameters[i] = i < limit && !ir_inferred_claim_view(source->inferred, f->arguments[i], NULL) ?
							ir_inferred_claim(source->inferred, f->arguments[i]) : f->arguments[i];
						if (!parameters[i]) valid = 0;
					}
					struct ir_conclusion conclusion = {0};
					int status = valid ? f->rule->conclude(f->rule->state, source->inferred->verifier, parameters, premises, &conclusion) : -1;
					free(parameters);
					if (status == 2 && !proposed_sequent(source, conclusion.computation, &conclusion.sequent)) status = 0;
					if (status <= 0) { free(premises); result = status < 0 ? -1 : 0; goto done; }
					subject = conclusion.sequent.subject;
				}
			}
			if (view) {
				const struct ir_term *replacement = NULL;
				int status = observe(observation_state, f->descriptor, f->operation, limit, premises, subject, &replacement);
				if (status < 0 || (status && !replacement)) { free(premises); result = status == -2 ? -1 : 0; goto done; }
				if (status) subject = replacement;
			}
			free(premises);
			if (!ir_table_put(&memo[view], f->descriptor, NULL, 0, subject)) goto done;
		}
		free(f->arguments); free(f->selected); --count;
	}
	struct ir_entry *entry = ir_table_find(&memo[0], descriptor, NULL, 0);
	if (!entry || !entry->first) { result = 0; goto done; }
	*code = entry->value;
	if (observe) {
		entry = ir_table_find(&memo[1], descriptor, NULL, 0);
		if (!entry || !entry->first) { result = 0; goto done; }
		*observation = entry->value;
	}
	result = 1;
done:
	for (size_t i = 0; i < count; ++i) { free(stack[i].arguments); free(stack[i].selected); }
	free(stack); free(memo[0].entries); free(memo[1].entries); return result;
}

int ir_elaboration_code(struct ir_elaboration *source, const struct ir_term *descriptor,
	int (*select)(void *, const struct ir_term *, const struct ir_term **), void *state,
	const struct ir_term **code)
{
	return ir_elaboration_code_pair(source, descriptor, select, state, NULL, NULL, code, NULL);
}
