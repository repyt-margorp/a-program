#include "stage_symbols.h"
#include "declaration.h"

static const char symbol_owners[IR_STAGE_DOMAIN_COUNT];
static const char *const names[] = {
#define IR_STAGE_SYMBOL(identifier, domain, name) name,
#include "stage_symbols.def"
#undef IR_STAGE_SYMBOL
};
static const enum ir_stage_domain domains[] = {
#define IR_STAGE_SYMBOL(identifier, domain, name) domain,
#include "stage_symbols.def"
#undef IR_STAGE_SYMBOL
};

const void *ir_stage_owner(enum ir_stage_domain domain)
{
	return (unsigned)domain < IR_STAGE_DOMAIN_COUNT ? &symbol_owners[domain] : NULL;
}

const struct ir_term *ir_stage_symbol(struct ir_language *language, enum ir_stage_symbol symbol)
{
	if ((unsigned)symbol >= IR_STAGE_SYMBOL_COUNT) return NULL;
	return ir_language_intrinsic(language, names[symbol], ir_stage_owner(domains[symbol]));
}

const struct ir_term *ir_stage_graph_origin(struct ir_language *language)
{
	/* One ordinary named declaration for the opaque callable graph family.
	 * Its argument value remains in the checked family captures. This is inert
	 * vocabulary, not a formation proof or graph theorem. */
	static const char name[] = "opaque_function_graph_origin_v1";
	const struct ir_term *origin = ir_namespace_find(&language->intrinsics, name, sizeof(name) - 1);
	if (!origin) {
		origin = ir_declaration(language);
		if (!origin || !ir_language_register(language, name, origin)) return NULL;
	}
	return ir_declaration_view(origin) ? origin : NULL;
}

int ir_stage_symbols_init(struct ir_language *language)
{
	for (size_t i = 0; i < IR_STAGE_SYMBOL_COUNT; ++i)
		if (!ir_stage_symbol(language, (enum ir_stage_symbol)i)) return 0;
	return ir_stage_graph_origin(language) != NULL;
}
