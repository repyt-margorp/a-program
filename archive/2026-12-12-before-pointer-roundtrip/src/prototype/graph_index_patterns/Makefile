GRAPH_INDEX_PATTERN_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(GRAPH_INDEX_PATTERN_DIR)../descriptor_subject/import_references/reconstruction/Makefile
ELABORATION_SOURCES := $(filter-out $(ROOT)elaboration_graph_plan.c $(SELF_DEPENDENT_DIR)elaboration_match_refine.c,$(ELABORATION_SOURCES)) $(GRAPH_INDEX_PATTERN_DIR)elaboration_graph_plan.c $(GRAPH_INDEX_PATTERN_DIR)elaboration_match_refine.c $(GRAPH_INDEX_PATTERN_DIR)constructor_pattern.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(GRAPH_INDEX_PATTERN_DIR)compile.c
$(BUILD)/ir-compile: $(addprefix $(GRAPH_INDEX_PATTERN_DIR),compile.c elaboration_graph_plan.c elaboration_match_refine.c constructor_pattern.c) $(wildcard $(GRAPH_INDEX_PATTERN_DIR)*.h)
