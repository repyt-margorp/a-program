NATIVE_C_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
BUILD ?= $(abspath $(NATIVE_C_DIR)../../../build/native-c)
include $(NATIVE_C_DIR)../../Makefile
.DEFAULT_GOAL := native-c-inspect

.PHONY: native-c-inspect
native-c-inspect: $(BUILD)/native-c-inspect

.PHONY: native-c-model-fault
native-c-model-fault: $(BUILD)/native-c-model-fault

.PHONY: native-c-fault
native-c-fault: $(BUILD)/native-c-fault

$(BUILD)/native-c-entry.o: $(addprefix $(NATIVE_C_DIR),inspect.c lower.h target.h) $(wildcard $(ROOT)*.h)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) -Dmain=ir_test_entry -c $(NATIVE_C_DIR)inspect.c -o $@

$(BUILD)/native-c-fault: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(addprefix $(NATIVE_C_DIR),lower.c lower.h emit.c reference.c target.h) $(BUILD)/native-c-entry.o $(ROOT)tests/fault_main.c
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(addprefix $(NATIVE_C_DIR),lower.c emit.c reference.c) $(BUILD)/native-c-entry.o $(ROOT)tests/fault_main.c -o $@

$(BUILD)/native-c-model-fault: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(addprefix $(NATIVE_C_DIR),model_fault.c lower.c lower.h target.h)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(addprefix $(NATIVE_C_DIR),model_fault.c lower.c) -o $@

$(BUILD)/native-c-inspect: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(addprefix $(NATIVE_C_DIR),inspect.c lower.c lower.h emit.c reference.c target.h)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(addprefix $(NATIVE_C_DIR),inspect.c lower.c emit.c reference.c) -o $@
