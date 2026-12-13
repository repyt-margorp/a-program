CONSTRUCTOR_INDEX_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
BUILD ?= $(abspath $(CONSTRUCTOR_INDEX_DIR)../../../build/prototype/constructor-index)
include $(CONSTRUCTOR_INDEX_DIR)../../Makefile
ELABORATION_SOURCES := $(filter-out $(ROOT)elaboration_match.c $(ROOT)elaboration_match_hint.c $(ROOT)elaboration_match_refine.c $(ROOT)elaboration_match_index.c,$(ELABORATION_SOURCES)) $(CONSTRUCTOR_INDEX_DIR)elaboration_match.c $(CONSTRUCTOR_INDEX_DIR)elaboration_match_hint.c $(CONSTRUCTOR_INDEX_DIR)elaboration_match_refine.c $(CONSTRUCTOR_INDEX_DIR)elaboration_match_index.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(CONSTRUCTOR_INDEX_DIR)compile.c
.DEFAULT_GOAL := all
$(BUILD)/ir-compile $(BUILD)/compile_fault: $(addprefix $(CONSTRUCTOR_INDEX_DIR),compile.c elaboration_match.c elaboration_match_hint.c elaboration_match_refine.c elaboration_match_index.c index_default.h observed_hint.h)

$(BUILD)/builder_fault: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(CONSTRUCTOR_INDEX_DIR)builder_fault.c $(wildcard $(CONSTRUCTOR_INDEX_DIR)*.h)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(CONSTRUCTOR_INDEX_DIR)builder_fault.c -Wl,--wrap=ir_elaboration_match_refine_reduce,--wrap=ir_elaboration_match_hint_reduce -o $@

$(BUILD)/pending-profile: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(CONSTRUCTOR_INDEX_DIR)../pending_profile/main.c $(wildcard $(CONSTRUCTOR_INDEX_DIR)*.h)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(CONSTRUCTOR_INDEX_DIR)../pending_profile/main.c -Wl,--wrap=ir_alpha_equal,--wrap=ir_alpha_equal_many,--wrap=ir_substitute,--wrap=ir_proof_find,--wrap=ir_elaboration_pi_codomain,--wrap=ir_elaboration_datatype_schemas_request -o $@
