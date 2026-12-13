QUICK_SORTED_ADMISSION_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
BUILD ?= $(abspath $(QUICK_SORTED_ADMISSION_DIR)../../../build/prototype/quick-sorted-admission)
include $(QUICK_SORTED_ADMISSION_DIR)../descriptor_subject/import_references/Makefile

CLAIM_VERIFY := $(BUILD)/quick_sorted_admission/verify.c
VERIFY_SOURCES := $(filter-out $(ROOT)verify.c,$(VERIFY_SOURCES)) $(CLAIM_VERIFY)
COLLECTION_CORE := $(BUILD)/quick_sorted_admission/core.c
DEMAND_COMPUTE := $(BUILD)/quick_sorted_admission/compute.c
SORTED_MODULE_SOURCES := $(filter-out $(addprefix $(ROOT),core.c compute.c),$(MODULE_SOURCES)) $(COLLECTION_CORE) $(DEMAND_COMPUTE)
CERT_PROFILE_SOURCE := $(QUICK_SORTED_ADMISSION_DIR)../ir_rewrite_probe/cert_profile.c
CHECKPOINT_COMPILER := $(BUILD)/quick_sorted_admission/checkpoint_compiler.c

.DELETE_ON_ERROR:

$(CLAIM_VERIFY): $(ROOT)verify.c $(QUICK_SORTED_ADMISSION_DIR)verify-claim-reuse.patch
$(COLLECTION_CORE): $(ROOT)core.c $(QUICK_SORTED_ADMISSION_DIR)reuse-term-index.patch
$(DEMAND_COMPUTE): $(ROOT)compute.c $(QUICK_SORTED_ADMISSION_DIR)reuse-spine-owner.patch
$(CHECKPOINT_COMPILER): $(IMPORT_REFERENCES_DIR)source_main.c $(QUICK_SORTED_ADMISSION_DIR)save-checkpoints.patch

$(CLAIM_VERIFY) $(COLLECTION_CORE) $(DEMAND_COMPUTE) $(CHECKPOINT_COMPILER):
	mkdir -p "$(@D)"
	patch --batch --forward --fuzz=0 --output="$@.tmp" "$<" "$(word 2,$^)"
	mv "$@.tmp" "$@"

# Inherited recipes read VERIFY_SOURCES at execution. Their original
# prerequisite lists have already expanded and need the overlay explicitly.
$(addprefix $(BUILD)/,ir-cert ir-compile ir-solve verify_test verify_index_test collection_test checkpoint_test conversion_test): $(CLAIM_VERIFY)

$(BUILD)/cert-profile: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)cert_main.c $(CERT_PROFILE_SOURCE)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $^ -Wl,--wrap=ir_alpha_equal,--wrap=ir_graph_collect_boundary,--wrap=ir_verification_advance -o $@

$(BUILD)/cert-claim: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)cert_main.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $^ -o $@

$(BUILD)/ir-compile-checkpoints: $(SORTED_MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(CHECKPOINT_COMPILER) $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	$(CC) $(CFLAGS) -I$(ROOT) $(SORTED_MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(CHECKPOINT_COMPILER) -o $@

.PHONY: check-checkpoint-compiler
check-checkpoint-compiler: $(BUILD)/ir-compile $(BUILD)/ir-compile-checkpoints $(BUILD)/ir-cert
	python3 $(QUICK_SORTED_ADMISSION_DIR)checkpoint_compiler_test.py $^

CLAIM_TEST := $(QUICK_SORTED_ADMISSION_DIR)claim_reuse_test.c
CLAIM_TEST_SOURCES := $(SORTED_MODULE_SOURCES) $(filter-out $(CLAIM_VERIFY),$(VERIFY_SOURCES)) $(ROOT)cbpv.c $(CLAIM_TEST)
CLAIM_TEST_HEADERS := $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def

$(BUILD)/claim-reuse-baseline: $(CLAIM_TEST_SOURCES) $(ROOT)verify.c $(CLAIM_TEST_HEADERS)
	$(CC) $(CFLAGS) -I$(ROOT) $(filter %.c,$^) -Wl,--wrap=ir_alpha_equal -o $@

$(BUILD)/claim-reuse-test: $(CLAIM_TEST_SOURCES) $(CLAIM_VERIFY) $(CLAIM_TEST_HEADERS)
	$(CC) $(CFLAGS) -I$(ROOT) $(filter %.c,$^) -Wl,--wrap=ir_alpha_equal -o $@

.PHONY: check-claim-reuse
check-claim-reuse: $(BUILD)/claim-reuse-baseline $(BUILD)/claim-reuse-test
	$(BUILD)/claim-reuse-baseline 2
	$(BUILD)/claim-reuse-test 1

DEMAND_TEST_SOURCES := $(addprefix $(ROOT),memory.c store.c core.c) $(QUICK_SORTED_ADMISSION_DIR)demand_spine_test.c
DEMAND_TEST_HEADERS := $(addprefix $(ROOT),memory.h store.h core.h compute.h)

$(BUILD)/demand-spine-baseline: $(DEMAND_TEST_SOURCES) $(ROOT)compute.c $(DEMAND_TEST_HEADERS)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $(filter %.c,$^) -o $@

$(BUILD)/demand-spine-test: $(DEMAND_TEST_SOURCES) $(DEMAND_COMPUTE) $(DEMAND_TEST_HEADERS)
	$(CC) $(CFLAGS) -I$(ROOT) $(filter %.c,$^) -o $@

.PHONY: check-demand-spine
check-demand-spine: $(BUILD)/demand-spine-baseline $(BUILD)/demand-spine-test
	$(BUILD)/demand-spine-baseline
	$(BUILD)/demand-spine-test
