CANDIDATE_PROBE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(CANDIDATE_PROBE_DIR)../descriptor_subject/import_references/Makefile

$(BUILD)/pending-candidate: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(CANDIDATE_PROBE_DIR)pending_candidate.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(CANDIDATE_PROBE_DIR)pending_candidate.c -o $@

$(BUILD)/checkpoint-roots: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(CANDIDATE_PROBE_DIR)checkpoint_roots.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $^ -o $@
