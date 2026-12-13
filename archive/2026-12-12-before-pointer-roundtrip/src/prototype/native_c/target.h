#ifndef __NATIVE_C_TARGET_H__
#define __NATIVE_C_TARGET_H__

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

struct nt_run;
struct nt_env;
struct nt_lazy;
struct nt_allocation;
struct nt_value;

/* Target values and code pointers only; no Core/type/certificate graph. */
enum nt_kind { NT_FUNCTION, NT_RETURN, NT_THUNK, NT_DATA, NT_TOKEN };
struct nt_value {
	enum nt_kind kind;
	union {
		struct {
			struct nt_value *(*call)(struct nt_run *, void *, struct nt_lazy *);
			void *environment;
		} function;
		struct nt_lazy *suspended;
		struct { size_t family, label, count; struct nt_lazy **fields; } data;
		size_t token;
	} as;
};
struct nt_lazy {
	struct nt_value *(*code)(struct nt_run *, struct nt_env *);
	struct nt_env *environment;
	struct nt_value *value;
	int state;
};
struct nt_env { struct nt_env *parent; size_t binder; struct nt_lazy *value; };
struct nt_run { struct nt_allocation *allocations; size_t count, fail_after; int status; };
struct nt_profile { size_t list_family, nil, cons, nat_family, zero, succ; };

void nt_init(struct nt_run *, size_t fail_after);
void nt_destroy(struct nt_run *);
void nt_fail(struct nt_run *, int status);
void *nt_allocate(struct nt_run *, size_t bytes);
struct nt_lazy *nt_delay(struct nt_run *, struct nt_value *(*)(struct nt_run *, struct nt_env *), struct nt_env *);
struct nt_lazy *nt_immediate(struct nt_run *, struct nt_value *);
struct nt_value *nt_evaluate(struct nt_run *, struct nt_lazy *);
struct nt_env *nt_extend(struct nt_run *, struct nt_env *, size_t binder, struct nt_lazy *);
struct nt_value *nt_lookup(struct nt_run *, struct nt_env *, size_t binder);
struct nt_value *nt_function(struct nt_run *, struct nt_value *(*)(struct nt_run *, void *, struct nt_lazy *), void *);
struct nt_value *nt_apply(struct nt_run *, struct nt_value *, struct nt_lazy *);
struct nt_value *nt_return(struct nt_run *, struct nt_lazy *);
struct nt_value *nt_thunk(struct nt_run *, struct nt_lazy *);
struct nt_value *nt_force(struct nt_run *, struct nt_value *);
struct nt_value *nt_extract(struct nt_run *, struct nt_value *);
struct nt_value *nt_bind(struct nt_run *, struct nt_lazy *, struct nt_lazy *);
struct nt_value *nt_data(struct nt_run *, size_t family, size_t label, size_t count, struct nt_lazy *const *fields);
struct nt_value *nt_constructor(struct nt_run *, size_t family, size_t label, size_t arity);
struct nt_value *nt_token(struct nt_run *, size_t token);
/* The explicit numeric ABI constructs/reads the selected nominal declarations.
 * It performs no sorting; generated functions own the entire computation. */
struct nt_lazy *nt_read_list(struct nt_run *, const struct nt_profile *, int argc, char **argv);
int nt_write_list(struct nt_run *, const struct nt_profile *, struct nt_value *, FILE *);

#endif
