#include "source_io.h"
#include "synthesis_source.h"
#include "iadt.h"
#include "syntax_io.h"
#include "dag.h"
#include "wire.h"
#include "derivation_io.h"
#include "declaration_io.h"
#include "retained_io.h"
#include "context_payload.h"
#include <string.h>
#include <stdlib.h>

static const char magic[8] = "APGSRC\106";
/* A source view accompanies the original image through the artifact boundary.
 * The underlying codec and its recomputation policy are shared with APGSRC70. */
static const char source_view_magic[8] = "APGSRCV1";
struct source_record {
	size_t ordinal;
	struct pg_source_view view;
};

enum environment_kind { ROOT, NAME, MODULE, NAMESPACE, IMPORTS, DEFINITIONS, BINDING, CONTEXT_BINDING, HANDLER_SCOPE, HANDLER_BINDING, GRAPH_BINDING };

struct environment {
	enum environment_kind kind;
	struct pg_token name;
	const struct pg_source_scope *parent, *target;
	const struct pg_syntax *syntax, *definitions;
	struct pg_synthesis_input rule;
	struct pg_synthesis_input producer;
	struct pg_synthesis_job *registration;
	const struct pg_object *binder;
	struct pg_handler_clause_input allocation;
	unsigned slot;
};

/* One physical transport for named wrappers; their typing rules stay distinct. */
struct callable_input {
	struct pg_synthesis_input left, right;
	const struct pg_object *reference;
	const struct pg_context *prefix, *fields;
	int allocated, operation;
};

static int callable_input(const struct pg_synthesis *synthesis, const struct pg_synthesis_job *job,
	struct callable_input *input)
{
	struct pg_constructor_input constructor;
	if (!pg_synthesis_constructor_input(synthesis, job, &constructor)) {
		*input = (struct callable_input){constructor.formation, constructor.parameters, constructor.constructor,
			constructor.prefix, constructor.fields, constructor.allocated, 0};
		return 0;
	}
	struct pg_operation_input operation;
	if (pg_synthesis_operation_input(synthesis, job, &operation)) return -1;
	*input = (struct callable_input){operation.payload, operation.response, operation.label,
		NULL, operation.allocation, operation.allocation != NULL, 1};
	return 0;
}

static int allocation_input(const struct pg_synthesis *synthesis, const struct pg_synthesis_job *job,
	const struct pg_context **prefix, const struct pg_context **end, const struct pg_object **reference)
{
	if (!pg_synthesis_member_allocation(synthesis, job, prefix, end)) {
		if (*prefix == *end) return -1;
		*reference = (*end)->binder;
		return 0;
	}
	struct callable_input input;
	if (callable_input(synthesis, job, &input)) return -1;
	*prefix = input.prefix; *end = input.fields; *reference = input.reference;
	return 0;
}

/* Borrow the producer's transport inputs. This is neither a retained snapshot
 * nor a result of checking; collection and encoding use the same projection. */
struct producer_input {
	const struct pg_source_scope *scope, *prepared;
	const struct pg_syntax *syntax, *definitions;
	const void *operands[2];
	const void *rule;
	struct callable_input callable;
	size_t arity;
	unsigned mode;
};

/* Transport borrows checked leaves directly. This scratch membership index
 * distinguishes references; it never creates a completed solver request. */
struct producer_collection {
	const struct pg_synthesis *synthesis;
	struct pg_dag checked;
};

static struct producer_input producer_input(struct producer_collection *c, const void *key)
{
	struct producer_input input = {0};
	if (pg_dag_find(&c->checked, key)) return (struct producer_input){.rule = key};
	const struct pg_synthesis *synthesis = c->synthesis;
	const struct pg_synthesis_job *job = key;
	const struct pg_source_scope *local = pg_synthesis_prepared_environment(job);
	struct pg_source_environment prepared;
	if (local && !pg_synthesis_environment_input(synthesis, local, &prepared) && prepared.definitions)
		input.prepared = local;
	input.arity = 2;
	enum pg_reduction_kind kind;
	int force;
	struct pg_synthesis_input operands[2];
	if (!callable_input(synthesis, job, &input.callable)) {
		operands[0] = input.callable.left;
		operands[1] = input.callable.right;
		input.mode = input.callable.operation ? 6 : 5;
	} else if (!pg_synthesis_normalization_input(synthesis, job,
		&operands[0], &operands[1], &kind, &force)) {
		const struct pg_evidence *checked = pg_synthesis_result(job);
		if (checked) {
			if (pg_dag_add(&c->checked, checked)) return input;
			return (struct producer_input){.rule = checked};
		}
		input.mode = (kind == PG_REDUCTION_NF ? 2 : 1) + (force ? 2 : 0);
	} else if (pg_synthesis_source_expect_input(synthesis, job, &input.scope, &operands[0], &operands[1])) {
		input.arity = 0;
		if (pg_synthesis_source_input(synthesis, job, &input.scope, &input.syntax) &&
			pg_synthesis_definition_input(synthesis, job, &input.scope, &input.definitions, &input.syntax))
			input.rule = job;
	}
	if (input.arity == 2) for (size_t i = 0; i < 2; ++i) {
		if (operands[i].checked) {
			if (pg_dag_add(&c->checked, operands[i].checked)) return input;
			input.operands[i] = operands[i].checked;
		} else input.operands[i] = operands[i].pending;
	}
	return input;
}

static const void *producer_key(void *owner, const void *key)
{
	struct producer_collection *c = owner;
	struct producer_input input = producer_input(c, key);
	if (c->checked.failed) return NULL;
	return input.rule && pg_dag_find(&c->checked, input.rule) ? input.rule : key;
}

static int environment(const struct pg_synthesis *synthesis, const struct pg_source_scope *scope,
	struct environment *output)
{
	struct pg_source_environment input;
	if (pg_synthesis_environment_input(synthesis, scope, &input)) return -1;
	*output = (struct environment){.parent = input.parent, .name = input.name};
	struct pg_handler_binding_input binding;
	int has_binding = pg_synthesis_handler_binding_input(synthesis, scope, &binding);
	if (has_binding < 0) return -1;
	if (has_binding) {
		output->kind = HANDLER_BINDING;
		output->target = binding.parent;
		output->syntax = binding.clause;
		output->definitions = binding.handler;
		output->producer.pending = pg_synthesis_pending(binding.allocation.operation);
		output->allocation = binding.allocation;
		output->slot = binding.slot;
		return 0;
	}
	if (input.handler) {
		output->kind = HANDLER_SCOPE; output->syntax = input.handler;
		return 0;
	}
	if (input.context.checked || input.context.pending) {
		output->kind = input.association == PG_SOURCE_GRAPH ? GRAPH_BINDING : CONTEXT_BINDING;
		output->rule = input.context;
		output->target = input.associated;
		return 0;
	}
	if (input.binding) {
		if (pg_synthesis_binding_input(synthesis, input.binding, &output->parent, &output->syntax, &output->binder)) return -1;
		output->kind = BINDING;
		return 0;
	}
	if (input.definitions) {
		output->kind = DEFINITIONS; output->definitions = input.definitions;
		output->registration = input.registration;
		return 0;
	}
	if (input.value.checked || input.value.pending) {
		output->kind = NAME;
		output->producer = input.value;
		return 0;
	}
	if (input.module) {
		output->kind = MODULE;
		output->producer.pending = pg_synthesis_pending(input.module);
		return 0;
	}
	if (input.exports) { output->kind = NAMESPACE; output->target = input.exports; }
	else if (input.imports) { output->kind = IMPORTS; output->target = input.imports; }
	else if (input.parent) return -1;
	return 0;
}

static int child(void *owner, const void *key, size_t index, const void **result)
{
	if (index == 2) return 0;
	struct environment input;
	const struct pg_synthesis *const *synthesis = owner;
	if (environment(*synthesis, key, &input)) return -1;
	*result = index ? input.target : input.parent;
	return *result ? 1 : 2;
}

static int producer_child(void *owner, const void *key, size_t index, const void **result)
{
	struct producer_collection *c = owner;
	struct producer_input input = producer_input(c, key);
	if (c->checked.failed) return -1;
	if (input.arity) {
		if (index >= input.arity) return 0;
		*result = input.operands[index];
		return *result ? 1 : -1;
	}
	if (input.rule) return 0;
	const struct pg_syntax_item *item;
	struct pg_synthesis_job *term;
	if (pg_synthesis_definition_entry(key, index, &item, &term) != 1) return 0;
	*result = term;
	return term ? 1 : 2;
}

static uint64_t id(const struct pg_dag *dag, const void *key)
{
	const struct pg_dag_node *node = pg_dag_find(dag, key);
	return node ? node->id : 0;
}

struct source_member {
	struct source_member *next;
	const struct pg_synthesis_job *declaration;
	size_t index;
	struct pg_constructor_allocation allocation;
};

struct source_match {
	struct source_match *next;
	const struct pg_match_allocation *input;
};

struct origin_collection {
	const struct pg_synthesis *synthesis;
	struct producer_collection *values;
	struct pg_dag *scopes, *syntax, *rules, *origins, *producers, *allocations, *bindings, *declarations;
	struct pg_dag objects, terms, contexts, references, environment_binders;
	struct pg_index candidates;
	struct pg_declaration_io *codec;
	const struct pg_dag_node *last_scope, *last_producer, *last_syntax, *last_object;
	struct source_member *members;
	size_t member_count;
	struct source_match *matches, **match_tail;
	size_t match_count, match_context_count, binding_reference_count;
};

static int index_scope_origin(void *owner, struct pg_synthesis_job *job);
static int index_source_references(struct origin_collection *c, const void *key);
static int index_environment_references(struct origin_collection *c, const void *key);
static int collect_candidates(struct origin_collection *c, const void *key);

static int collect_allocation(struct origin_collection *c, const struct pg_context *prefix,
	const struct pg_context *fields, const struct pg_object *constructor)
{
	if (pg_context_collect(&c->terms, &c->contexts, prefix) ||
		pg_context_collect(&c->terms, &c->contexts, fields)) return -1;
	return pg_dag_add(&c->terms, pg_reference(&c->rules->storage, constructor));
}

static int collect_member_use(struct origin_collection *c, const struct pg_synthesis_job *job,
	const struct pg_context *prefix, const struct pg_context *fields)
{
	if (id(c->allocations, job)) return 0;
	if (!fields || prefix == fields || pg_dag_add(c->origins, job) || pg_dag_add(c->allocations, job)) return -1;
	return collect_allocation(c, prefix, fields, fields->binder);
}

/* Drain newly discovered immutable inputs once, including edges from lexical
 * names to prepared producers and back to their defining scopes. */
static int collect_inputs(struct origin_collection *c)
{
	for (;;) {
		const struct pg_dag_node *producer = c->last_producer ? c->last_producer->next : c->producers->first;
		const struct pg_dag_node *scope_node = c->last_scope ? c->last_scope->next : c->scopes->first;
		if (!producer && !scope_node) return 0;
		for (; producer; c->last_producer = producer, producer = producer->next) {
			struct producer_input input = producer_input(c->values, producer->key);
			if (pg_dag_find(&c->values->checked, producer->key)) {
				if (pg_dag_add(c->rules, producer->key)) return -1;
				continue;
			}
			if (input.prepared && pg_dag_add(c->scopes, input.prepared)) return -1;
			const struct pg_source_scope *local = pg_synthesis_prepared_environment(producer->key);
			if (local && index_environment_references(c, local)) return -1;
			if (input.callable.reference) {
				if (pg_dag_add(c->allocations, producer->key)) return -1;
				if (collect_allocation(c, input.callable.prefix, input.callable.fields, input.callable.reference)) return -1;
			}
			if (input.scope && pg_dag_add(c->scopes, input.scope)) return -1;
			if (input.rule && pg_dag_add(c->rules, input.rule)) return -1;
			if (input.syntax) {
				if (pg_dag_add(c->syntax, input.syntax)) return -1;
				if (input.definitions && pg_dag_add(c->syntax, input.definitions)) return -1;
				const struct pg_context *prefix, *fields;
				if (!pg_synthesis_member_allocation(c->synthesis, producer->key, &prefix, &fields) && fields != prefix)
					if (collect_member_use(c, producer->key, prefix, fields)) return -1;
				if (!input.definitions && pg_syntax_constructors(input.syntax)) {
					for (size_t i = 0; i < pg_syntax_constructors(input.syntax)->item_count; ++i) {
						struct pg_constructor_allocation allocation;
						int available = pg_synthesis_declaration_member_input(c->synthesis, producer->key, i, &allocation);
						if (available < 0) return -1;
						if (!available) continue;
						struct source_member *member = pg_alloc(&c->rules->storage, sizeof(*member));
						if (!member || c->member_count == SIZE_MAX) return -1;
						*member = (struct source_member){c->members, producer->key, i, allocation};
						c->members = member; ++c->member_count;
						if (collect_allocation(c, allocation.prefix, allocation.fields, allocation.constructor)) return -1;
					}
				}
			}
		}
		/* Producer traversal can have appended the first scope. */
		scope_node = c->last_scope ? c->last_scope->next : c->scopes->first;
		for (; scope_node; c->last_scope = scope_node, scope_node = scope_node->next) {
			struct environment input;
			if (environment(c->synthesis, scope_node->key, &input)) return -1;
			size_t references = input.kind == HANDLER_BINDING ? 3 : input.kind == BINDING;
			if (references > SIZE_MAX - c->binding_reference_count) return -1;
			c->binding_reference_count += references;
			if (collect_candidates(c, scope_node->key)) return -1;
			if (index_environment_references(c, scope_node->key)) return -1;
			if (input.syntax && pg_dag_add(c->syntax, input.syntax)) return -1;
			if (input.definitions && pg_dag_add(c->syntax, input.definitions)) return -1;
			if (input.rule.checked && pg_dag_add(&c->values->checked, input.rule.checked)) return -1;
			const void *rule = input.rule.checked ? (const void *)input.rule.checked : input.rule.pending;
			if (rule && pg_dag_add(c->rules, rule)) return -1;
			if (input.producer.checked && pg_dag_add(&c->values->checked, input.producer.checked)) return -1;
			const void *producer = input.producer.checked ? (const void *)input.producer.checked : input.producer.pending;
			if (producer && pg_dag_add(c->producers, producer)) return -1;
			if (input.registration) {
				const struct pg_syntax_item *item;
				struct pg_synthesis_job *entry;
				for (size_t i = 0; pg_synthesis_definition_entry(input.registration, i, &item, &entry) == 1; ++i)
					if (entry && pg_dag_add(c->producers, entry)) return -1;
			}
			if (input.binder && pg_dag_add(&c->terms, pg_reference(&c->rules->storage, input.binder))) return -1;
			if (input.kind == HANDLER_BINDING) {
				const struct pg_object *binders[] = {input.allocation.payload, input.allocation.resume, input.allocation.response};
				for (size_t i = 0; i < 3; ++i)
					if (pg_dag_add(&c->terms, pg_reference(&c->rules->storage, binders[i]))) return -1;
			}
		}
	}
}

struct origin_candidate {
	struct origin_candidate *next;
	int (*resume)(struct origin_collection *, const void *);
	const void *input;
};

struct origin_dependency {
	struct pg_index_entry index;
	const void *key;
	struct origin_candidate *first;
};

static struct origin_dependency *origin_dependency(struct origin_collection *c, const void *key)
{
	for (struct pg_index_entry *entry = pg_index_candidates(&c->candidates, (uintptr_t)key); entry; entry = entry->next) {
		struct origin_dependency *dependency = (void *)entry;
		if (dependency->key == key) return dependency;
	}
	return NULL;
}

static int collect_binding(struct origin_collection *c, const void *key);
static int collect_origin(struct origin_collection *c, const void *key);

static int index_origin_reference(struct origin_collection *c, const void *key,
	int (*resume)(struct origin_collection *, const void *), const void *input)
{
	if (!key) return -1;
	const struct pg_dag_node *reached = pg_dag_find(&c->objects, key);
	if (reached && c->last_object && reached->id <= c->last_object->id)
		return resume(c, input);
	/* Distinct input edges may await the same syntax; no global rescan is needed. */
	struct origin_dependency *dependency = origin_dependency(c, key);
	if (!dependency) {
		dependency = pg_alloc(&c->objects.storage, sizeof(*dependency));
		if (!dependency) return -1;
		dependency->key = key;
		if (pg_index_insert(&c->candidates, &dependency->index, (uintptr_t)key)) return -1;
	}
	struct origin_candidate *candidate = pg_alloc(&c->objects.storage, sizeof(*candidate));
	if (!candidate) return -1;
	*candidate = (struct origin_candidate){dependency->first, resume, input};
	dependency->first = candidate;
	return 0;
}

static int index_origin(struct origin_collection *c, const void *key)
{
	const struct pg_synthesis_job *job = key;
	if (id(c->origins, job)) return 0;
	const struct pg_object *object = pg_synthesis_allocation_object(c->synthesis, job);
	if (!object) return 0;
	const struct pg_data_declaration *declaration = pg_data_declaration_view(object);
	if (declaration && index_origin_reference(c,
		pg_data_matcher(pg_data_declaration_layout(declaration)), collect_origin, job)) return -1;
	return index_origin_reference(c, object, collect_origin, job);
}

static int index_scope_origin(void *owner, struct pg_synthesis_job *job)
{
	struct origin_collection *c = owner;
	const struct pg_source_scope *scope;
	const struct pg_syntax *syntax;
	if (pg_synthesis_source_input(c->synthesis, job, &scope, &syntax)) return -1;
	const struct pg_dag_node *node = pg_dag_find(c->syntax, syntax);
	if (node && c->last_syntax && node->id <= c->last_syntax->id) return index_origin(c, job);
	/* Keep allocation discovery in syntax-frontier order, including inert saves. */
	return index_origin_reference(c, syntax, index_origin, job);
}

static int index_binding(void *owner, const struct pg_source_binding *input)
{
	struct origin_collection *c = owner;
	if (!input->syntax || id(c->syntax, input->syntax)) return collect_binding(c, input);
	/* The binder is reached first; wait for its source syntax, not Solve. */
	return index_origin_reference(c, input->syntax, collect_binding, input);
}

struct ordered_origin {
	struct pg_synthesis_job *job;
	uint64_t syntax;
};

struct source_reference_batch {
	struct origin_collection *collection;
	struct ordered_origin *items;
	size_t count, capacity;
	const struct pg_object *environment_binder;
};

static int append_source_reference(void *owner, struct pg_synthesis_job *job)
{
	struct source_reference_batch *batch = owner;
	if (id(batch->collection->origins, job)) return 0;
	const struct pg_source_scope *scope;
	const struct pg_syntax *syntax;
	if (pg_synthesis_source_input(batch->collection->synthesis, job, &scope, &syntax)) return -1;
	if (batch->count == batch->capacity) {
		size_t capacity = batch->capacity ? 2 * batch->capacity : 8;
		if (capacity < batch->capacity || capacity > SIZE_MAX / sizeof(*batch->items)) return -1;
		void *items = realloc(batch->items, capacity * sizeof(*batch->items));
		if (!items) return -1;
		batch->items = items;
		batch->capacity = capacity;
	}
	batch->items[batch->count++] = (struct ordered_origin){job, id(batch->collection->syntax, syntax)};
	return 0;
}

static int append_binding_reference(void *owner, const struct pg_source_binding *input)
{
	struct source_reference_batch *batch = owner;
	return index_binding(batch->collection, input);
}

static int compare_origin(const void *left, const void *right)
{
	const struct ordered_origin *a = left, *b = right;
	return (a->syntax > b->syntax) - (a->syntax < b->syntax);
}

static int index_environment(struct origin_collection *c, const void *key)
{
	struct pg_source_environment input;
	if (pg_synthesis_environment_input(c->synthesis, key, &input)) return -1;
	const struct pg_syntax *syntax = NULL;
	if (input.binding) {
		const struct pg_source_scope *parent;
		const struct pg_object *binder;
		if (pg_synthesis_binding_input(c->synthesis, input.binding, &parent, &syntax, &binder)) return -1;
		if (!id(c->syntax, syntax)) return index_origin_reference(c, syntax, index_environment, key);
	}
	return index_environment_references(c, key);
}

static int append_environment_reference(void *owner, const struct pg_source_scope *scope)
{
	return index_environment(owner, scope);
}

static int append_environment_binder(void *owner, const struct pg_object *binder)
{
	struct source_reference_batch *batch = owner;
	batch->environment_binder = binder;
	return 0;
}

static int index_source_references(struct origin_collection *c, const void *key)
{
	struct source_reference_batch batch = {.collection = c};
	int status = pg_synthesis_visit_source_references(c->synthesis, key,
		append_source_reference, append_binding_reference, append_environment_binder, &batch);
	if (!status && batch.count) {
		/* Late binder discovery must not serialize in hash/registration order.
		 * Unreached syntax is still staged by index_scope_origin. */
		qsort(batch.items, batch.count, sizeof(*batch.items), compare_origin);
		for (size_t i = 0; !status && i < batch.count; ++i)
			status = index_scope_origin(c, batch.items[i].job);
	}
	free(batch.items);
	if (!status && batch.environment_binder) {
		if (pg_dag_add(&c->environment_binders, batch.environment_binder)) return -1;
		/* New environments query reached binders themselves; do not revisit
		 * those pairs if callbacks extend the environment frontier. */
		const struct pg_dag_node *end = c->references.last;
		for (const struct pg_dag_node *scope = c->references.first; end && scope && scope->id <= end->id; scope = scope->next)
			if (pg_synthesis_visit_binding_environments(c->synthesis, scope->key,
				batch.environment_binder, append_environment_reference, c)) return -1;
	}
	return status;
}

static int index_environment_references(struct origin_collection *c, const void *key)
{
	/* Looking up references does not make this environment a saved root. */
	if (id(&c->references, key)) return 0;
	if (pg_dag_add(&c->references, key) || index_source_references(c, key)) return -1;
	const struct pg_dag_node *end = c->environment_binders.last;
	for (const struct pg_dag_node *node = c->environment_binders.first; end && node && node->id <= end->id; node = node->next)
		if (pg_synthesis_visit_binding_environments(c->synthesis,
			key, node->key, append_environment_reference, c)) return -1;
	return 0;
}

static int collect_binding(struct origin_collection *c, const void *key)
{
	const struct pg_source_binding *input = key;
	if (id(c->bindings, input)) return 0;
	if (input->syntax && !id(c->syntax, input->syntax)) return 0;
	size_t extra = input->constructor ? 2 : 1;
	if (extra > SIZE_MAX - c->binding_reference_count ||
		input->scope_count > SIZE_MAX - c->binding_reference_count - extra) return -1;
	if (pg_dag_add(c->bindings, input)) return -1;
	c->binding_reference_count += input->scope_count + extra;
	if (input->constructor && pg_dag_add(&c->terms, pg_reference(&c->rules->storage, input->constructor))) return -1;
	if (pg_dag_add(&c->terms, pg_reference(&c->rules->storage, input->binder))) return -1;
	struct pg_source_binding_cursor cursor = pg_synthesis_source_binding_scope(input);
	const struct pg_object *binder;
	for (size_t i = 0; i < input->scope_count; ++i)
		if (!pg_synthesis_source_binding_next(&cursor, &binder)
			|| pg_dag_add(&c->terms, pg_reference(&c->rules->storage, binder))) return -1;
	return 0;
}

struct member_address {
	struct origin_collection *collection;
	const struct pg_context *prefix;
	const struct pg_object *constructor;
	size_t slot;
	int found;
};

static int collect_member_address(void *owner, const struct pg_source_binding *input)
{
	struct member_address *address = owner;
	if (!input->constructor || input->slot != address->slot) return 0;
	if (address->constructor && input->constructor != address->constructor) return 0;
	const struct pg_context *prefix = address->prefix;
	struct pg_source_binding_cursor cursor = pg_synthesis_source_binding_scope(input);
	const struct pg_object *binder;
	for (size_t i = 0; i < input->scope_count; ++i) {
		if (!prefix || !pg_synthesis_source_binding_next(&cursor, &binder) || binder != prefix->binder) return 0;
		prefix = prefix->parent;
	}
	if (prefix) return 0;
	address->constructor = input->constructor;
	address->found = 1;
	return collect_binding(address->collection, input);
}

static int collect_member_addresses(struct origin_collection *c,
	const struct pg_context *prefix, const struct pg_context *fields)
{
	size_t count;
	if (pg_context_extension_size(fields, prefix, &count)) return -1;
	struct member_address address = {.collection = c, .prefix = prefix};
	for (size_t i = count; i; --i, fields = fields->parent) {
		address.slot = i - 1;
		address.found = 0;
		if (pg_synthesis_visit_source_references(c->synthesis, fields->binder,
			NULL, collect_member_address, NULL, &address)) return -1;
		if (!address.found) return 0;
	}
	return 1;
}

static int collect_origin(struct origin_collection *c, const void *key)
{
	const struct pg_synthesis_job *job = key;
	if (id(c->origins, job)) return 0;
	const struct pg_source_scope *scope;
	const struct pg_syntax *syntax;
	if (pg_synthesis_source_input(c->synthesis, job, &scope, &syntax)) return -1;
	/* Default constructor fields already have exact lexical addresses. Those
	 * addresses, not every Context proof using the constructor, restore them.
	 * Explicit producer roots and non-default allocations remain independent. */
	if (syntax->kind == PG_SYNTAX_QUALIFIED) {
		const struct pg_context *prefix, *fields;
		if (pg_synthesis_member_allocation(c->synthesis, job, &prefix, &fields)) return -1;
		int addressed = collect_member_addresses(c, prefix, fields);
		if (addressed) return addressed < 0 ? -1 : 0;
	}
	/* Inspect lexical descendants only after syntax and object reachability. */
	const struct pg_source_scope *parent = scope;
	while (!id(c->scopes, parent)) {
		struct pg_source_environment input;
		if (pg_synthesis_environment_input(c->synthesis, parent, &input)) return -1;
		const struct pg_syntax *site = input.handler ? input.handler : input.definitions;
		if (input.binding) {
			const struct pg_object *binder;
			if (pg_synthesis_binding_input(c->synthesis, input.binding, &input.parent, &site, &binder)) return -1;
		}
		if (!input.context.checked && !input.context.pending && (!site || !id(c->syntax, site))) {
			if (site && index_origin_reference(c, site, collect_origin, job)) return -1;
			return index_origin_reference(c, parent, collect_origin, job);
		}
		parent = input.parent;
		if (!parent) return 0;
	}
	if (pg_dag_add(c->scopes, scope) || pg_dag_add(c->origins, job) || pg_dag_add(c->producers, job)) return -1;
	if (syntax->kind == PG_SYNTAX_QUALIFIED) {
		const struct pg_context *prefix, *fields;
		if (pg_synthesis_member_allocation(c->synthesis, job, &prefix, &fields)) return -1;
		return collect_member_use(c, job, prefix, fields);
	}
	if (syntax->kind == PG_SYNTAX_ELIMINATION) {
		const struct pg_match_allocation *input = pg_synthesis_match_allocation(
			(struct pg_synthesis_input){.pending = pg_synthesis_pending((void *)job)}, &c->rules->storage);
		if (!input || c->match_count == SIZE_MAX || SIZE_MAX - c->match_context_count < 2 ||
			input->induction.count > (SIZE_MAX - c->match_context_count - 2) / 2) return -1;
		struct source_match *match = pg_alloc(&c->rules->storage, sizeof(*match));
		if (!match) return -1;
		match->input = input;
		*c->match_tail = match; c->match_tail = &match->next;
		++c->match_count;
		c->match_context_count += 2 + 2 * input->induction.count;
		const struct pg_induction_allocation *a = &input->induction;
		if (collect_allocation(c, input->prefix, input->motive, a->self)) return -1;
		if (pg_dag_add(&c->terms, pg_reference(&c->rules->storage, a->recursion)) ||
			pg_dag_add(&c->terms, pg_reference(&c->rules->storage, a->argument))) return -1;
		for (size_t i = 0; i < a->count; ++i)
			if (collect_allocation(c, input->branches[i], a->clauses[i], a->self)) return -1;
		return 0;
	}
	const struct pg_object *family = pg_synthesis_allocation_object(c->synthesis, job);
	if (!pg_data_declaration_view(family) || pg_dag_add(c->declarations, family)
		|| pg_dag_add(&c->terms, pg_reference(&c->rules->storage, family))) return -1;
	return 0;
}

static int collect_candidates(struct origin_collection *c, const void *key)
{
	struct origin_dependency *dependency = origin_dependency(c, key);
	if (!dependency) return 0;
	struct origin_candidate *first = dependency->first;
	dependency->first = NULL;
	/* Callbacks may grow/rehash the index; the detached waiter list is stable. */
	for (const struct origin_candidate *candidate = first; candidate; candidate = candidate->next)
		if (candidate->resume(c, candidate->input)) return -1;
	return 0;
}

static int retain_objects(struct origin_collection *c)
{
	if (collect_inputs(c)) return -1;
	for (;;) {
		for (const struct pg_dag_node *node = c->last_syntax ? c->last_syntax->next : c->syntax->first;
			node; c->last_syntax = node, node = node->next) {
			if (collect_candidates(c, node->key)) return -1;
		}
		for (const struct pg_dag_node *node = c->last_object ? c->last_object->next : c->objects.first;
			node; node = node->next) {
			c->last_object = node;
			if (index_source_references(c, node->key)) return -1;
			if (collect_candidates(c, node->key)) return -1;
		}
		if (collect_inputs(c)) return -1;
		if (c->last_object == c->objects.last && c->last_syntax == c->syntax->last) return 0;
	}
}

struct source_write {
	FILE *file;
	size_t count;
	const struct pg_synthesis_input *roots;
	struct origin_collection *collection;
	struct pg_effect_inference *effects;
	size_t semantic_producers;
	int (*continuation)(FILE *, const struct pg_graph_codec *, void *, void *);
	void *owner;
};

static int write_source_body(void *owner, const struct pg_derivation_view *view)
{
	const struct source_write *write = owner;
	struct origin_collection *collection = write->collection;
	const struct pg_synthesis *synthesis = collection->synthesis;
	struct pg_dag *allocations = collection->allocations, *scopes = collection->scopes;
	struct pg_dag *rules = collection->rules, *producers = collection->producers;
	struct pg_dag *origins = collection->origins, *syntax = collection->syntax;
	struct pg_dag *bindings = collection->bindings, *declarations = collection->declarations;
	struct producer_collection *values = collection->values;
	struct pg_declaration_io *codec = collection->codec;
	struct pg_effect_inference *effects = write->effects;
	FILE *file = write->file;
	size_t count = write->count, semantic_producers = write->semantic_producers;
	const struct pg_synthesis_input *roots = write->roots;
	int (*continuation)(FILE *, const struct pg_graph_codec *, void *, void *) = write->continuation;
	int status = -1;
	if (collection->member_count > SIZE_MAX - allocations->count) goto done;
	size_t allocation_count = allocations->count + collection->member_count;
	if (allocation_count > SIZE_MAX / (2 * sizeof(void *))) goto done;
	if (collection->binding_reference_count > SIZE_MAX - allocation_count) goto done;
	size_t reference_count = allocation_count + collection->binding_reference_count;
	if (collection->match_count > (SIZE_MAX - reference_count) / 3) goto done;
	reference_count += 3 * collection->match_count;
	if (declarations->count > SIZE_MAX - reference_count) goto done;
	reference_count += declarations->count;
	if (reference_count > SIZE_MAX / sizeof(void *) || collection->match_context_count > SIZE_MAX - 2 * allocation_count) goto done;
	size_t context_count = 2 * allocation_count + collection->match_context_count;
	if (context_count > SIZE_MAX / sizeof(void *)) goto done;
	const struct pg_context **contexts = pg_alloc(&rules->storage, context_count * sizeof(*contexts));
	const struct pg_term **references = pg_alloc(&rules->storage, reference_count * sizeof(*references));
	if (!contexts || !references) goto done;
	for (const struct pg_dag_node *node = allocations->first; node; node = node->next) {
		const struct pg_object *reference;
		if (allocation_input(synthesis, node->key,
			&contexts[2 * (node->id - 1)], &contexts[2 * (node->id - 1) + 1], &reference)) goto done;
		references[node->id - 1] = pg_reference(&rules->storage, reference);
	}
	size_t slot = allocations->count;
	for (const struct source_member *member = collection->members; member; member = member->next, ++slot) {
		contexts[2 * slot] = member->allocation.prefix;
		contexts[2 * slot + 1] = member->allocation.fields;
		references[slot] = pg_reference(&rules->storage, member->allocation.constructor);
	}
	for (const struct pg_dag_node *node = scopes->first; node; node = node->next) {
		struct environment input;
		if (environment(synthesis, node->key, &input)) goto done;
		if (input.kind == BINDING) references[slot++] = pg_reference(&rules->storage, input.binder);
		if (input.kind != HANDLER_BINDING) continue;
		const struct pg_object *binders[] = {input.allocation.payload, input.allocation.resume, input.allocation.response};
		for (size_t i = 0; i < 3; ++i) references[slot++] = pg_reference(&rules->storage, binders[i]);
	}
	for (const struct pg_dag_node *node = bindings->first; node; node = node->next) {
		const struct pg_source_binding *input = node->key;
		struct pg_source_binding_cursor cursor = pg_synthesis_source_binding_scope(input);
		const struct pg_object *binder;
		for (size_t i = 0; i < input->scope_count; ++i) {
			if (!pg_synthesis_source_binding_next(&cursor, &binder)) goto done;
			references[slot++] = pg_reference(&rules->storage, binder);
		}
		references[slot++] = pg_reference(&rules->storage, input->binder);
		if (input->constructor) references[slot++] = pg_reference(&rules->storage, input->constructor);
	}
	size_t context_slot = 2 * allocation_count;
	for (const struct source_match *match = collection->matches; match; match = match->next) {
		const struct pg_match_allocation *input = match->input;
		const struct pg_induction_allocation *a = &input->induction;
		contexts[context_slot++] = input->prefix;
		contexts[context_slot++] = input->motive;
		for (size_t j = 0; j < a->count; ++j) {
			contexts[context_slot++] = input->branches[j];
			contexts[context_slot++] = a->clauses[j];
		}
		references[slot++] = pg_reference(&rules->storage, a->self);
		references[slot++] = pg_reference(&rules->storage, a->recursion);
		references[slot++] = pg_reference(&rules->storage, a->argument);
	}
	for (const struct pg_dag_node *node = declarations->first; node; node = node->next)
		references[slot++] = pg_reference(&rules->storage, node->key);
	if (slot != reference_count || context_slot != context_count) goto done;
	struct pg_derivation_payload payload;
	if (pg_contexts_pack(&rules->storage, context_count, contexts, reference_count, references,
		&payload.metadata_count, &payload.metadata, &payload.count, &payload.terms)) goto done;
	size_t entry_count = 0;
	for (const struct pg_dag_node *node = scopes->first; node; node = node->next) {
		struct environment input;
		if (environment(synthesis, node->key, &input)) goto done;
		const struct pg_syntax_item *item;
		struct pg_synthesis_job *producer;
		for (size_t i = 0; pg_synthesis_definition_entry(input.registration, i, &item, &producer) == 1; ++i)
			if (producer) ++entry_count;
	}
	if (fwrite(magic, 1, 8, file) != 8 || pg_wire_write_u64(file, synthesis->definition_policy)
		|| pg_wire_write_u64(file, scopes->count) || pg_wire_write_u64(file, count)
		|| pg_wire_write_u64(file, origins->count) || pg_wire_write_u64(file, producers->count)
		|| pg_wire_write_u64(file, entry_count)) goto done;
	for (const struct pg_dag_node *node = scopes->first; node; node = node->next) {
		struct environment input;
		if (environment(synthesis, node->key, &input)) goto done;
		uint64_t words[] = {input.kind, id(scopes, input.parent), id(scopes, input.target),
			id(syntax, input.syntax), id(syntax, input.definitions), input.name.kind, input.name.length,
			(input.producer.checked || input.producer.pending) && input.kind != HANDLER_BINDING
				? id(producers, input.producer.checked ? (const void *)input.producer.checked : input.producer.pending)
				: id(rules, input.rule.checked ? (const void *)input.rule.checked : input.rule.pending),
			input.kind == HANDLER_BINDING ? id(producers, input.producer.pending) : 0, input.slot};
		for (size_t i = 0; i < 10; ++i) if (pg_wire_write_u64(file, words[i])) goto done;
		if (input.name.length && fwrite(input.name.text, 1, input.name.length, file) != input.name.length) goto done;
		if (input.registration) {
			struct pg_definition_frontier frontier;
			if (pg_synthesis_definition_frontier(synthesis, input.registration, &frontier)) goto done;
			if (pg_wire_write_u64(file, frontier.indexed) || pg_wire_write_u64(file, frontier.activated)
				|| pg_wire_write_u64(file, frontier.complete)
				|| pg_wire_write_u64(file, semantic_producers ? frontier.position : 0)) goto done;
		}
	}
	for (size_t i = 0; i < count; ++i) {
		struct pg_synthesis_input root = roots[i];
		if (pg_wire_write_u64(file, id(producers, root.checked ? (const void *)root.checked : root.pending))) goto done;
	}
	for (const struct pg_dag_node *node = producers->first; node; node = node->next) {
		struct producer_input input = producer_input(values, node->key);
		/* Without syntax, its wire slot carries the existing request mode. */
		uint64_t words[] = {id(scopes, input.scope), input.syntax ? id(syntax, input.syntax) : input.mode,
			input.callable.reference ? id(allocations, node->key) : id(syntax, input.definitions),
			input.callable.reference ? (uint64_t)input.callable.allocated : id(rules, input.rule),
			id(producers, input.operands[0]), id(producers, input.operands[1]), id(scopes, input.prepared)};
		for (size_t i = 0; i < 7; ++i) if (pg_wire_write_u64(file, words[i])) goto done;
		int complete = node->id <= semantic_producers &&
			(pg_dag_find(&values->checked, node->key) || pg_synthesis_saved_complete(synthesis, node->key));
		struct pg_synthesis_job *body = NULL;
		int started = semantic_producers && !pg_dag_find(&values->checked, node->key)
			&& !pg_synthesis_definition_body(synthesis, node->key, &body) && body;
		if (fputc(complete | (started ? 2 : 0), file) == EOF) goto done;
	}
	for (const struct pg_dag_node *node = scopes->first; node; node = node->next) {
		struct environment input;
		if (environment(synthesis, node->key, &input)) goto done;
		const struct pg_syntax_item *item;
		struct pg_synthesis_job *producer;
		for (size_t i = 0; pg_synthesis_definition_entry(input.registration, i, &item, &producer) == 1; ++i) {
			if (!producer) continue;
			if (pg_wire_write_u64(file, node->id) || pg_wire_write_u64(file, i)
				|| pg_wire_write_u64(file, id(producers, producer))) goto done;
		}
	}
	size_t match_id = 0;
	/* Match records are the ordered subset of origins, not another intern table. */
	for (const struct pg_dag_node *node = origins->first; node; node = node->next) {
		const struct pg_source_scope *scope;
		const struct pg_syntax *term;
		if (pg_synthesis_source_input(synthesis, node->key, &scope, &term)) goto done;
		uint64_t allocation = term->kind == PG_SYNTAX_QUALIFIED ? id(allocations, node->key)
			: term->kind == PG_SYNTAX_ELIMINATION ? ++match_id
			: id(declarations, pg_synthesis_allocation_object(synthesis, node->key));
		if (pg_wire_write_u64(file, id(scopes, scope)) || pg_wire_write_u64(file, id(syntax, term))
			|| pg_wire_write_u64(file, allocation)) goto done;
	}
	if (syntax->count > SIZE_MAX / sizeof(void *)) goto done;
	const struct pg_syntax **terms = pg_alloc(&syntax->storage, syntax->count * sizeof(*terms));
	if (!terms) goto done;
	for (const struct pg_dag_node *node = syntax->first; node; node = node->next) terms[node->id - 1] = node->key;
	if (pg_syntax_write(file, syntax->count, terms)) goto done;
	if (pg_wire_write_u64(file, bindings->count)) goto done;
	for (const struct pg_dag_node *node = bindings->first; node; node = node->next) {
		const struct pg_source_binding *input = node->key;
		if (pg_wire_write_u64(file, id(syntax, input->syntax)) || pg_wire_write_u64(file, input->scope_count)
			|| pg_wire_write_u64(file, input->slot)) goto done;
	}
	if (pg_wire_write_u64(file, collection->match_count)) goto done;
	for (const struct source_match *match = collection->matches; match; match = match->next)
		if (pg_wire_write_u64(file, match->input->induction.count)) goto done;
	if (pg_wire_write_u64(file, declarations->count)) goto done;
	if (pg_wire_write_u64(file, payload.metadata_count)) goto done;
	for (size_t i = 0; i < payload.metadata_count; ++i)
		if (pg_wire_write_u64(file, payload.metadata[i])) goto done;
	if (pg_wire_write_u64(file, collection->member_count)) goto done;
	for (const struct source_member *member = collection->members; member; member = member->next)
		if (pg_wire_write_u64(file, id(producers, member->declaration)) || pg_wire_write_u64(file, member->index)) goto done;
	if (producers->count > SIZE_MAX / sizeof(void *)) goto done;
	const struct pg_occurrence **semantic = pg_alloc(&rules->storage, producers->count * sizeof(*semantic));
	if (!semantic) goto done;
	for (const struct pg_dag_node *node = producers->first; node && node->id <= semantic_producers; node = node->next) {
		if (pg_dag_find(&values->checked, node->key)) semantic[node->id - 1] = pg_evidence_subject(node->key);
		else if (pg_synthesis_materialized(node->key, &semantic[node->id - 1]) < 0) goto done;
	}
	status = pg_retained_write_semantic_view(file, view, effects,
		payload.count, payload.terms, producers->count, semantic, &pg_declaration_graph_codec, codec,
		continuation, write->owner);
done:
	return status;
}

static int retain_dependencies(void *owner, const struct pg_derivation_input *input,
	const struct pg_effect_inference *work)
{
	struct origin_collection *c = ((const struct source_write *)owner)->collection;
	if (input) {
		if (pg_derivation_input_collect(&c->terms, &c->contexts, input)) return -1;
	} else if (pg_effect_inference_collect(work, &c->terms)) return -1;
	return retain_objects(c);
}

int pg_sources_write_with(FILE *file, const struct pg_synthesis *synthesis,
	size_t count, const struct pg_synthesis_input *roots, int materialized,
	int (*continuation)(FILE *, const struct pg_graph_codec *, void *, void *), void *owner)
{
	if (!file || !synthesis || (count && !roots)) return -1;
	if (materialized != 0 && materialized != 1) return -1;
	struct pg_dag scopes = {0}, syntax = {0}, rules = {0}, origins = {0}, producers = {0}, allocations = {0};
	struct pg_dag bindings = {0}, declarations = {0};
	struct pg_effect_inference effects = {0};
	struct pg_declaration_io codec = {0};
	struct producer_collection values = {.synthesis = synthesis};
	struct origin_collection collection = {.synthesis = synthesis, .scopes = &scopes,
		.values = &values,
		.syntax = &syntax, .rules = &rules, .origins = &origins, .producers = &producers,
		.allocations = &allocations, .bindings = &bindings,
		.declarations = &declarations, .codec = &codec};
	collection.match_tail = &collection.matches;
	int status = -1;
	/* Callbacks only inspect synthesis; no solver entry is invoked. */
	if (pg_dag_init(&scopes, child, &synthesis) || pg_dag_init(&syntax, pg_syntax_child, NULL)
		|| pg_dag_init(&values.checked, NULL, NULL)
		|| pg_dag_init(&producers, producer_child, &values)
		|| pg_dag_init(&rules, NULL, NULL) || pg_dag_init(&origins, NULL, NULL) || pg_dag_init(&allocations, NULL, NULL)
		|| pg_dag_init(&bindings, NULL, NULL)
		|| pg_dag_init(&declarations, NULL, NULL)
		|| pg_graph_init(&rules.storage)
		|| pg_dag_init(&collection.objects, NULL, NULL) || pg_dag_init(&collection.references, NULL, NULL)
		|| pg_dag_init(&collection.environment_binders, NULL, NULL)
		|| pg_index_init(&collection.candidates)
		|| pg_dag_init(&collection.contexts, pg_context_dependency, NULL)
		|| pg_effect_inference_init(&effects, &rules.storage)
		|| pg_declaration_io_init(&codec, synthesis->typing)) goto done;
	producers.key = producer_key;
	if (pg_graph_dependencies_init(&collection.terms, &collection.objects, &pg_declaration_graph_codec, &codec)) goto done;
	for (size_t i = 0; i < count; ++i) {
		if (!pg_synthesis_input_owned(synthesis, roots[i])) goto done;
		struct pg_synthesis_input root = roots[i];
		if (root.checked && pg_dag_add(&values.checked, root.checked)) goto done;
		if (pg_dag_add(&producers, root.checked ? (const void *)root.checked : root.pending)) goto done;
	}
	/* Source-origin discovery below recovers lexical allocations, not additional
	 * semantic exports. Its incidental worker results are not retention roots. */
	size_t semantic_producers = materialized ? producers.count : 0;
	for (const struct pg_dag_node *node = producers.first; node && node->id <= semantic_producers; node = node->next) {
		const struct pg_occurrence *subject = NULL;
		if (pg_dag_find(&values.checked, node->key)) subject = pg_evidence_subject(node->key);
		else if (pg_synthesis_materialized(node->key, &subject) < 0) goto done;
		if (subject && pg_dag_add(&collection.terms, subject->core)) goto done;
	}
	if (retain_objects(&collection)) goto done;
	struct source_write write = {file, count, roots, &collection, &effects, semantic_producers, continuation, owner};
	if (!pg_synthesis_export_rule_closure(synthesis, &rules, &values.checked, &rules.storage, &effects, 1,
		retain_dependencies, &write, write_source_body)) status = 0;
done:
	pg_dag_destroy(&collection.contexts);
	pg_dag_destroy(&collection.references);
	pg_dag_destroy(&collection.environment_binders);
	pg_index_destroy(&collection.candidates); pg_dag_destroy(&collection.terms); pg_dag_destroy(&collection.objects);
	pg_declaration_io_destroy(&codec);
	pg_effect_inference_destroy(&effects); pg_dag_destroy(&rules); pg_dag_destroy(&origins);
	pg_dag_destroy(&bindings); pg_dag_destroy(&declarations);
	pg_dag_destroy(&syntax); pg_dag_destroy(&scopes); pg_dag_destroy(&producers); pg_dag_destroy(&allocations);
	pg_dag_destroy(&values.checked);
	return status;
}

int pg_sources_write(FILE *file, const struct pg_synthesis *synthesis,
	size_t count, const struct pg_synthesis_input *roots)
{
	return pg_sources_write_with(file, synthesis, count, roots, 1, NULL, NULL);
}

int pg_sources_write_inputs(FILE *file, const struct pg_synthesis *synthesis,
	size_t count, const struct pg_synthesis_input *roots)
{
	return pg_sources_write_with(file, synthesis, count, roots, 0, NULL, NULL);
}

struct record {
	uint64_t kind, parent, target, syntax, definitions, rule;
	struct pg_token name;
	uint64_t operation, slot;
	size_t allocation;
	uint64_t indexed, activated, complete, position;
};

struct restore_node { size_t index; int scope; };
struct restore_order {
	const struct record *records;
	const uint64_t *ids;
	struct restore_node *nodes;
	size_t scopes, producers;
};

static int restore_child(void *owner, const void *key, size_t index, const void **result)
{
	if (index == 4) return 0;
	const struct restore_order *order = owner;
	const struct restore_node *node = key;
	uint64_t dependency;
	int scope;
	if (node->scope) {
		if (index == 3) return 0;
		const struct record *r = &order->records[node->index];
		scope = index < 2;
		dependency = index == 0 ? r->parent : index == 1 ? r->target
			: (r->kind == NAME || r->kind == MODULE) ? r->rule : r->operation;
	} else {
		const uint64_t *r = &order->ids[7 * node->index];
		scope = index == 0 || index == 3;
		dependency = r[index ? index + 3 : 0];
	}
	if (!dependency) return 2;
	if (dependency > (scope ? order->scopes : order->producers)) return -1;
	*result = &order->nodes[(scope ? 0 : order->scopes) + (size_t)dependency - 1];
	return 1;
}

struct pg_program *pg_sources_read(FILE *file, size_t limit,
	size_t *count, struct pg_synthesis_job *const **roots)
{
	return pg_sources_read_with(file, limit, count, roots, NULL, NULL);
}

static struct pg_program *read_source_body(FILE *file, size_t limit,
	size_t *count, struct pg_synthesis_job *const **roots,
	int (*continuation)(FILE *, struct pg_typing *, size_t, size_t, const struct pg_graph_codec *, void *, void *),
	void *owner)
{
	uint64_t policy, n, nr, no, np, ne;
	if (pg_wire_read_u64(file, &policy) || policy > PG_DEFINITION_EXPLICIT_THUNK) return NULL;
	if (pg_wire_read_u64(file, &n) || pg_wire_read_u64(file, &nr) || pg_wire_read_u64(file, &no)
		|| pg_wire_read_u64(file, &np) || pg_wire_read_u64(file, &ne)) return NULL;
	if (n > limit || nr > limit - n) return NULL;
	if (no > (limit - n - nr) / 3) return NULL;
	if (np > (limit - n - nr - 3 * no) / 8) return NULL;
	if (ne > (limit - n - nr - 3 * no - 8 * np) / 3) return NULL;
	struct pg_program *program = pg_program_allocate_empty((enum pg_definition_policy)policy);
	if (!program) return NULL;
	struct pg_declaration_io codec = {0};
	struct pg_dag order = {0};
	struct restore_order dependencies = {0};
	if (pg_declaration_io_init(&codec, &program->typing)) goto fail;
	if (pg_dag_init(&order, restore_child, &dependencies)) goto fail;
	struct pg_graph *graph = &program->graph;
	/* Wire tables live only through restoration; referenced objects and roots do not. */
	struct pg_graph *scratch = &order.storage;
	struct record *records = pg_wire_array(scratch, n, sizeof(*records));
	const struct pg_source_scope **scopes = pg_wire_array(scratch, n, sizeof(*scopes));
	uint64_t *ids = pg_wire_array(scratch, np, 7 * sizeof(*ids));
	unsigned char *complete = pg_wire_array(scratch, np, sizeof(*complete));
	uint64_t *selections = pg_wire_array(scratch, nr, sizeof(*selections));
	uint64_t *origin_ids = pg_wire_array(scratch, no, 3 * sizeof(*origin_ids));
	uint64_t *entries = pg_wire_array(scratch, ne, 3 * sizeof(*entries));
	struct pg_synthesis_job **jobs = pg_wire_array(graph, nr, sizeof(*jobs));
	struct pg_synthesis_job **producers = pg_wire_array(scratch, np, sizeof(*producers));
	if (!records || !scopes || !ids || !complete || !jobs || !origin_ids || !selections || !producers || !entries) goto fail;
	size_t remaining = limit - (size_t)n - (size_t)nr - 3 * (size_t)no - 8 * (size_t)np - 3 * (size_t)ne;
	size_t binding_reference_count = 0;
	for (size_t i = 0; i < n; ++i) {
		uint64_t w[10];
		for (size_t j = 0; j < 10; ++j) if (pg_wire_read_u64(file, &w[j])) goto fail;
		if (w[0] > GRAPH_BINDING || w[1] > i || w[2] > i || w[5] > PG_TOKEN_ERROR || w[6] > remaining) goto fail;
		if (w[0] != HANDLER_BINDING && (w[8] || w[9])) goto fail;
		if (w[0] == HANDLER_BINDING && (!w[8] || w[8] > np || w[9] > 1)) goto fail;
		char *name = pg_alloc(graph, (size_t)w[6]);
		if (!name || fread(name, 1, (size_t)w[6], file) != w[6]) goto fail;
		remaining -= (size_t)w[6];
		records[i] = (struct record){w[0], w[1], w[2], w[3], w[4], w[7],
			{.kind = w[5], .text = name, .length = w[6], .text_length = w[6]}, w[8], w[9], binding_reference_count, 0, 0, 0, 0};
		if (w[0] == DEFINITIONS) {
			struct record *r = &records[i];
			if (remaining < 4 || pg_wire_read_u64(file, &r->indexed)
				|| pg_wire_read_u64(file, &r->activated) || pg_wire_read_u64(file, &r->complete)
				|| pg_wire_read_u64(file, &r->position)) goto fail;
			if (r->indexed > limit || r->activated > r->indexed || r->complete > 1
				|| r->position > r->activated || (r->position && !r->complete)) goto fail;
			remaining -= 4;
		}
		size_t extra = w[0] == HANDLER_BINDING ? 3 : w[0] == BINDING;
		if (extra > SIZE_MAX - binding_reference_count) goto fail;
		binding_reference_count += extra;
	}
	for (size_t i = 0; i < nr; ++i)
		if (pg_wire_read_u64(file, &selections[i]) || !selections[i] || selections[i] > np) goto fail;
	for (size_t i = 0; i < np; ++i) {
		for (size_t j = 0; j < 7; ++j) if (pg_wire_read_u64(file, &ids[7 * i + j])) goto fail;
		int flag = fgetc(file);
		if (flag < 0 || flag > 3) goto fail;
		complete[i] = (unsigned char)flag;
	}
	for (size_t i = 0; i < 3 * ne; ++i) if (pg_wire_read_u64(file, &entries[i])) goto fail;
	for (size_t i = 0; i < 3 * no; ++i) if (pg_wire_read_u64(file, &origin_ids[i])) goto fail;
	size_t nt;
	const struct pg_syntax *const *terms;
	if (pg_syntax_read(file, graph, limit, &nt, &terms) || pg_syntax_validate(nt, terms)) goto fail;
	uint64_t source_binding_count;
	if (pg_wire_read_u64(file, &source_binding_count) || source_binding_count > limit / 3
		|| source_binding_count > SIZE_MAX / (3 * sizeof(uint64_t))) goto fail;
	uint64_t *source_bindings = pg_alloc(scratch, 3 * (size_t)source_binding_count * sizeof(*source_bindings));
	if (!source_bindings) goto fail;
	size_t source_reference_count = 0;
	for (size_t i = 0; i < source_binding_count; ++i) {
		uint64_t *words = &source_bindings[3 * i];
		for (size_t j = 0; j < 3; ++j) if (pg_wire_read_u64(file, &words[j])) goto fail;
		size_t extra = words[0] ? 1 : 2;
		if (words[0] > nt || extra > limit - source_reference_count || words[2] > SIZE_MAX) goto fail;
		if (words[1] > limit - source_reference_count - extra) goto fail;
		source_reference_count += (size_t)words[1] + extra;
	}
	uint64_t match_count;
	if (pg_wire_read_u64(file, &match_count) || match_count > limit / 3 || match_count > SIZE_MAX / sizeof(void *)) goto fail;
	struct pg_match_allocation **matches = pg_alloc(scratch, (size_t)match_count * sizeof(*matches));
	if (!matches) goto fail;
	size_t match_context_count = 0;
	for (size_t i = 0; i < match_count; ++i) {
		uint64_t branches;
		if (pg_wire_read_u64(file, &branches) || limit - match_context_count < 2 ||
			branches > (limit - match_context_count - 2) / 2 ||
			branches > (SIZE_MAX - sizeof(**matches)) / (2 * sizeof(void *))) goto fail;
		matches[i] = pg_alloc(scratch, sizeof(**matches) + 2 * (size_t)branches * sizeof(void *));
		if (!matches[i]) goto fail;
		matches[i]->induction.count = (size_t)branches;
		match_context_count += 2 + 2 * (size_t)branches;
	}
	uint64_t declaration_count;
	if (pg_wire_read_u64(file, &declaration_count) || declaration_count > limit || declaration_count > SIZE_MAX) goto fail;
	uint64_t metadata_count;
	if (pg_wire_read_u64(file, &metadata_count) || metadata_count > limit
		|| metadata_count > SIZE_MAX / sizeof(uint64_t)) goto fail;
	uint64_t *metadata = pg_alloc(scratch, (size_t)metadata_count * sizeof(*metadata));
	if (!metadata) goto fail;
	for (size_t i = 0; i < metadata_count; ++i) if (pg_wire_read_u64(file, &metadata[i])) goto fail;
	uint64_t member_count;
	if (pg_wire_read_u64(file, &member_count) || member_count > limit || member_count > SIZE_MAX / (2 * sizeof(uint64_t))) goto fail;
	uint64_t *members = pg_alloc(scratch, 2 * (size_t)member_count * sizeof(*members));
	if (!members) goto fail;
	for (size_t i = 0; i < 2 * member_count; ++i) if (pg_wire_read_u64(file, &members[i])) goto fail;
	size_t nd;
	size_t input_count = 0;
	const struct pg_term *const *input_terms;
	const struct pg_derivation_input *const *derivations;
	size_t semantic_count = 0;
	const struct pg_occurrence *const *semantic = NULL;
	if (pg_retained_read_semantic_with(file, &program->typing, scratch, limit, limit, &program->imported_effects,
		&pg_declaration_graph_codec, &codec, &nd, &derivations, &input_count, &input_terms,
		&semantic_count, &semantic, continuation, owner)) goto fail;
	if (semantic_count != np) goto fail;
	size_t context_count, reference_count;
	const struct pg_context *const *contexts;
	const struct pg_term *const *references;
	if (pg_contexts_unpack(&program->typing, (size_t)metadata_count, metadata, input_count, input_terms,
		&context_count, &contexts, &reference_count, &references)) goto fail;
	if (source_reference_count > reference_count) goto fail;
	if (binding_reference_count > reference_count - source_reference_count) goto fail;
	size_t allocation_count = reference_count - source_reference_count - binding_reference_count;
	if (declaration_count > allocation_count) goto fail;
	allocation_count -= (size_t)declaration_count;
	if (match_count > allocation_count / 3) goto fail;
	allocation_count -= 3 * (size_t)match_count;
	if (member_count > allocation_count || allocation_count - member_count > np
		|| match_context_count > context_count || allocation_count > SIZE_MAX / 2 ||
		context_count - match_context_count != 2 * allocation_count) goto fail;
	size_t context_slot = 2 * allocation_count;
	size_t declaration_slot = reference_count - (size_t)declaration_count;
	size_t match_slot = declaration_slot - 3 * (size_t)match_count;
	for (size_t i = 0; i < match_count; ++i) {
		struct pg_match_allocation *input = matches[i];
		input->prefix = contexts[context_slot++];
		input->motive = contexts[context_slot++];
		const struct pg_context **clauses = input->branches + input->induction.count;
		for (size_t j = 0; j < input->induction.count; ++j) {
			input->branches[j] = contexts[context_slot++];
			clauses[j] = contexts[context_slot++];
		}
		input->induction.clauses = clauses;
		for (size_t j = 0; j < 3; ++j)
			if (references[match_slot + j]->kind != PG_REFERENCE) goto fail;
		input->induction.self = references[match_slot++]->as.reference;
		input->induction.recursion = references[match_slot++]->as.reference;
		input->induction.argument = references[match_slot++]->as.reference;
	}
	size_t use_count = allocation_count - (size_t)member_count;
	size_t source_offset = allocation_count + binding_reference_count;
	if (source_reference_count > SIZE_MAX / sizeof(void *)) goto fail;
	const struct pg_object **binding_objects = pg_alloc(scratch, source_reference_count * sizeof(*binding_objects));
	if (!binding_objects) goto fail;
	for (size_t i = 0; i < source_reference_count; ++i) {
		const struct pg_term *term = references[source_offset + i];
		if (term->kind != PG_REFERENCE) goto fail;
		binding_objects[i] = term->as.reference;
	}
	source_offset = 0;
	for (size_t i = 0; i < source_binding_count; ++i) {
		const uint64_t *words = &source_bindings[3 * i];
		struct pg_source_binding input = {words[0] ? terms[words[0] - 1] : NULL, (size_t)words[1], (size_t)words[2],
			binding_objects + source_offset, binding_objects[source_offset + words[1]],
			words[0] ? NULL : binding_objects[source_offset + words[1] + 1]};
		if (!pg_synthesis_source_binding(&program->synthesis, &input)) goto fail;
		source_offset += input.scope_count + (input.constructor ? 2 : 1);
	}
	if (fgetc(file) != EOF || ferror(file)) goto fail;
	struct pg_synthesis_job **rules = pg_wire_array(scratch, nd, sizeof(*rules));
	if (!rules) goto fail;
	pg_effect_inference_seal(&program->imported_effects);
	if (pg_synthesis_import_rules(&program->synthesis, nd, derivations, &program->imported_effects, rules)) goto fail;
	dependencies = (struct restore_order){records, ids, NULL, (size_t)n, (size_t)np};
	struct restore_node *nodes = pg_wire_array(&order.storage, n + np, sizeof(*nodes));
	if (!nodes) goto fail;
	dependencies.nodes = nodes;
	for (size_t i = 0; i < n + np; ++i)
		nodes[i] = (struct restore_node){i < n ? i : i - (size_t)n, i < n};
	for (size_t i = 0; i < n + np; ++i) if (pg_dag_add(&order, &nodes[i])) goto fail;
	for (const struct pg_dag_node *entry = order.first; entry; entry = entry->next) {
		const struct restore_node *node = entry->key;
		size_t i = node->index;
		if (!node->scope) {
			uint64_t scope = ids[7 * i], syntax = ids[7 * i + 1], definitions = ids[7 * i + 2], rule = ids[7 * i + 3];
			uint64_t left = ids[7 * i + 4], right = ids[7 * i + 5], prepared = ids[7 * i + 6];
			if (!scope && (syntax == 5 || syntax == 6)) {
				if (!left || left > i || !right || right > i || !definitions || definitions > use_count || rule > 1) goto fail;
				const struct pg_term *reference = references[definitions - 1];
				if (reference->kind != PG_REFERENCE) goto fail;
				const struct pg_context *prefix = contexts[2 * (definitions - 1)], *fields = contexts[2 * (definitions - 1) + 1];
				if (!rule && (prefix || fields)) goto fail;
				if (syntax == 6) {
					if (prefix) goto fail;
					producers[i] = rule ? pg_synthesis_operation_at(&program->synthesis, reference->as.reference,
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[left - 1])},
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[right - 1])}, fields)
						: pg_synthesis_operation_request(&program->synthesis, reference->as.reference,
							(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[left - 1])},
							(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[right - 1])});
				} else {
					if (rule && !pg_synthesis_constructor_scope_at(&program->synthesis,
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[left - 1])}, reference->as.reference, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[right - 1])}, prefix, fields)) goto fail;
					producers[i] = pg_synthesis_constructor_value(&program->synthesis,
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[left - 1])}, reference->as.reference, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[right - 1])});
				}
			} else if (left || right) {
				if (!left || left > i || !right || right > i || definitions || rule) goto fail;
				if (!scope) {
					if (syntax < 1 || syntax > 4) goto fail;
					enum pg_reduction_kind kind = syntax % 2 ? PG_REDUCTION_WHNF : PG_REDUCTION_NF;
					producers[i] = pg_synthesis_reduction_request(&program->synthesis,
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[left - 1])},
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[right - 1])}, kind, syntax > 2);
				} else {
					if (scope > n || syntax) goto fail;
					producers[i] = pg_synthesis_source_expect(&program->synthesis, scopes[scope - 1],
						(struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[left - 1])}, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producers[right - 1])});
				}
			} else if (rule) {
				if (rule > nd || scope || syntax || definitions) goto fail;
				producers[i] = rules[rule - 1];
			} else {
				if (!scope || scope > n || !syntax || syntax > nt || definitions > nt) goto fail;
				producers[i] = definitions ? pg_synthesis_definition_request(&program->synthesis,
					scopes[scope - 1], terms[definitions - 1], terms[syntax - 1])
					: pg_synthesis_request(&program->synthesis, scopes[scope - 1], terms[syntax - 1]);
			}
			if (!producers[i]) goto fail;
			if (prepared) {
				if (records[prepared - 1].kind != DEFINITIONS) goto fail;
				if (!pg_synthesis_prepared_environment(producers[i]))
					if (!pg_synthesis_prepare_module(&program->synthesis, producers[i])) goto fail;
				if (pg_synthesis_prepared_environment(producers[i]) != scopes[prepared - 1]) goto fail;
			}
			continue;
		}
		const struct record *r = &records[i];
		if (r->syntax > nt || r->definitions > nt) goto fail;
		const struct pg_source_scope *parent = r->parent ? scopes[r->parent - 1] : NULL;
		const struct pg_source_scope *target = r->target ? scopes[r->target - 1] : NULL;
		struct pg_synthesis *s = &program->synthesis;
		if (r->kind == HANDLER_BINDING) {
			if (!parent || !target || !r->syntax || !r->definitions || r->rule) goto fail;
			const struct pg_term *const *binders = &references[allocation_count + r->allocation];
			for (size_t j = 0; j < 3; ++j)
				if (binders[j]->kind != PG_REFERENCE || binders[j]->as.reference->kind != PG_BINDER) goto fail;
			struct pg_handler_binding_input input = {.parent = target, .handler = terms[r->definitions - 1],
				.clause = terms[r->syntax - 1], .slot = (unsigned)r->slot,
				.allocation = {producers[r->operation - 1], binders[0]->as.reference,
					binders[1]->as.reference, binders[2]->as.reference}};
			scopes[i] = pg_synthesis_restore_handler_binding(s, &input);
			struct pg_source_environment restored;
			if (!scopes[i] || pg_synthesis_environment_input(s, scopes[i], &restored)) goto fail;
			if (restored.parent != parent || restored.name.kind != r->name.kind || restored.name.length != r->name.length) goto fail;
			if (r->name.length && memcmp(restored.name.text, r->name.text, r->name.length)) goto fail;
			continue;
		}
		if (r->kind == HANDLER_SCOPE) {
			if (!parent || target || !r->syntax || r->rule || r->definitions || r->name.kind || r->name.length) goto fail;
			scopes[i] = pg_synthesis_handler_scope(s, parent, terms[r->syntax - 1]);
			if (!scopes[i]) goto fail;
			continue;
		}
		if (r->kind == CONTEXT_BINDING || r->kind == GRAPH_BINDING) {
			if (!parent || !r->rule || r->rule > nd || r->syntax || r->definitions) goto fail;
			const struct pg_derivation_input *input = derivations[r->rule - 1];
			if (!input->parameters.binder) goto fail;
			if (input->rule != PG_CONTEXT_EXTEND && input->rule != PG_CONTEXT_FAMILY_EXTEND) goto fail;
			if (r->kind == GRAPH_BINDING && !target) goto fail;
			if (target) {
				if (input->rule != PG_CONTEXT_EXTEND) goto fail;
				struct pg_source_environment field;
				if (r->name.kind || r->name.length || pg_synthesis_environment_input(s, target, &field)) goto fail;
				scopes[i] = r->kind == GRAPH_BINDING
					? pg_synthesis_bind_graph(s, parent, field.binder, input->parameters.binder, (struct pg_synthesis_input){.pending = pg_synthesis_pending(rules[r->rule - 1])})
					: pg_synthesis_bind_hypothesis(s, parent, field.binder, input->parameters.binder, (struct pg_synthesis_input){.pending = pg_synthesis_pending(rules[r->rule - 1])});
			} else scopes[i] = pg_synthesis_bind(s, parent, r->name,
				input->parameters.binder, (struct pg_synthesis_input){.pending = pg_synthesis_pending(rules[r->rule - 1])});
			if (!scopes[i]) goto fail;
			continue;
		}
		if (r->kind == BINDING) {
			if (!parent || target || !r->syntax || r->rule || r->definitions || r->name.kind || r->name.length) goto fail;
			const struct pg_term *binder = references[allocation_count + r->allocation];
			if (binder->kind != PG_REFERENCE) goto fail;
			scopes[i] = pg_synthesis_binding_scope(pg_synthesis_binding_at(s, parent,
				terms[r->syntax - 1], binder->as.reference));
			if (!scopes[i]) goto fail;
			continue;
		}
		if (r->kind == NAME || r->kind == MODULE) {
			if (!r->rule || r->rule > np || !parent || target || r->syntax || r->definitions) goto fail;
			struct pg_synthesis_job *producer = producers[r->rule - 1];
			scopes[i] = r->kind == NAME ? pg_synthesis_name(s, parent, r->name, (struct pg_synthesis_input){.pending = pg_synthesis_pending(producer)})
				: pg_synthesis_module_namespace(s, parent, r->name, producer);
			if (!scopes[i]) goto fail;
			continue;
		}
		if (r->rule) goto fail;
		if (r->kind == ROOT) {
			if (parent || target || r->syntax || r->definitions || r->name.kind || r->name.length) goto fail;
			scopes[i] = pg_synthesis_root(s);
			continue;
		}
		if (r->kind == DEFINITIONS) {
			if (!parent || target || r->syntax || !r->definitions || r->name.kind || r->name.length) goto fail;
			scopes[i] = pg_synthesis_definition_scope(s, parent, terms[r->definitions - 1]);
			if (!scopes[i]) goto fail;
			continue;
		}
		if (!parent || !target) goto fail;
		if (r->syntax || r->definitions) goto fail;
		if (r->kind == IMPORTS) {
			if (r->name.kind || r->name.length) goto fail;
			scopes[i] = pg_synthesis_import_scope(s, parent, target);
		} else scopes[i] = pg_synthesis_namespace(s, parent, r->name, target);
		if (!scopes[i]) goto fail;
	}
	for (size_t i = 0; i < ne; ++i) {
		uint64_t scope = entries[3 * i], index = entries[3 * i + 1], producer = entries[3 * i + 2];
		if (!scope || scope > n || !producer || producer > np || index > SIZE_MAX) goto fail;
		if (records[scope - 1].kind != DEFINITIONS) goto fail;
		if (i && (entries[3 * (i - 1)] > scope ||
			(entries[3 * (i - 1)] == scope && entries[3 * (i - 1) + 1] >= index))) goto fail;
		struct pg_source_environment input;
		if (pg_synthesis_environment_input(&program->synthesis, scopes[scope - 1], &input)) goto fail;
		if (pg_synthesis_retain_definition_input(&program->synthesis, input.registration,
			(size_t)index, producers[producer - 1])) goto fail;
	}
	/* Lexical parents precede children, including unexported namespaces. Restore
	 * only committed name links; source bodies and typed results remain pending. */
	for (size_t i = 0; i < n; ++i) {
		const struct record *r = &records[i];
		if (r->kind != DEFINITIONS) continue;
		struct pg_source_environment input;
		struct pg_definition_frontier frontier;
		if (pg_synthesis_environment_input(&program->synthesis, scopes[i], &input)) goto fail;
		if (pg_synthesis_definition_frontier(&program->synthesis, input.registration, &frontier)) goto fail;
		frontier.indexed = (size_t)r->indexed;
		frontier.activated = (size_t)r->activated;
		frontier.complete = (int)r->complete;
		frontier.position = (size_t)r->position;
		if (pg_synthesis_definition_resume(&program->synthesis, input.registration, &frontier)) goto fail;
	}
	/* A started definition already identifies its body by the lexical request
	 * key. Reconnect that ordinary owner without importing any checked status.
	 * Module traversal and all child checks still run through normal Solve. */
	for (size_t i = 0; i < np; ++i) {
		if (!(complete[i] & 2)) continue;
		const struct pg_source_scope *scope;
		const struct pg_syntax *definitions, *syntax;
		if (pg_synthesis_definition_input(&program->synthesis, producers[i], &scope, &definitions, &syntax)) goto fail;
		scope = pg_synthesis_prepared_environment(producers[i]);
		if (!scope) goto fail;
		struct pg_synthesis_job *body = pg_synthesis_request(&program->synthesis, scope, syntax);
		if (!body || pg_synthesis_definition_resume_body(&program->synthesis, producers[i], body)) goto fail;
	}
	for (size_t i = 0; i < no; ++i) {
		uint64_t scope = origin_ids[3 * i], syntax = origin_ids[3 * i + 1], rule = origin_ids[3 * i + 2];
		if (!scope || scope > n || !syntax || syntax > nt || !rule) goto fail;
		const struct pg_syntax *site = terms[syntax - 1];
		if (site->kind == PG_SYNTAX_QUALIFIED) {
			if (rule > use_count) goto fail;
			const struct pg_context *prefix = contexts[2 * (rule - 1)], *fields = contexts[2 * (rule - 1) + 1];
			const struct pg_term *reference = references[rule - 1];
			if (!fields || prefix == fields || reference->kind != PG_REFERENCE || reference->as.reference != fields->binder) goto fail;
			if (!pg_synthesis_member_at(&program->synthesis, scopes[scope - 1], site, prefix, fields)) goto fail;
			continue;
		}
		if (site->kind == PG_SYNTAX_ELIMINATION) {
			if (rule > match_count || !pg_synthesis_restore_elimination(&program->synthesis,
				scopes[scope - 1], site, matches[rule - 1])) goto fail;
		} else {
			if (site->kind != PG_SYNTAX_DECLARATION || rule > declaration_count) goto fail;
			const struct pg_term *reference = references[declaration_slot + rule - 1];
			if (reference->kind != PG_REFERENCE) goto fail;
			const struct pg_data_declaration *declaration = pg_data_declaration_view(reference->as.reference);
			if (!declaration || !pg_synthesis_declaration_at(&program->synthesis,
				scopes[scope - 1], site, declaration)) goto fail;
		}
	}
	for (size_t i = 0; i < member_count; ++i) {
		uint64_t producer = members[2 * i], index = members[2 * i + 1];
		if (!producer || producer > np || index > SIZE_MAX) goto fail;
		size_t slot = use_count + i;
		if (references[slot]->kind != PG_REFERENCE) goto fail;
		struct pg_constructor_allocation allocation = {
			references[slot]->as.reference, contexts[2 * slot], contexts[2 * slot + 1]};
		if (pg_synthesis_declaration_member_at(&program->synthesis, producers[producer - 1], (size_t)index, &allocation)) goto fail;
	}
	for (size_t i = 0; i < semantic_count; ++i) {
		if (semantic[i] && pg_synthesis_import_materialized(&program->synthesis, producers[i], semantic[i])) goto fail;
		if ((complete[i] & 1) && pg_synthesis_import_completion(&program->synthesis, producers[i])) goto fail;
	}
	for (size_t i = 0; i < nr; ++i) jobs[i] = producers[selections[i] - 1];
	program->root = nr ? jobs[0] : NULL;
	*count = (size_t)nr; *roots = jobs;
	pg_declaration_io_destroy(&codec);
	pg_dag_destroy(&order);
	return program;
fail:
	pg_dag_destroy(&order);
	pg_declaration_io_destroy(&codec);
	pg_program_destroy(program);
	return NULL;
}

struct pg_program *pg_sources_read_with(FILE *file, size_t limit,
	size_t *count, struct pg_synthesis_job *const **roots,
	int (*continuation)(FILE *, struct pg_typing *, size_t, size_t, const struct pg_graph_codec *, void *, void *),
	void *owner)
{
	char header[sizeof(magic)];
	if (!file || !count || !roots || fread(header, 1, sizeof(header), file) != sizeof(header)) return NULL;
	if (!memcmp(header, magic, sizeof(header)))
		return read_source_body(file, limit, count, roots, continuation, owner);
	if (memcmp(header, source_view_magic, sizeof(header))) return NULL;
	uint64_t records;
	if (pg_wire_read_u64(file, &records) || !records || records > limit ||
		records > SIZE_MAX / sizeof(struct source_record)) return NULL;
	long position = ftell(file);
	if (position < 0 || fseek(file, 0, SEEK_END)) return NULL;
	long end = ftell(file);
	if (end < position || fseek(file, position, SEEK_SET)) return NULL;
	// Bound the record array by actual bytes before allocating it.
	if (records > (uint64_t)(end - position) / (3 * sizeof(uint64_t))) return NULL;
	struct source_record *views = calloc((size_t)records, sizeof(*views));
	if (!views) return NULL;
	struct pg_program *program = NULL;
	size_t decoded_count = 0;
	struct pg_synthesis_job *const *decoded_roots = NULL;
	for (size_t i = 0; i < records; ++i) {
		uint64_t ordinal, flags, length;
		if (pg_wire_read_u64(file, &ordinal) || ordinal >= limit ||
			(i && ordinal <= views[i - 1].ordinal) || pg_wire_read_u64(file, &flags) || flags > 1 ||
			pg_wire_read_u64(file, &length) || length > SIZE_MAX) goto done;
		position = ftell(file);
		if (position < 0 || position > end || length > (uint64_t)(end - position)) goto done;
		char *text = malloc(length ? (size_t)length : 1);
		if (!text) goto done;
		views[i] = (struct source_record){(size_t)ordinal, {text, (size_t)length, (int)flags}};
		if (fread(text, 1, (size_t)length, file) != length) goto done;
	}
	if (fread(header, 1, sizeof(header), file) != sizeof(header) || memcmp(header, magic, sizeof(header))) goto done;
	program = read_source_body(file, limit, &decoded_count, &decoded_roots, continuation, owner);
	if (!program) goto done;
	for (size_t i = 0; i < records; ++i) {
		if (views[i].ordinal < decoded_count &&
			!pg_program_restore_source_view(program, decoded_roots[views[i].ordinal], views[i].view)) continue;
		pg_program_destroy(program);
		program = NULL;
		goto done;
	}
	*count = decoded_count;
	*roots = decoded_roots;
done:
	for (size_t i = 0; i < records; ++i) free((void *)views[i].view.text);
	free(views);
	return program;
}

static int write_source_views(FILE *file, const struct pg_program *program, size_t count,
	const struct pg_synthesis_input *roots)
{
	struct pg_source_view view;
	size_t records = 0;
	for (size_t i = 0; i < count; ++i)
		if (pg_program_source_view(program, pg_pending_job(roots[i].pending), &view)) ++records;
	if (!records) return 0;
	if (fwrite(source_view_magic, 1, sizeof(source_view_magic), file) != sizeof(source_view_magic) ||
		pg_wire_write_u64(file, records)) return -1;
	for (size_t i = 0; i < count; ++i) {
		if (!pg_program_source_view(program, pg_pending_job(roots[i].pending), &view)) continue;
		if (pg_wire_write_u64(file, i) || pg_wire_write_u64(file, view.legacy_intrinsic_dot) ||
			pg_wire_write_u64(file, view.length) || fwrite(view.text, 1, view.length, file) != view.length) return -1;
	}
	return 0;
}

int pg_sources_write_program(FILE *file, const struct pg_program *program, size_t count,
	const struct pg_synthesis_input *roots, int materialized)
{
	if (!file || !program || (count && !roots) || write_source_views(file, program, count, roots)) return -1;
	return materialized ? pg_sources_write(file, &program->synthesis, count, roots)
		: pg_sources_write_inputs(file, &program->synthesis, count, roots);
}
