TYPED_CONTEXT_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(TYPED_CONTEXT_DIR)../../constructor_index_refinement/self_dependent/Makefile
ELABORATION_SOURCES := $(filter-out $(ROOT)elaboration.c,$(ELABORATION_SOURCES)) $(TYPED_CONTEXT_DIR)elaboration.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(TYPED_CONTEXT_DIR)compile.c
$(BUILD)/ir-compile $(BUILD)/compile_fault $(BUILD)/pending-profile: $(TYPED_CONTEXT_DIR)compile.c $(TYPED_CONTEXT_DIR)elaboration.c
