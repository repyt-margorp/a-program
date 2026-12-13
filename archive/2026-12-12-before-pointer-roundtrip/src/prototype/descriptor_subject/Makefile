SUBJECT_PROBE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(SUBJECT_PROBE_DIR)../constructor_index_refinement/nullary/Makefile
.DEFAULT_GOAL := $(BUILD)/normalization-probe

$(BUILD)/normalization-probe: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(SUBJECT_PROBE_DIR)normalization_probe.c
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(SUBJECT_PROBE_DIR)normalization_probe.c -Wl,--wrap=ir_runtime_init,--wrap=ir_conversion_request -o $@

$(BUILD)/normalization-step-probe: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(SUBJECT_PROBE_DIR)normalization_step_probe.c
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(SUBJECT_PROBE_DIR)normalization_step_probe.c -Wl,--wrap=ir_runtime_init,--wrap=ir_compute_step -o $@
