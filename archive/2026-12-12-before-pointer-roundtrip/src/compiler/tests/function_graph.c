#include "elaborator.h"
#include "declaration.h"
#include "artifact.h"
#include "memory.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct ir_term *evaluate(struct ir_runtime *r, const struct ir_term *term)
{
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, term, IR_WEAK_HEAD);
	enum ir_compute_status status = ir_compute_advance(&work, 1000000);
	if (status != IR_COMPUTE_DONE) {
		fprintf(stderr, "graph synthesis status %d after %llu transitions\n", status, (unsigned long long)work.steps);
		struct ir_module dump; ir_module_init(&dump, &r->pi); dump.artifact = 1;
		struct ir_diagnostic d;
		assert(ir_module_emit(&dump, NULL, IR_DEFINITION, "failed", work.term, NULL));
		assert(ir_module_write(stderr, &dump, &d)); ir_module_destroy(&dump);
	}
	assert(status == IR_COMPUTE_DONE); return work.term;
}

static int valid(struct ir_runtime *r, const struct ir_term *certificate, struct ir_sequent *result)
{
	struct ir_verification *check = ir_verification_start(&r->verifier, certificate); assert(check);
	enum ir_compute_status status = ir_verification_advance(check, 1000000);
	int accepted = status == IR_COMPUTE_DONE && ir_verification_result(check, result);
	if (status == IR_COMPUTE_FAULT || status == IR_COMPUTE_PENDING)
		fprintf(stderr, "graph native admission status %d\n", status);
	ir_verification_destroy(check); return accepted;
}

static const struct ir_term *infer(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term **environment, const struct ir_term *term)
{
	const struct ir_term *descriptor = evaluate(r, ir_elaboration_context(&e->core, context, *environment, term));
	struct ir_sequent result;
	assert(valid(r, ir_inferred_claim(&r->inferred, descriptor), &result));
	*environment = ir_elaboration_binding(&e->core, *environment, term, descriptor); assert(*environment);
	return descriptor;
}

static const struct ir_term *generate(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *environment,
	const struct ir_term *origin, const struct ir_term *function,
	const struct ir_term **schema, const struct ir_term **witness)
{
	const struct ir_term *request = ir_elaboration_graph_request(&e->graph, context, environment, origin, function);
	assert(request);
	const struct ir_term *result = evaluate(r, request), *callee;
	assert(ir_elaboration_graph_view(&e->graph, result, &callee, schema, witness));
	struct ir_sequent judgement;
	assert(valid(r, ir_inferred_claim(&r->inferred, callee), &judgement));
	assert(valid(r, ir_inferred_claim(&r->inferred, *schema), &judgement));
	assert(valid(r, ir_inferred_claim(&r->inferred, *witness), &judgement));
	return result;
}

static void reject(struct ir_runtime *r, struct ir_elaborator *e,
	const struct ir_term *context, const struct ir_term *environment, const struct ir_term *function)
{
	const struct ir_term *request = ir_elaboration_graph_request(&e->graph, context, environment,
		ir_declaration(&r->language), function); assert(request);
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 1000000) == IR_COMPUTE_ERROR);
}

static void *encode(struct ir_module *module, size_t *length)
{
	FILE *file = tmpfile(); assert(file);
	struct ir_diagnostic d;
	assert(ir_artifact_write(file, module, &d) && !fflush(file));
	long size = ftell(file); assert(size > 0 && !fseek(file, 0, SEEK_SET));
	void *bytes = malloc((size_t)size); assert(bytes);
	assert(fread(bytes, 1, (size_t)size, file) == (size_t)size && !fclose(file));
	*length = (size_t)size; return bytes;
}

static void saved_native(struct ir_runtime *r, const struct ir_term *schema,
	const struct ir_term *witness, const char *output)
{
	struct ir_module module; ir_module_init(&module, &r->pi); module.artifact = 1;
	assert(ir_module_emit(&module, NULL, IR_DEFINITION, "schema", schema, NULL) &&
		ir_module_emit(&module, NULL, IR_DEFINITION, "witness", witness, NULL));
	struct ir_diagnostic d;
	if (output) assert(ir_artifact_save(output, &module, &d));
	size_t length; void *bytes = encode(&module, &length);
	struct ir_runtime consumer; assert(ir_runtime_init(&consumer));
	struct ir_artifact artifact; ir_artifact_init(&artifact, &consumer.pi);
	assert(ir_artifact_read(&artifact, bytes, length, &d)); free(bytes);
	/* No elaborator or graph producer is installed in this receiver. */
	struct ir_module *loaded = ir_artifact_root(&artifact);
	struct ir_sequent judgement;
	assert(valid(&consumer, ir_inferred_claim(&consumer.inferred, ir_module_export(loaded, "schema", 6)), &judgement));
	assert(valid(&consumer, ir_inferred_claim(&consumer.inferred, ir_module_export(loaded, "witness", 7)), &judgement));
	ir_artifact_destroy(&artifact); assert(ir_runtime_destroy(&consumer)); ir_module_destroy(&module);
}

/* Inspect only the active planning continuation, never a dormant parent
 * retained by a join. This locates real production fault/resume boundaries. */
static const struct ir_term *active_plan(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	for (;;) {
		const struct ir_term *head, *a[16];
		if (ir_spine(term, 5, &head, a) && head == owner->planned) {
			const struct ir_term *plan_head, *plan[4];
			if (ir_spine(a[4], 4, &plan_head, plan) && plan_head == owner->plan) return term;
			term = a[4];
		} else if (ir_spine(term, 4, &head, a) && head == owner->built) term = a[2];
		else if (ir_spine(term, 4, &head, a) && head == owner->partial) {
			if (ir_elaboration_graph_view(owner, a[3], NULL, NULL, NULL)) return term;
			term = a[3];
		}
		else if (ir_spine(term, 2, &head, a) && head == owner->helper) {
			if (ir_elaboration_graph_view(owner, a[1], NULL, NULL, NULL)) return term;
			term = a[1];
		}
		else if (ir_spine(term, 2, &head, a) && (head == owner->join || head == owner->trace_join)) {
			const struct ir_term *node, *parts[3];
			if (ir_spine(a[1], 3, &node, parts) && node == owner->node) return term;
			term = a[1];
		} else if (ir_spine(term, 3, &head, a) && head == owner->recursive_bind) {
			const struct ir_term *node, *parts[3];
			if (ir_spine(a[2], 3, &node, parts) && node == owner->node) return term;
			term = a[2];
		} else {
			return term;
		}
	}
}

static int active_stage(struct ir_elaboration_graph *owner, const struct ir_term *term, const struct ir_term *target)
{
	term = active_plan(owner, term);
	while (term->kind == IR_APPLICATION) term = term->as.application.function;
	return term == target;
}

static int finished_split(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *parts[16];
	return ir_spine(active_plan(owner, term), 16, &head, parts) && head == owner->split &&
		parts[6] == owner->datatype->rules->data->branches_empty;
}

static int active_call(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *parts[9];
	if (!ir_spine(active_plan(owner, term), 9, &head, parts) || head != owner->scan ||
		parts[5] != owner->datatype->rules->data->arguments_empty) return 0;
	term = parts[4];
	const struct ir_term *body;
	if ((ir_spine(term, 1, &head, &body) && head == owner->code) ||
		ir_conversion_normal(owner->datatype->source->conversion, term, &body)) term = body;
	while (term->kind == IR_APPLICATION) term = term->as.application.function;
	return term == owner->datatype->cbpv->cbpv->forms[IR_CBPV_FORCE];
}

static int named_call_stage(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *parts[9], *body;
	if (!ir_spine(active_plan(owner, term), 9, &head, parts) || head != owner->scan ||
		parts[5] != owner->datatype->rules->data->arguments_empty) return 0;
	term = parts[4];
	if ((ir_spine(term, 1, &head, &body) && head == owner->code) ||
		ir_conversion_normal(owner->datatype->source->conversion, term, &body)) term = body;
	while (term->kind == IR_APPLICATION) term = term->as.application.function;
	return term == owner->named_call;
}

static int trace_leaf_stage(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *parts[9], *body;
	if (!ir_spine(active_plan(owner, term), 9, &head, parts) || head != owner->scan ||
		parts[5] != owner->datatype->rules->data->arguments_empty) return 0;
	term = parts[4];
	if ((ir_spine(term, 1, &head, &body) && head == owner->code) ||
		ir_conversion_normal(owner->datatype->source->conversion, term, &body)) term = body;
	int found = ir_free_occurs(term, owner->named_call->as.reference); assert(found >= 0); return found;
}

static int context_stage(struct ir_elaboration_graph *owner, const struct ir_term *term, int consumed)
{
	const struct ir_term *head, *parts[9], *saved[2], *code;
	if (!ir_spine(active_plan(owner, term), 9, &head, parts) || head != owner->scan ||
		!ir_spine(parts[4], 2, &head, saved) || head != owner->resume_context ||
		(consumed != (parts[5] == owner->datatype->rules->data->arguments_empty))) return 0;
	return (ir_spine(saved[1], 1, &head, &code) && head == owner->code) ||
		ir_conversion_normal(owner->datatype->source->conversion, saved[1], &code);
}

static int recursive_stage(struct ir_elaboration_graph *owner, const struct ir_term *term, size_t phase)
{
	const struct ir_term *head, *a[16], *entry[2], *label, *body;
	term = active_plan(owner, term);
	if (phase == 27 || phase == 31) {
		return ir_spine(term, 16, &head, a) && head == owner->split &&
			ir_spine(a[6], 2, &head, entry) && head == owner->datatype->rules->data->branches_push &&
			ir_datatype_branch_view(owner->datatype->rules->data, entry[0], &label, &body) &&
			label == ir_language_resolve(owner->datatype->pi->pi->language, "constructor_label_v1_succ", sizeof("constructor_label_v1_succ") - 1);
	}
	if (phase == 28) {
		if (!ir_spine(term, 9, &head, a) || head != owner->scan ||
			a[5] != owner->datatype->rules->data->arguments_empty ||
			!((ir_spine(a[4], 1, &head, &body) && head == owner->code) ||
				ir_conversion_normal(owner->datatype->source->conversion, a[4], &body))) return 0;
		int used = ir_free_occurs(body, owner->recursive_call->as.reference);
		assert(used >= 0); return used;
	}
	if (phase == 29) return ir_spine(term, 3, &head, a) && head == owner->recursive_bind &&
		ir_spine(a[2], 3, &head, a + 4) && head == owner->node;
	return ir_spine(term, 4, &head, a) && head == owner->recursive_bound &&
		ir_conversion_normal(owner->datatype->source->conversion, a[3], &body);
}

static int witness_context_stage(struct ir_elaboration_graph *owner, const struct ir_term *term, size_t phase)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	const struct ir_term *head, *a[16], *registry, *body, *record, *fields[2];
	term = active_plan(owner, term);
	if (phase == 32) {
		if (!ir_spine(term, 9, &head, a) || head != owner->scan || a[5] != data->arguments_empty) return 0;
		body = a[4];
		if ((ir_spine(body, 1, &head, &record) && head == owner->code) ||
			ir_conversion_normal(owner->datatype->source->conversion, body, &record)) body = record;
		if (!ir_spine(body, 4, &head, NULL) || head != data->induction) return 0;
		registry = a[7];
	} else {
		if (!ir_spine(term, 16, &head, a) || head != owner->split) return 0;
		if (phase == 34) { if (a[6] != data->branches_empty) return 0; }
		else {
			const struct ir_term *entry[2], *label;
			if (!ir_spine(a[6], 2, &head, entry) || head != data->branches_push ||
				!ir_datatype_branch_view(data, entry[0], &label, &body) ||
				label != ir_language_resolve(data->language, "constructor_label_v1_cons", sizeof("constructor_label_v1_cons") - 1)) return 0;
		}
		registry = a[11];
	}
	while (registry != data->arguments_empty) {
		assert(ir_datatype_arguments_view(data, registry, &record, &registry));
		if (ir_spine(record, 2, &head, fields) && head == owner->hypothesis) return 1;
	}
	return 0;
}

static int partial_complete_stage(struct ir_elaboration_graph *owner, const struct ir_term *term)
{
	const struct ir_term *head, *a[4];
	if (!ir_spine(active_plan(owner, term), 4, &head, a) || head != owner->partial_ready) return 0;
	for (size_t i = 0; i < 3; ++i) if (!ir_inferred_view(owner->datatype->source->inferred, a[i], NULL, NULL)) return 0;
	return 1;
}

static void saved_work(struct ir_runtime *r, struct ir_elaborator *e, const struct ir_term *request, int in_branch)
{
	struct ir_compute work;
	ir_compute_init(&work, r->graph, r->verifier.computations, r->verifier.computation_count, request, IR_WEAK_HEAD);
	assert(ir_compute_advance(&work, 0) == IR_COMPUTE_PENDING && work.term == request);
	const struct ir_term *head, *a[5];
	/* Suspend after binder alignment, while schema formation still needs work.
	 * The exact shared plan must survive transport, not be reconstructed from
	 * the original source or a process-local host array in the receiver. */
	size_t steps = 0;
	while (in_branch != 2 && (in_branch ? !active_stage(&e->graph, work.term, e->graph.join) :
		!ir_spine(active_plan(&e->graph, work.term), 5, &head, a) || head != e->graph.formed)) {
		assert(++steps < 1000000 && ir_compute_advance(&work, 1) == IR_COMPUTE_PENDING);
	}
	const struct ir_term *parts[4];
	if (!in_branch) assert(ir_spine(a[3], 4, &head, parts) && head == e->graph.plan);
	struct ir_module module; ir_module_init(&module, &r->pi); module.artifact = 1;
	assert(ir_module_emit(&module, NULL, IR_DEFINITION, "work", work.term, NULL));
	size_t length; void *bytes = encode(&module, &length);
	struct ir_runtime receiver; struct ir_elaborator next;
	assert(ir_runtime_init(&receiver) && ir_elaborator_init(&next, &receiver));
	struct ir_artifact artifact; ir_artifact_init(&artifact, &receiver.pi);
	struct ir_diagnostic d;
	assert(ir_artifact_read(&artifact, bytes, length, &d)); free(bytes);
	const struct ir_term *pending = ir_module_export(ir_artifact_root(&artifact), "work", 4);
	const struct ir_term *result = evaluate(&receiver, pending), *schema, *witness;
	assert(ir_elaboration_graph_view(&next.graph, result, NULL, &schema, &witness));
	saved_native(&receiver, schema, witness, NULL);
	ir_artifact_destroy(&artifact); ir_elaborator_destroy(&next); assert(ir_runtime_destroy(&receiver));
	ir_module_destroy(&module);
}

static int expression_stage(struct ir_elaboration_graph *owner, const struct ir_term *term, size_t phase)
{
	struct ir_datatypes *data = owner->datatype->rules->data;
	struct ir_cbpv *cbpv = owner->datatype->cbpv->cbpv;
	const struct ir_term *head, *parts[9], *body, *code;
	if (!ir_spine(active_plan(owner, term), 9, &head, parts) || head != owner->scan ||
		parts[5] != data->arguments_empty) return 0;
	body = parts[4];
	if (phase == 35) {
		if ((ir_spine(body, 1, &head, &code) && head == owner->code) ||
			ir_conversion_normal(owner->datatype->source->conversion, body, &code)) body = code;
		return ir_cbpv_view(cbpv, IR_CBPV_RETURN, body, &body) && ir_cbpv_view(cbpv, IR_CBPV_THUNK, body, NULL);
	}
	if (!ir_conversion_normal(owner->datatype->source->conversion, body, &body) ||
		!ir_spine(body, 4, &head, parts) || head != data->induction) return 0;
	return parts[3]->kind != IR_REFERENCE || parts[3]->as.reference->kind != IR_BINDER;
}

static size_t allocation_fault(size_t after, size_t phase, int check_result)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_module module; ir_module_init(&module, &r.pi);
	const char *source = phase >= 38 ? (phase == 39 ?
		"Nat:=@{zero:*;succ:*->*;};id:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;" :
		"Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x @false=>Bool.true @true=>Bool.false;id:=\\x:Bool=>helper x;") : phase == 35 ? "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x @false=>Bool.true @true=>Bool.false;id:=\\b:Bool=>&(\\x:Bool=>helper b);" :
		phase == 36 ? "Bool:=@{false:*;true:*;};id:=\\g:Bool->Bool=>\\x:Bool=>(g x) @false=>Bool.true @true=>Bool.false;" :
		phase == 37 ? "Bool:=@{false:*;true:*;};id:=\\g:Bool->Bool=>\\x:Bool=>((g x) @false=>Bool.true @true=>Bool.false) @false=>Bool.true @true=>Bool.false;" : phase >= 32 ? "Nat:=@{zero:*;succ:*->*;};D:=@\\n:Nat=>{nil:* Nat.zero;cons:(k:Nat)->* k->* (Nat.succ k);};Access:=@\\n:Nat=>{make:(k:Nat)->((m:Nat)->* m)->* k;};id:=\\n:Nat=>\\a:Access n=>a @(k self=>D k->Nat) @make k down=>(\\xs:D k=>xs @nil=>Nat.zero @cons m tail=>Nat.succ (*down m tail));" : phase >= 27 ? (phase == 31 ?
		"Nat:=@{zero:*;succ:*->*;};id:=\\n:Nat=>n @zero=>Nat.zero @succ k=>k;" :
		"Nat:=@{zero:*;succ:*->*;};id:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;") : phase >= 23 ? "Bool:=@{false:*;true:*;};Box:=@{box:Bool->*;};helper:=\\x:Bool=>x;id:=\\x:Box=>helper (x @box b=>b);" : phase >= 20 ? "Bool:=@{false:*;true:*;};helper:=\\A:@=>\\x:A=>x;id:=helper Bool;" : phase >= 17 ? "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;id:=\\x:Bool=>{b:=helper x;b @(s=>Bool) @false=>helper Bool.true @true=>Bool.false;};" : phase >= 14 ? (phase == 14 ?
		"Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;id:=\\x:Bool=>{first:=helper x;helper first;};" : phase == 15 ?
		"Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;id:=\\x:Bool=>helper (helper x);" :
		"Bool:=@{false:*;true:*;};Pair:=@{pair:Bool->Bool->*;};helper:=\\x:Bool=>x;id:=\\x:Bool=>Pair.pair (helper x) (helper x);") : phase >= 11 ? "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;id:=\\x:Bool=>helper x;" : phase == 10 ? "Bool:=@{false:*;true:*;};Box:=@{box:(v:Bool)->*;};"
		"id:=\\g:Box->Bool=>\\x:Bool=>g (Box.box x);" : phase == 9 ? "id:=\\A:@=>\\g:A->A=>\\x:A=>g x;" :
		phase < 2 ? "id:=\\A:#U0=>\\x:A=>x;" : phase < 6 ?
		"Bool:=@{false:*;true:*;};Box:=@{box:(v:Bool)->*;};id:=\\x:Box=>x @(s=>Bool) @box v=>v;" :
		"Point:=@\\A:@=>@\\x:A=>{point:(B:@)->(y:B)->* B y;};"
		"id:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>B) @point B y=>y;";
	struct ir_diagnostic d; assert(ir_module_read(&module, source, strlen(source), 0, NULL, &d));
	const struct ir_term *context = evaluate(&r, ir_elaboration_prove(&e.core, r.verifier.proof_empty_context));
	const struct ir_term *environment = e.core.empty;
	const struct ir_term *function = NULL;
	for (size_t i = 0; i < module.count; ++i) {
		function = infer(&r, &e, context, &environment, module.statements[i].term);
		if (phase >= 11) {
			const struct ir_term *named = ir_inferred_binding(&r.inferred, function,
				module.source.tokens[module.source.items[i].name].origin);
			assert(named); environment = ir_elaboration_binding(&e.core, environment, module.statements[i].term, named);
			assert(environment); function = named;
		}
	}
	function = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_value, 1, &function));
	const struct ir_term *origin = ir_declaration(&r.language);
	const struct ir_term *request = ir_elaboration_apply(&e.core, e.graph.ready, 4,
		(const struct ir_term *[]){context, environment, origin, function}); assert(request);
	if (phase == 38 || phase == 40) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		for (;;) {
			const struct ir_term *head, *fields[8], *active = active_plan(&e.graph, planning.term);
			if (phase == 38 && ir_spine(active, 5, &head, fields) && head == e.graph.probe_ready &&
				ir_conversion_normal(e.core.conversion, fields[4], NULL)) break;
			if (phase == 40 && ir_spine(active, 8, &head, fields) && head == e.graph.prepare &&
				fields[5] == r.datatypes.arguments_empty && ir_conversion_normal(e.core.conversion, fields[4], NULL)) break;
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		}
		request = planning.term;
	} else if (phase == 39) {
		/* The first ready step builds both projections, including the native
		 * case/IH descriptions, under every allocation failure. */
	} else if (phase >= 35) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (!expression_stage(&e.graph, planning.term, phase))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	} else if (phase >= 32) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (!witness_context_stage(&e.graph, planning.term, phase))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	} else if (phase >= 27) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (!recursive_stage(&e.graph, planning.term, phase))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	} else if (phase >= 23) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (phase == 23 ? !trace_leaf_stage(&e.graph, planning.term) : phase == 26 ? !finished_split(&e.graph, planning.term) : !context_stage(&e.graph, planning.term, phase == 25))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	} else if (phase == 1) {
		const struct ir_term *head, *parts[5];
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (!ir_spine(planning.term, 5, &head, parts) || head != e.graph.formed)
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		parts[4] = evaluate(&r, parts[4]);
		request = ir_elaboration_apply(&e.core, e.graph.formed, 5, parts); assert(request);
	} else if (phase >= 21) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (phase == 21 ? !active_stage(&e.graph, planning.term, e.graph.partial) : !partial_complete_stage(&e.graph, planning.term))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	} else if (phase >= 12 && phase < 20) {
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (phase == 19 ? !finished_split(&e.graph, planning.term) : phase == 18 ? !active_stage(&e.graph, planning.term, e.graph.trace_join) : phase >= 14 ? !trace_leaf_stage(&e.graph, planning.term) : phase == 12 ? !active_stage(&e.graph, planning.term, e.graph.helper) : !named_call_stage(&e.graph, planning.term))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	} else if (phase >= 2 && phase < 11) {
		const struct ir_term *target = phase >= 9 ? e.graph.scan : phase >= 6 ? (phase == 7 ? e.graph.join : e.graph.split) :
			(const struct ir_term *[]){e.graph.split, e.graph.join, e.graph.applied, e.graph.planned}[phase - 2];
		struct ir_compute planning;
		ir_compute_init(&planning, r.graph, r.verifier.computations, r.verifier.computation_count, request, IR_WEAK_HEAD);
		size_t steps = 0;
		while (phase >= 9 ? !active_call(&e.graph, planning.term) : phase == 8 ? !finished_split(&e.graph, planning.term) :
			!active_stage(&e.graph, planning.term, target))
			assert(++steps < 1000000 && ir_compute_advance(&planning, 1) == IR_COMPUTE_PENDING);
		request = planning.term;
	}
	/* The rejection probe interns labels and consumes arena space. Repeat
	 * it so nominal and injected runs start from the same state. */
	if (phase == 9) {
		const struct ir_term *head, *parts[9], *invalid = active_plan(&e.graph, request);
		assert(ir_spine(invalid, 9, &head, parts) && head == e.graph.scan);
		parts[2] = ir_application(r.graph, e.graph.node, e.graph.node);
		invalid = ir_elaboration_apply(&e.core, e.graph.scan, 9, parts);
		const struct ir_term *unchanged = invalid;
		assert(ir_compute_step(r.graph, r.verifier.computations, r.verifier.computation_count,
			invalid, IR_WEAK_HEAD, &unchanged) == -1 && unchanged == invalid);
	}
	const struct ir_term *output = request;
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	int status = ir_compute_step(r.graph, r.verifier.computations, r.verifier.computation_count,
		request, IR_WEAK_HEAD, &output);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) {
		assert(status == 1 && !failed);
		if (phase >= 14 && phase < 20 && phase != 17 && phase != 19) assert(active_stage(&e.graph, output, e.graph.node));
		if (phase == 20) {
			const struct ir_term *head, *a[4];
			assert(ir_spine(output, 4, &head, a) && head == e.graph.partial);
		}
		if (phase == 21) assert(active_stage(&e.graph, output, e.graph.partial_ready));
		if (phase == 22) assert(active_stage(&e.graph, output, e.graph.probe_ready));
		if (phase == 19) assert(active_stage(&e.graph, output, e.graph.trace_join));
		if (phase == 23) {
			assert(active_stage(&e.graph, output, e.graph.scan));
			assert(ir_free_occurs(output, e.graph.case_context->as.reference) == 1);
		}
		if (phase == 24 || phase == 25) assert(active_stage(&e.graph, output, e.graph.applied));
		if (phase == 26) assert(active_stage(&e.graph, output, e.graph.trace_join));

		if (phase == 17) {
			assert(active_stage(&e.graph, output, e.graph.scan));
			assert(ir_free_occurs(output, e.graph.trace_join->as.reference) == 1);
		}
		if (phase == 11 || phase >= 14) {
			const struct ir_term *schema, *witness;
			assert(ir_elaboration_graph_view(&e.graph, evaluate(&r, output), NULL, &schema, &witness));
			saved_native(&r, schema, witness, NULL);
			if (phase != 22) saved_work(&r, &e, request, phase >= 20 ? 2 : 0);
		}
	}
	else {
		if (status != -2 || !failed || output != request) fprintf(stderr,
			"fault phase=%zu after=%zu status=%d failed=%d unchanged=%d attempts=%zu\n",
			phase, after, status, failed, output == request, memory.attempts);
		assert(status == -2 && failed && output == request);
		assert(ir_compute_step(r.graph, r.verifier.computations, r.verifier.computation_count,
			request, IR_WEAK_HEAD, &output) == 1);
	}
	if (!check_result) goto done;
	const struct ir_term *result = evaluate(&r, output), *schema, *witness;
	assert(ir_elaboration_graph_view(&e.graph, result, NULL, &schema, &witness));
	struct ir_sequent judgement;
	assert(valid(&r, ir_inferred_claim(&r.inferred, schema), &judgement));
	assert(valid(&r, ir_inferred_claim(&r.inferred, witness), &judgement));
	if (phase >= 32 && after != SIZE_MAX) saved_native(&r, schema, witness, NULL);
done:
	ir_module_destroy(&module); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	return memory.attempts;
}

/* Exercise the common datatype operation with checked producers. Every run
 * starts from the same pre-allocation state, so interning cannot hide a fault. */
static size_t namespace_fault(size_t after)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_module module; ir_module_init(&module, &r.pi);
	const char *text = "Bool:=@{false:*;true:*;};id:=\\A:@=>\\x:A=>x;";
	struct ir_diagnostic d;
	assert(ir_module_read(&module, text, strlen(text), 0, NULL, &d));
	const struct ir_term *context = evaluate(&r, ir_elaboration_prove(&e.core, r.verifier.proof_empty_context));
	const struct ir_term *environment = e.core.empty, *boolean = NULL;
	for (size_t i = 0; i < module.count; ++i) {
		const struct ir_term *value = infer(&r, &e, context, &environment, module.statements[i].term);
		if (!i) boolean = value;
	}
	const struct ir_term *schema, *witness;
	generate(&r, &e, context, environment, ir_declaration(&r.language),
		ir_module_export(&module, "id", 2), &schema, &witness);
	schema = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_value, 1, &schema));
	struct ir_sequent producer, domain;
	assert(ir_inferred_view(&r.inferred, schema, NULL, &producer));
	const struct ir_term *head, *code[2];
	assert(ir_spine(producer.subject, 2, &head, code) && head == r.datatypes.code);
	boolean = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_domain, 1, &boolean));
	assert(ir_inferred_view(&r.inferred, boolean, NULL, &domain));
	const struct ir_term *prefix = ir_datatype_arguments_push(&r.datatypes, domain.subject, r.datatypes.arguments_empty);
	const struct ir_term *label = ir_language_resolve(&r.language, "constructor_label_v1_case0", 26);
	assert(prefix && label);
	struct ir_memory_scope memory; ir_memory_begin(&memory, after);
	const struct ir_term *candidate = ir_datatype_namespace_constructor(&r.data_compute, code[0], label, prefix);
	int failed = ir_memory_end(&memory);
	if (after == SIZE_MAX) assert(candidate && !failed);
	else {
		assert(!candidate && failed);
		candidate = ir_datatype_namespace_constructor(&r.data_compute, code[0], label, prefix);
		assert(candidate);
	}
	environment = ir_elaboration_binding(&e.core, environment, producer.subject, schema); assert(environment);
	const struct ir_term *checked = infer(&r, &e, context, &environment, candidate);
	assert(valid(&r, ir_inferred_claim(&r.inferred, checked), &domain));
	ir_module_destroy(&module); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	return memory.attempts;
}

/* Alpha-renaming an unused outer field may reuse an inner binder object.
 * A result reference then denotes the inner field, never the outer slot. */
static void namespace_shadowing(void)
{
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_module module; ir_module_init(&module, &r.pi);
	const char *text = "Bool:=@{false:*;true:*;};D:=@\\A:@=>@\\B:@=>{point:(unused:@)->(b:@)->* b b;};F:=\\unused:@=>&(\\b:@=>Bool);";
	struct ir_diagnostic d; assert(ir_module_read(&module, text, strlen(text), 0, NULL, &d));
	const struct ir_term *context = evaluate(&r, ir_elaboration_prove(&e.core, r.verifier.proof_empty_context));
	const struct ir_term *environment = e.core.empty, *boolean = NULL, *descriptor = NULL, *namespace_function = NULL;
	for (size_t i = 0; i < module.count; ++i) {
		const struct ir_term *value = infer(&r, &e, context, &environment, module.statements[i].term);
		if (!i) boolean = value;
		else if (i == 1) descriptor = value;
		else namespace_function = value;
	}
	descriptor = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_value, 1, &descriptor));
	struct ir_sequent producer, domain;
	assert(ir_inferred_view(&r.inferred, descriptor, NULL, &producer));
	const struct ir_term *head, *code[2], *seal, *bound, *signature, *schemas, *row, *rows, *label, *type, *tail, *first_domain;
	const struct ir_object *self, *unused, *inner;
	assert(ir_spine(producer.subject, 2, &head, code) && head == r.datatypes.code);
	assert(ir_datatype_family_view(&r.datatypes, code[0], &seal, &bound, &signature, &schemas));
	const struct ir_term *raw = ir_datatype_schema_rows(&r.datatypes, schemas);
	assert(raw && ir_datatype_schemas_view(&r.datatypes, raw, &row, &rows) && rows == r.datatypes.schemas_empty);
	assert(ir_datatype_schema_view(&r.datatypes, row, &label, &self, &type));
	assert(ir_pi_view(&r.pi, type, &first_domain, &unused, &tail) && ir_pi_view(&r.pi, tail, NULL, &inner, NULL));
	assert(ir_free_occurs(tail, unused) == 0);
	type = ir_pi_type(&r.pi, first_domain, inner, tail); assert(type);
	row = ir_datatype_schema(&r.datatypes, label, self, type); assert(row);
	rows = ir_datatype_schemas_push(&r.datatypes, row, r.datatypes.schemas_empty); assert(rows);
	const struct ir_term *captures;
	if (ir_datatype_captured_schemas_view(&r.datatypes, schemas, &captures, NULL)) rows = ir_datatype_captured_schemas(&r.datatypes, captures, rows);
	const struct ir_term *renamed = rows ? ir_datatype_family(&r.datatypes, seal, bound, signature, rows) : NULL;
	assert(renamed && ir_alpha_equal(code[0], renamed) == 1);
	struct ir_sequent replacement = producer;
	replacement.subject = ir_datatype_code(&r.datatypes, renamed, code[1]); assert(replacement.subject);
	const struct ir_term *claim = ir_proof(&r.verifier, r.verifier.proof_claim, 5,
		(const struct ir_term *[]){ir_inferred_claim(&r.inferred, descriptor), r.verifier.sorts[producer.kind],
			producer.context, replacement.subject, producer.classifier});
	assert(claim && valid(&r, claim, &domain));
	const struct ir_term *renamed_descriptor = ir_inferred_term(&r.inferred, claim, &replacement); assert(renamed_descriptor);
	boolean = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_domain, 1, &boolean));
	assert(ir_inferred_view(&r.inferred, boolean, NULL, &domain));
	const struct ir_term *prefix = ir_datatype_arguments_push(&r.datatypes, domain.subject, r.datatypes.arguments_empty); assert(prefix);
	const struct ir_term *left = ir_datatype_namespace_constructor(&r.data_compute, code[0], label, prefix);
	const struct ir_term *right = ir_datatype_namespace_constructor(&r.data_compute, renamed, label, prefix);
	assert(left && right && ir_alpha_equal(left, right) == 1);
	environment = ir_elaboration_binding(&e.core, environment, producer.subject, descriptor); assert(environment);
	environment = ir_elaboration_binding(&e.core, environment, replacement.subject, renamed_descriptor); assert(environment);
	infer(&r, &e, context, &environment, left); infer(&r, &e, context, &environment, right);
	/* The same protection applies to an unapplied namespace function. */
	namespace_function = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_value, 1, &namespace_function));
	struct ir_sequent function;
	assert(ir_inferred_view(&r.inferred, namespace_function, NULL, &function));
	const struct ir_term *outer, *outer_domain, *outer_body, *quoted, *inner_lambda;
	const struct ir_object *outer_key, *inner_key;
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_THUNK, function.subject, &outer));
	assert(ir_typed_lambda_view(&r.pi, outer, &outer_domain, &outer_key, &outer_body));
	assert(ir_cbpv_view(&r.cbpv, IR_CBPV_RETURN, outer_body, &quoted) && ir_cbpv_view(&r.cbpv, IR_CBPV_THUNK, quoted, &inner_lambda));
	assert(ir_typed_lambda_view(&r.pi, inner_lambda, NULL, &inner_key, NULL) && ir_free_occurs(outer_body, outer_key) == 0);
	outer = ir_typed_lambda(&r.pi, outer_domain, inner_key, outer_body); assert(outer);
	struct ir_sequent repeated = function;
	repeated.subject = ir_cbpv_apply(&r.cbpv, IR_CBPV_THUNK, 1, &outer);
	assert(repeated.subject && ir_alpha_equal(repeated.subject, function.subject) == 1);
	claim = ir_proof(&r.verifier, r.verifier.proof_claim, 5,
		(const struct ir_term *[]){ir_inferred_claim(&r.inferred, namespace_function), r.verifier.sorts[function.kind],
			function.context, repeated.subject, function.classifier});
	assert(claim && valid(&r, claim, &domain));
	const struct ir_term *repeated_descriptor = ir_inferred_term(&r.inferred, claim, &repeated); assert(repeated_descriptor);
	environment = ir_elaboration_binding(&e.core, environment, function.subject, namespace_function); assert(environment);
	environment = ir_elaboration_binding(&e.core, environment, repeated.subject, repeated_descriptor); assert(environment);
	const char false_name[] = "constructor_label_v1_false";
	label = ir_language_resolve(&r.language, false_name, sizeof(false_name) - 1); assert(label);
	left = ir_elaboration_apply(&e.core, r.datatypes.member, 2, (const struct ir_term *[]){function.subject, label});
	right = ir_elaboration_apply(&e.core, r.datatypes.member, 2, (const struct ir_term *[]){repeated.subject, label});
	assert(left && right);
	left = infer(&r, &e, context, &environment, left); right = infer(&r, &e, context, &environment, right);
	assert(ir_inferred_view(&r.inferred, left, NULL, &function) && ir_inferred_view(&r.inferred, right, NULL, &repeated));
	assert(ir_alpha_equal(function.subject, repeated.subject) == 1 && ir_alpha_equal(function.classifier, repeated.classifier) == 1);
	ir_module_destroy(&module); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
}

int main(int argc, char **argv)
{
	assert(argc == 1 || (argc == 3 && !strcmp(argv[1], "--fixture")));
	struct ir_runtime r; struct ir_elaborator e;
	assert(ir_runtime_init(&r) && ir_elaborator_init(&e, &r));
	struct ir_module source; ir_module_init(&source, &r.pi);
	const char *text = "Bool:=@{false:*;true:*;};id:=\\x:Bool=>x;constant:=\\x:Bool=>Bool.false;"
		"negate:=\\x:Bool=>x @(s=>Bool) @false=>Bool.true @true=>Bool.false;"
		"poly:=\\A:@=>\\x:A=>x;captured:=\\A:@=>\\x:A=>\\B:@=>\\y:B=>x;"
		"constant_poly:=\\A:@=>\\x:A=>Bool.false;keep:=\\f:Bool->Bool=>f;"
		"Box:=@{box:(v:Bool)->*;};unbox:=\\x:Box=>x @(s=>Bool) @box v=>v;"
		"Point:=@\\A:@=>@\\x:A=>{point:(B:@)->(y:B)->* B y;};"
		"project:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>B) @point B y=>y;"
		"apply:=\\A:@=>\\g:A->A=>\\x:A=>g x;";
	struct ir_diagnostic d;
	assert(ir_module_read(&source, text, strlen(text), 0, NULL, &d));
	const struct ir_term *context = evaluate(&r, ir_elaboration_prove(&e.core, r.verifier.proof_empty_context));
	const struct ir_term *environment = e.core.empty, *bool_descriptor = NULL;
	for (size_t i = 0; i < source.count; ++i) {
		const struct ir_term *descriptor = infer(&r, &e, context, &environment, source.statements[i].term);
		if (!i) bool_descriptor = descriptor;
	}
	const struct ir_term *id = ir_module_export(&source, "id", 2), *constant = ir_module_export(&source, "constant", 8);
	const struct ir_term *origin = ir_declaration(&r.language), *schema, *witness;
	const struct ir_term *result = generate(&r, &e, context, environment, origin, id, &schema, &witness);
	const struct ir_term *schema_again, *witness_again;
	generate(&r, &e, context, environment, origin, id, &schema_again, &witness_again);
	struct ir_sequent first, again;
	assert(ir_inferred_view(&r.inferred, schema, NULL, &first) && ir_inferred_view(&r.inferred, schema_again, NULL, &again));
	assert(ir_alpha_equal(first.subject, again.subject) == 1);
	generate(&r, &e, context, environment, ir_declaration(&r.language), id, &schema_again, &witness_again);
	assert(ir_inferred_view(&r.inferred, schema_again, NULL, &again));
	assert(ir_alpha_equal(first.subject, again.subject) == 0);
	struct ir_sequent theorem, foreign;
	assert(ir_inferred_view(&r.inferred, witness, NULL, &theorem) && ir_inferred_view(&r.inferred, witness_again, NULL, &foreign));
	const struct ir_term *certificate = ir_inferred_claim(&r.inferred, witness);
	const struct ir_term *forged = ir_proof(&r.verifier, r.verifier.proof_claim, 5,
		(const struct ir_term *[]){certificate, r.verifier.sorts[theorem.kind], theorem.context, theorem.subject, foreign.classifier});
	assert(forged && !valid(&r, forged, &again));
	assert(!valid(&r, result, &again));
	generate(&r, &e, context, environment, ir_declaration(&r.language), constant, &schema_again, &witness_again);
	saved_native(&r, schema, witness, argc == 3 ? argv[2] : NULL);
	saved_work(&r, &e, ir_elaboration_graph_request(&e.graph,
		ir_elaboration_prove(&e.core, r.verifier.proof_empty_context), environment, origin, id), 0);
	for (size_t i = 0; i < 7; ++i) {
		const char *name = (const char *[]){"poly", "captured", "keep", "negate", "unbox", "project", "apply"}[i];
		const struct ir_term *function = ir_module_export(&source, name, strlen(name));

		generate(&r, &e, context, environment, ir_declaration(&r.language), function, &schema_again, &witness_again);
		saved_native(&r, schema_again, witness_again, NULL);
		saved_work(&r, &e, ir_elaboration_graph_request(&e.graph, context, environment,
			ir_declaration(&r.language), function), i >= 3 && i < 6);
	}
	/* The opaque callable stays in the captured context, not an unchecked
	 * graph receipt. Its ordinary schema and eta witness are checked there. */
	const struct ir_term *bool_domain = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_domain, 1, &bool_descriptor));
	const struct ir_term *bool_type; assert(ir_inferred_view(&r.inferred, bool_domain, NULL, &again)); bool_type = again.subject;
	/* A checked alpha-equivalent classifier can reuse one binder object at
	 * successive scopes even when the implementation uses different objects.
	 * The inner domain sees the outer mapping, not the later shadowing one. */
	const struct ir_term *poly = infer(&r, &e, context, &environment, ir_module_export(&source, "constant_poly", 13));
	poly = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_value, 1, &poly));
	struct ir_sequent polymorphic; assert(ir_inferred_view(&r.inferred, poly, NULL, &polymorphic));
	const struct ir_object *shared = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *return_type = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.total, r.cbpv.empty_effects, bool_type});
	const struct ir_term *shadowed = ir_pi_type(&r.pi, ir_reference(r.graph, shared), shared, return_type);
	shadowed = ir_pi_type(&r.pi, ir_universe(&r.pi, "0"), shared, shadowed);
	polymorphic.classifier = ir_cbpv_apply(&r.cbpv, IR_CBPV_U, 1, &shadowed);
	const struct ir_term *claim = ir_proof(&r.verifier, r.verifier.proof_claim, 5,
		(const struct ir_term *[]){ir_inferred_claim(&r.inferred, poly), r.verifier.sorts[polymorphic.kind],
			polymorphic.context, polymorphic.subject, polymorphic.classifier});
	assert(claim && valid(&r, claim, &again));
	poly = ir_inferred_term(&r.inferred, claim, &polymorphic); assert(poly);
	const struct ir_term *shadow_environment = ir_elaboration_binding(&e.core, environment, polymorphic.subject, poly);
	generate(&r, &e, context, shadow_environment, ir_declaration(&r.language),
		polymorphic.subject, &schema_again, &witness_again);
	saved_native(&r, schema_again, witness_again, NULL);
	const struct ir_object *x = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *function_type = ir_pi_type(&r.pi, bool_type, x, bool_type);
	const struct ir_term *function_domain = infer(&r, &e, context, &environment, function_type);
	function_domain = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_domain, 1, &function_domain));
	const struct ir_object *f = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	const struct ir_term *variable = ir_reference(r.graph, f);
	const struct ir_term *extended = ir_elaboration_native(&e.core, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){context, function_domain, variable});
	extended = evaluate(&r, extended);
	generate(&r, &e, extended, environment, ir_declaration(&r.language), variable, &schema_again, &witness_again);
	const struct ir_term *partial = ir_cbpv_apply(&r.cbpv, IR_CBPV_F, 3,
		(const struct ir_term *[]){r.cbpv.unspecified, r.cbpv.empty_effects, bool_type});
	function_type = ir_pi_type(&r.pi, bool_type, x, partial);
	function_domain = infer(&r, &e, context, &environment, function_type);
	function_domain = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_domain, 1, &function_domain));
	const struct ir_object *p = ir_object_create(r.graph, IR_BINDER, NULL, NULL);
	variable = ir_reference(r.graph, p);
	extended = ir_elaboration_native(&e.core, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){context, function_domain, variable});
	extended = evaluate(&r, extended);
	reject(&r, &e, extended, environment, variable);
	/* A direct multi-argument telescope still requires its terminal F to be
	 * total/pure; the earlier Pi does not hide a partial computation. */
	function_type = ir_pi_type(&r.pi, bool_type, x, function_type);
	function_domain = infer(&r, &e, context, &environment, function_type);
	function_domain = evaluate(&r, ir_elaboration_apply(&e.core, e.core.as_domain, 1, &function_domain));
	p = ir_object_create(r.graph, IR_BINDER, NULL, NULL); variable = ir_reference(r.graph, p);
	extended = ir_elaboration_native(&e.core, r.verifier.proof_context_extend, 3,
		(const struct ir_term *[]){context, function_domain, variable});
	extended = evaluate(&r, extended); reject(&r, &e, extended, environment, variable);

	ir_module_destroy(&source); ir_elaborator_destroy(&e); assert(ir_runtime_destroy(&r));
	size_t faults[41];
	for (size_t phase = 0; phase < 41; ++phase) {
		faults[phase] = allocation_fault(SIZE_MAX, phase, 1);
		/* Every failure preserves the request and retries one common step.
		 * Large context probes additionally check complete native products at
		 * nominal/first/middle/last points, without repeating the full theorem
		 * for every transient allocation. Earlier exhaustive probes stay intact. */
		for (size_t i = 0; i < faults[phase]; ++i)
			allocation_fault(i, phase, phase < 32 || i == 0 || i == faults[phase] / 2 || i + 1 == faults[phase]);
	}
	namespace_shadowing();
	size_t namespace_attempts = namespace_fault(SIZE_MAX);
	for (size_t i = 0; i < namespace_attempts; ++i) namespace_fault(i);
	printf("namespace prefix: native candidate admission, alpha/shadow invariance and %zu allocation faults/retries passed\n", namespace_attempts);
	printf("recursive graph: %zu/%zu/%zu/%zu/%zu live-IH/recursive-call/witness-bind/witness-close/unused-IH allocation faults and retries passed\n",
		faults[27], faults[28], faults[29], faults[30], faults[31]);
	printf("witness context: %zu/%zu/%zu motive/refined-child/instantiation allocation faults and retries passed\n", faults[32], faults[33], faults[34]);
	printf("typed observation: %zu/%zu/%zu probe-publication/paired-projection/callee-resolution allocation faults and retries passed\n", faults[38], faults[39], faults[40]);
	printf("expression values: %zu/%zu/%zu delayed-code/computed-case/nested-case allocation faults and retries passed\n", faults[35], faults[36], faults[37]);
	printf("function graph: dependent leaf/opaque/indexed-case/call schemas and witnesses, native-only reload, source-free resume and %zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu/%zu alignment/witness/split/join/beta/formation/indexed-split/indexed-join/indexed-motive/call/constructor-call/named-projection/helper-join/named-row/sequential/nested/duplicate/prefix/continuation/residual-motive/partial-view/partial-apply/partial-result/context-capture/context-beta/context-resume/context-motive allocation faults passed; foreign proof, forged receipt, malformed call and partial callables rejected\n",
		faults[0], faults[1], faults[2], faults[3], faults[4], faults[5], faults[6], faults[7], faults[8], faults[9], faults[10], faults[11], faults[12], faults[13], faults[14], faults[15], faults[16], faults[17], faults[18], faults[19], faults[20], faults[21], faults[22], faults[23], faults[24], faults[25], faults[26]);
	return 0;
}
