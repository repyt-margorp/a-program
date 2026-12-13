COMPARE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(COMPARE_DIR)../constructor_index_refinement/nullary/Makefile
.DEFAULT_GOAL := $(BUILD)/compare

$(BUILD):
	mkdir -p "$@"

$(BUILD)/compare: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(COMPARE_DIR)compare.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(COMPARE_DIR)compare.c -o $@

$(BUILD)/claim-compare: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(COMPARE_DIR)claim_compare.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(COMPARE_DIR)claim_compare.c -o $@

$(BUILD)/prefix-export: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(COMPARE_DIR)prefix_export.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(COMPARE_DIR)prefix_export.c -o $@
