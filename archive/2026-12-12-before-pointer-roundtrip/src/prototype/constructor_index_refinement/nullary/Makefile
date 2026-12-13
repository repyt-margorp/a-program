NULLARY_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(NULLARY_DIR)../Makefile
ELABORATION_SOURCES := $(filter-out $(CONSTRUCTOR_INDEX_DIR)elaboration_match_refine.c,$(ELABORATION_SOURCES)) $(NULLARY_DIR)elaboration_match_refine.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(NULLARY_DIR)compile.c
$(BUILD)/ir-compile $(BUILD)/compile_fault $(BUILD)/pending-profile: $(NULLARY_DIR)compile.c $(NULLARY_DIR)elaboration_match_refine.c
