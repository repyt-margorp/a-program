SOURCE_REBUILD_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(SOURCE_REBUILD_DIR)../Makefile
MODULE_SOURCES := $(filter-out $(IMPORT_REFERENCES_DIR)module.c,$(MODULE_SOURCES)) $(SOURCE_REBUILD_DIR)module.c
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(SOURCE_REBUILD_DIR)compile.c
$(BUILD)/ir-compile: $(addprefix $(SOURCE_REBUILD_DIR),source_main.c module.c compile.c) $(wildcard $(SOURCE_REBUILD_DIR)*.h)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(SOURCE_REBUILD_DIR)source_main.c -o $@
