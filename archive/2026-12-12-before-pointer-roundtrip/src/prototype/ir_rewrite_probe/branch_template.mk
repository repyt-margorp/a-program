BRANCH_TEMPLATE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(BRANCH_TEMPLATE_DIR)../constructor_index_refinement/nullary/Makefile
.DEFAULT_GOAL := $(BUILD)/branch-template

$(BUILD)/branch-template: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BRANCH_TEMPLATE_DIR)branch_template.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BRANCH_TEMPLATE_DIR)branch_template.c -o $@

$(BUILD)/branch-probe: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BRANCH_TEMPLATE_DIR)branch_probe.c | $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BRANCH_TEMPLATE_DIR)branch_probe.c -o $@
