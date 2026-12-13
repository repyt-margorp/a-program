SELF_DEPENDENT_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(SELF_DEPENDENT_DIR)../nullary/Makefile
ELABORATION_SOURCES := $(filter-out $(NULLARY_DIR)elaboration_match_refine.c $(CONSTRUCTOR_INDEX_DIR)elaboration_match_index.c,$(ELABORATION_SOURCES)) $(SELF_DEPENDENT_DIR)elaboration_match_refine.c $(SELF_DEPENDENT_DIR)elaboration_match_index.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(SELF_DEPENDENT_DIR)compile.c
$(BUILD)/ir-compile $(BUILD)/compile_fault $(BUILD)/pending-profile: $(SELF_DEPENDENT_DIR)compile.c $(SELF_DEPENDENT_DIR)elaboration_match_refine.c $(SELF_DEPENDENT_DIR)elaboration_match_index.c $(SELF_DEPENDENT_DIR)index_context.h
