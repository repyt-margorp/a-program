PENDING_PROFILE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
BUILD ?= $(abspath $(PENDING_PROFILE_DIR)../../../build/pending-profile)
include $(PENDING_PROFILE_DIR)../../Makefile
.DEFAULT_GOAL := pending-profile

.PHONY: pending-profile
pending-profile: $(BUILD)/pending-profile

$(BUILD)/pending-profile: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(PENDING_PROFILE_DIR)main.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(PENDING_PROFILE_DIR)main.c -Wl,--wrap=ir_alpha_equal,--wrap=ir_alpha_equal_many,--wrap=ir_substitute,--wrap=ir_proof_find,--wrap=ir_elaboration_pi_codomain,--wrap=ir_elaboration_datatype_schemas_request -o $@
