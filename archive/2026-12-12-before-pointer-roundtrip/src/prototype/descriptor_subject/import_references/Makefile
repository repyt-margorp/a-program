IMPORT_REFERENCES_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(IMPORT_REFERENCES_DIR)../../constructor_index_refinement/self_dependent/Makefile
MODULE_SOURCES := $(filter-out $(addprefix $(ROOT),module.c module_records.c),$(MODULE_SOURCES)) $(IMPORT_REFERENCES_DIR)module.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(IMPORT_REFERENCES_DIR)compile.c
$(BUILD)/ir-compile $(BUILD)/compile_fault $(BUILD)/pending-profile: $(IMPORT_REFERENCES_DIR)compile.c $(IMPORT_REFERENCES_DIR)module.c

$(BUILD)/ir-compile: $(IMPORT_REFERENCES_DIR)source_main.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(IMPORT_REFERENCES_DIR)source_main.c -o $@

$(BUILD)/source_entry.o: $(IMPORT_REFERENCES_DIR)source_main.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) -Dmain=ir_test_entry -c $(IMPORT_REFERENCES_DIR)source_main.c -o $@
