CERT_PROFILE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
include $(CERT_PROFILE_DIR)../../Makefile

$(BUILD)/cert-profile: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)cert_main.c $(CERT_PROFILE_DIR)cert_profile.c
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(ROOT) $^ -Wl,--wrap=ir_alpha_equal,--wrap=ir_graph_collect_boundary,--wrap=ir_verification_advance -o $@
