include $(dir $(abspath $(lastword $(MAKEFILE_LIST))))Makefile

$(BUILD)/rebuild_entry.o: $(SOURCE_REBUILD_DIR)source_main.c $(wildcard $(SOURCE_REBUILD_DIR)*.h)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) -Dmain=ir_test_entry -c $(SOURCE_REBUILD_DIR)source_main.c -o $@

$(BUILD)/rebuild_fault: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(BUILD)/rebuild_entry.o $(SOURCE_REBUILD_DIR)fault.c $(wildcard $(SOURCE_REBUILD_DIR)*.h)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/rebuild_entry.o $(SOURCE_REBUILD_DIR)fault.c -Wl,--wrap=ir_module_source_read,--wrap=ir_compile_source_restart -o $@
