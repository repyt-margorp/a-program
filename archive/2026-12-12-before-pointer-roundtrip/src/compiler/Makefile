CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2
ROOT := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
REPO := $(abspath $(ROOT)../..)
BUILD ?= $(REPO)/build/compiler
.DEFAULT_GOAL := all

.PHONY: check-definition-guidance
check: check-definition-guidance
check-definition-guidance: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/definition_guidance.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-expected-checking
check: check-expected-checking
check-expected-checking: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/expected_checking.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-expected-checking-builders
check: check-expected-checking-builders
check-expected-checking-builders: $(BUILD)/expected_checking_builders_test
	$(BUILD)/expected_checking_builders_test

.PHONY: all clean
all: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-function-recursion
check: check-function-recursion
check-function-recursion: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/function_recursion.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-source-forms
check: check-source-forms
check-source-forms: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/source_forms.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-indexed-projection
check: check-indexed-projection check-indexed-projection-builders
check-indexed-projection: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/indexed_projection.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-indexed-projection-builders
check-indexed-projection-builders: $(BUILD)/indexed_projection_test
	$(BUILD)/indexed_projection_test

.PHONY: check-result-hints
check: check-result-hints check-result-hint-builders
check-result-hints: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/result_hints.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-result-hint-builders
check-result-hint-builders: $(BUILD)/result_hint_builders_test
	$(BUILD)/result_hint_builders_test

.PHONY: check-quicksort-explicit
.PHONY: check-context-refinement
check: check-context-refinement
check-context-refinement: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/context_refinement.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-context-refinement-builders
check: check-context-refinement-builders
check-context-refinement-builders: $(BUILD)/context_refinement_builders_test
	$(BUILD)/context_refinement_builders_test

.PHONY: check-acc-list-copy
check: check-acc-list-copy
check-acc-list-copy: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/acc_list_copy.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-acc-accessibility check-quicksort-helpers check-quicksort-original
check: check-acc-accessibility check-quicksort-helpers check-quicksort-original
check-acc-accessibility: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/acc_quicksort_acceptance.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool --stage acc

check-quicksort-helpers: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/acc_quicksort_acceptance.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool --stage helpers

check-quicksort-original: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/acc_quicksort_acceptance.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool --stage quicksort

# Full proof stages remain explicit until their original-source gates qualify.
.PHONY: check-proof-helpers check-sorted-original
check-proof-helpers: $(BUILD)/ir-compile $(BUILD)/ir-cert
	python3 $(ROOT)tests/proof_acceptance.py $(BUILD)/ir-compile $(BUILD)/ir-cert --stage proof_helpers

check-sorted-original: $(BUILD)/ir-compile $(BUILD)/ir-cert
	python3 $(ROOT)tests/proof_acceptance.py $(BUILD)/ir-compile $(BUILD)/ir-cert --stage sorted

.PHONY: check-private-protocols
check: check-private-protocols
check-private-protocols: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/private_protocols.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

check: check-quicksort-explicit
check-quicksort-explicit: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/quicksort_explicit.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

clean:
	$(RM) $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/*_test $(BUILD)/solve_fault $(BUILD)/compile_fault $(BUILD)/*_entry.o

.PHONY: check-datatype-equality-cli
check: check-datatype-equality-cli
check-datatype-equality-cli: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/datatype_equality.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-proof-find
check: check-proof-find
check-proof-find: $(BUILD)/proof_find_test
	$(BUILD)/proof_find_test

.PHONY: check-canonical-source
check: check-canonical-source
check-canonical-source: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/canonical_source.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-canonical-unit
.PHONY: check-canonical-unit-cli
check: check-canonical-unit check-canonical-unit-cli
check-canonical-unit: $(BUILD)/canonical_unit_test
	$(BUILD)/canonical_unit_test
check-canonical-unit-cli: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/canonical_unit.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-quoted-identity-cli
check: check-quoted-identity-cli
check-quoted-identity-cli: $(BUILD)/quoted_identity_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/quoted_identity.py $(BUILD)/quoted_identity_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-quoted-identity
check: check-quoted-identity
check-quoted-identity: $(BUILD)/quoted_identity_test
	$(BUILD)/quoted_identity_test

.PHONY: check-equality-compilation
check: check-equality-compilation
check-equality-compilation: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/equality_compilation.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-hott-family-values
check: check-hott-family-values
check-hott-family-values: $(BUILD)/hott_family_values_test
	$(BUILD)/hott_family_values_test

.PHONY: check-induction-indexed
.PHONY: check-induction-indexed-cli
check: check-induction-indexed check-induction-indexed-cli
check-induction-indexed: $(BUILD)/induction_indexed_test
	$(BUILD)/induction_indexed_test
check-induction-indexed-cli: $(BUILD)/induction_indexed_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/induction_indexed.py $(BUILD)/induction_indexed_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-pattern
.PHONY: check-prefix-recovery
check: check-prefix-recovery
check-prefix-recovery: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/prefix_recovery.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
.PHONY: check-application-recovery
check: check-pattern check-application-recovery
check-application-recovery: $(BUILD)/application_recovery_test
	$(BUILD)/application_recovery_test
check-pattern: $(BUILD)/pattern_test
	$(BUILD)/pattern_test

$(BUILD)/pattern_test: $(addprefix $(ROOT),memory.c store.c core.c pattern.c pattern.h tests/pattern.c)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(addprefix $(ROOT),memory.c store.c core.c pattern.c tests/pattern.c) -o $@

.PHONY: check-indexed-declarations
check: check-indexed-declarations
check-indexed-declarations: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/indexed_declarations.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-datatype-indexed
.PHONY: check-datatype-indexed-cli
check: check-datatype-indexed check-datatype-indexed-cli
check-datatype-indexed-cli: $(BUILD)/datatype_indexed_test $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-solve
	python3 $(ROOT)tests/datatype_indexed.py $(BUILD)/datatype_indexed_test $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-solve
check-datatype-indexed: $(BUILD)/datatype_indexed_test
	$(BUILD)/datatype_indexed_test

.PHONY: check-pi-family
check-pi-family: $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-compile
	python3 $(ROOT)tests/pi_family.py $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-compile

.PHONY: check check-core check-module check-compute check-frontend check-dimension check-cbpv check-reference check-hott check-verify check-cert check-source check-source-cli check-conversion check-hott-verify check-context-map check-hott-boundary check-statements check-owner-contracts check-pi-action check-source-action check-checkpoint check-solve check-memory check-allocation-cli check-compilation check-quotation
check: check-datatype-signature-cli check-datatype-signature check-datatype-action check-constructor-action check-match check-declaration-context check-declarations check-core check-module check-compute check-frontend check-dimension check-cbpv check-reference check-hott check-verify check-cert check-source check-source-cli check-conversion check-hott-verify check-context-map check-hott-boundary check-pi-family check-statements check-owner-contracts check-pi-action check-source-action check-checkpoint check-solve check-memory check-allocation-cli check-compilation check-quotation check-returning check-rewrite check-confirmation check-generation check-natural check-datatype check-datatype-cli check-datatype-elaboration check-datatype-elaboration-cli check-constructors check-constructors-cli check-induction check-induction-native check-induction-native-cli check-elaboration-native check-verify-index

.PHONY: check-constructor-action

.PHONY: check-datatype-action
.PHONY: check-datatype-signature
.PHONY: check-datatype-signature-cli
check-datatype-signature-cli: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-solve
	python3 $(ROOT)tests/datatype_signature.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-solve

check-datatype-signature: $(BUILD)/datatype_signature_test
	$(BUILD)/datatype_signature_test

check-datatype-action: $(BUILD)/datatype_action_test
	$(BUILD)/datatype_action_test

check-constructor-action: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/constructor_action.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-match
check-match: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/match.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-declarations
check-declarations: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/declarations.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-declaration-context
check-declaration-context: $(BUILD)/declaration_context_test
	$(BUILD)/declaration_context_test

.PHONY: check-constructors-cli
check-constructors-cli: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/constructors.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-constructors
check-constructors: $(BUILD)/constructors_test
	$(BUILD)/constructors_test

.PHONY: check-induction
check-induction: $(BUILD)/induction_test
	$(BUILD)/induction_test

.PHONY: check-induction-native
check-induction-native: $(BUILD)/induction_native_test
	python3 $(ROOT)tests/induction_faults.py $(BUILD)/induction_native_test

.PHONY: check-induction-native-cli
check-induction-native-cli: $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-solve $(BUILD)/ir-compile
	python3 $(ROOT)tests/induction_native.py $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-solve $(BUILD)/ir-compile

.PHONY: check-elaboration-native
check-elaboration-native: $(BUILD)/elaboration_native_test
	$(BUILD)/elaboration_native_test

.PHONY: check-verify-index
check-verify-index: $(BUILD)/verify_index_test
	$(BUILD)/verify_index_test

.PHONY: check-datatype-elaboration-cli
check-datatype-elaboration-cli: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/datatype_elaboration.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-datatype-elaboration
check-datatype-elaboration: $(BUILD)/datatype_elaboration_test
	$(BUILD)/datatype_elaboration_test

.PHONY: check-datatype-cli
check-datatype-cli: $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-solve $(BUILD)/ir-compile
	python3 $(ROOT)tests/datatype.py $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-solve $(BUILD)/ir-compile

.PHONY: check-datatype
check-datatype: $(BUILD)/datatype_test
	$(BUILD)/datatype_test

.PHONY: check-natural
check-natural: $(BUILD)/natural_test
	$(BUILD)/natural_test

$(BUILD)/natural_test: $(ROOT)memory.c $(ROOT)store.c $(ROOT)core.c $(ROOT)natural.c $(ROOT)natural.h $(ROOT)tests/natural.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(ROOT)memory.c $(ROOT)store.c $(ROOT)core.c $(ROOT)natural.c $(ROOT)tests/natural.c -o $@

.PHONY: check-generation
check-generation: $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile
	python3 $(ROOT)tests/generation.py $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile

.PHONY: check-confirmation
check-confirmation: $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile
	python3 $(ROOT)tests/confirmation.py $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile

.PHONY: check-rewrite
check-rewrite: $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile
	python3 $(ROOT)tests/rewrite.py $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile

.PHONY: check-returning
check-returning: $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-solve
	python3 $(ROOT)tests/returning.py $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-solve

check-solve: $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile
	python3 $(ROOT)tests/solve.py $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/ir-compile

check-checkpoint: $(BUILD)/checkpoint_test
	$(BUILD)/checkpoint_test

check-source-action: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/source_action.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

check-pi-action: $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-compile
	python3 $(ROOT)tests/pi_action.py $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-compile

check-owner-contracts: $(BUILD)/ir-tool $(BUILD)/ir-cert
	python3 $(ROOT)tests/owner_contracts.py $(BUILD)/ir-tool $(BUILD)/ir-cert

check-statements: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/statements.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

check-core: $(BUILD)/core_test
	$(BUILD)/core_test

check-module: $(BUILD)/module_test
	$(BUILD)/module_test

check-compute: $(BUILD)/compute_test
	$(BUILD)/compute_test

check-frontend: $(BUILD)/ir-tool
	python3 $(ROOT)tests/frontend.py $(BUILD)/ir-tool

check-dimension: $(BUILD)/dimension_test
	$(BUILD)/dimension_test

check-cbpv: $(BUILD)/cbpv_test
	$(BUILD)/cbpv_test

check-reference: $(BUILD)/reference_test
	$(BUILD)/reference_test

check-hott: $(BUILD)/hott_test
	$(BUILD)/hott_test

check-verify: $(BUILD)/verify_test
	$(BUILD)/verify_test

check-cert: $(BUILD)/ir-tool $(BUILD)/ir-cert
	python3 $(ROOT)tests/cert.py $(BUILD)/ir-tool $(BUILD)/ir-cert

check-source: $(BUILD)/source_test
	$(BUILD)/source_test $(REPO)/examples/type-infer-and-check/level0/00_universe.p $(REPO)/examples/type-infer-and-check/level0/01_function.p $(REPO)/examples/type-infer-and-check/level0/02_dependent.p

check-source-cli: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/source.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool $(REPO)/examples/type-infer-and-check/level0

check-conversion: $(BUILD)/conversion_test
	$(BUILD)/conversion_test

check-hott-verify: $(BUILD)/hott_verify_test
	$(BUILD)/hott_verify_test

check-context-map: $(BUILD)/context_map_test
	$(BUILD)/context_map_test

check-hott-boundary: $(BUILD)/hott_boundary_test
	$(BUILD)/hott_boundary_test

$(BUILD)/core_test: $(ROOT)core.c $(ROOT)core.h $(ROOT)store.c $(ROOT)store.h $(ROOT)memory.c $(ROOT)memory.h $(ROOT)tests/core.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(ROOT)memory.c $(ROOT)store.c $(ROOT)core.c $(ROOT)tests/core.c -o $@

MODULE_SOURCES := $(addprefix $(ROOT),memory.c store.c core.c natural.c language.c declaration.c datatype.c stage_symbols.c compute.c hott.c pi.c module.c module_records.c source_view.c module_graph.c text.c file.c artifact.c)
VERIFY_SOURCES := $(addprefix $(ROOT),verify.c conversion.c context_map.c pi_verify.c cbpv_verify.c datatype_compute.c datatype_signature.c datatype_position.c datatype_verify.c datatype_induction.c datatype_observe.c datatype_induction_verify.c datatype_relation.c datatype_hott.c hott_verify.c hott_boundary.c cbpv_hott.c pi_family.c inferred.c rewrite.c source_result.c scalar.c freshness.c checkpoint.c runtime.c)

.PHONY: check-artifact
check: check-artifact
check-artifact: $(BUILD)/artifact_test
	$(BUILD)/artifact_test

.PHONY: check-structured-artifact
check: check-structured-artifact
check-structured-artifact: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/structured_artifact.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-structured-quicksort
check-structured-quicksort: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/structured_quicksort.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

$(BUILD)/artifact_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/artifact.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/artifact.c -o $@

.PHONY: check-source-view
check: check-source-view
check-source-view: $(BUILD)/source_view_test
	$(BUILD)/source_view_test $(ROOT)tests/fixtures

.PHONY: check-source-readback
check: check-source-readback
check-source-readback: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/source_readback.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

$(BUILD)/source_view_test: $(MODULE_SOURCES) $(ROOT)cbpv.c $(ROOT)scalar.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/source_view.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)cbpv.c $(ROOT)scalar.c $(ROOT)tests/source_view.c -o $@

.PHONY: check-freshness
check: check-freshness
check-freshness: $(BUILD)/freshness_test
	$(BUILD)/freshness_test

$(BUILD)/freshness_test: $(MODULE_SOURCES) $(ROOT)freshness.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/freshness.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)freshness.c $(ROOT)tests/freshness.c -o $@

.PHONY: check-collection
check: check-collection
check-collection: $(BUILD)/collection_test
	$(BUILD)/collection_test

$(BUILD)/collection_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/collection.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/collection.c -o $@

.PHONY: check-observation
check: check-observation
check-observation: $(BUILD)/observation_test $(BUILD)/observation_source_test $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	$(BUILD)/observation_test
	$(BUILD)/observation_source_test
	python3 $(ROOT)tests/observation.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

$(BUILD)/observation_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/observation.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/observation.c -o $@

$(BUILD)/proof_find_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/proof_find.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/proof_find.c -o $@
ELABORATION_SOURCES := $(addprefix $(ROOT),pattern.c elaboration_application.c elaboration.c elaboration_code.c elaboration_pi.c elaboration_pi_hint.c elaboration_cbpv.c elaboration_hott.c elaboration_pi_action.c elaboration_datatype.c elaboration_datatype_context.c elaboration_datatype_action.c elaboration_induction.c elaboration_declaration.c elaboration_graph.c elaboration_graph_plan.c elaboration_graph_scope.c elaboration_graph_observation.c elaboration_graph_recursion.c elaboration_graph_expression.c elaboration_match.c elaboration_match_parameters.c elaboration_match_family.c elaboration_match_index.c elaboration_match_hint.c elaboration_match_refine.c elaboration_match_check.c elaborator.c)

.PHONY: check-function-graph check-function-graph-cli
check: check-function-graph check-function-graph-cli
check-function-graph: $(BUILD)/function_graph_test
	$(BUILD)/function_graph_test
check-function-graph-cli: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/function_graph.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool


.PHONY: check-function-graph-values-cli
check: check-function-graph-values-cli
check-function-graph-values-cli: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/function_graph_values.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-function-graph-recursion-cli
check: check-function-graph-recursion-cli
check-function-graph-recursion-cli: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/function_graph_recursion.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

$(BUILD)/function_graph_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/function_graph.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/function_graph.c -o $@

.PHONY: check-relation-description
check: check-relation-description
check-relation-description: $(BUILD)/datatype_equality_test
	$(BUILD)/datatype_equality_test

$(BUILD)/datatype_equality_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype_equality.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype_equality.c -o $@

.PHONY: check-proposal-metadata
check: check-proposal-metadata
check-proposal-metadata: $(BUILD)/proposal_metadata_test
	$(BUILD)/proposal_metadata_test

$(BUILD)/proposal_metadata_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/proposal_metadata.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/proposal_metadata.c -o $@

.PHONY: check-datatype-relation
.PHONY: check-relation-scoped
.PHONY: check-scoped-recipe
.PHONY: check-abstraction
check: check-abstraction
check-abstraction: $(BUILD)/abstraction_test
	$(BUILD)/abstraction_test
$(BUILD)/abstraction_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/abstraction.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/abstraction.c -o $@
.PHONY: check-scoped-recipe-cli
check: check-scoped-recipe check-scoped-recipe-cli
check-scoped-recipe: $(BUILD)/scoped_recipe_test
	$(BUILD)/scoped_recipe_test
$(BUILD)/scoped_recipe.a: $(BUILD)/scoped_recipe_test
	$(BUILD)/scoped_recipe_test $@
check-scoped-recipe-cli: $(BUILD)/scoped_recipe.a $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/scoped_recipe.py $(BUILD)/scoped_recipe.a $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
$(BUILD)/scoped_recipe_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/scoped_recipe.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/scoped_recipe.c -o $@
.PHONY: check-relation-scoped-cli
check: check-relation-scoped check-relation-scoped-cli
check-relation-scoped: $(BUILD)/datatype_relation_test
	$(BUILD)/datatype_relation_test --scoped
$(BUILD)/relation_scoped.a: $(BUILD)/datatype_relation_test
	$(BUILD)/datatype_relation_test --scoped $@
check-relation-scoped-cli: $(BUILD)/relation_scoped.a $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/relation_scoped.py $(BUILD)/relation_scoped.a $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
.PHONY: check-relation-reflexivity
.PHONY: check-relation-reflexivity-cli
.PHONY: check-datatype-relation-cli
check: check-datatype-relation check-datatype-relation-cli check-relation-reflexivity check-relation-reflexivity-cli
check-datatype-relation: $(BUILD)/datatype_relation_test
	$(BUILD)/datatype_relation_test
check-relation-reflexivity: $(BUILD)/relation_reflexivity.a
	$(BUILD)/datatype_relation_test --reflexivity-tests
check-relation-reflexivity-cli: $(BUILD)/relation_reflexivity.a $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/datatype_relation.py $(BUILD)/datatype_relation_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool --reflexivity $(BUILD)/relation_reflexivity.a

$(BUILD)/relation_reflexivity.a: $(BUILD)/datatype_relation_test
	$(BUILD)/datatype_relation_test --reflexivity $@
check-datatype-relation-cli: $(BUILD)/datatype_relation_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/datatype_relation.py $(BUILD)/datatype_relation_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

$(BUILD)/datatype_relation_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype_relation.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype_relation.c -o $@

$(BUILD)/canonical_unit_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/canonical_unit.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/canonical_unit.c -o $@
SOURCE_SOURCES := $(ELABORATION_SOURCES) $(ROOT)compile.c

.PHONY: check-source-result check-source-result-cli
check: check-source-result check-source-result-cli
check-source-result: $(BUILD)/source_result_test
	$(BUILD)/source_result_test

check-source-result-cli: $(BUILD)/source_result_test $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/source_result.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool $(BUILD)/source_result_test

$(BUILD)/source_result_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/source_result.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/source_result.c -o $@
$(BUILD)/quoted_identity_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/quoted_identity.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/quoted_identity.c -o $@

$(BUILD)/hott_family_values_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/hott_family_values.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/hott_family_values.c -o $@

$(BUILD)/induction_indexed_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/induction_indexed.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/induction_indexed.c -o $@

$(BUILD)/application_recovery_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/application_recovery.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/application_recovery.c -o $@

$(BUILD)/datatype_indexed_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype_indexed.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype_indexed.c -o $@

$(BUILD)/datatype_action_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype_action.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype_action.c -o $@

$(BUILD)/datatype_signature_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype_signature.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype_signature.c -o $@

$(BUILD)/declaration_context_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/declaration_context.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/declaration_context.c -o $@

$(BUILD)/datatype_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype.c -o $@

$(BUILD)/datatype_elaboration_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/datatype_elaboration.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/datatype_elaboration.c -o $@

$(BUILD)/constructors_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/constructors.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/constructors.c -o $@

$(BUILD)/induction_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/induction.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/induction.c -o $@

$(BUILD)/indexed_projection_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/indexed_projection.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/indexed_projection.c -o $@

$(BUILD)/result_hint_builders_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/result_hint_builders.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/result_hint_builders.c -o $@

$(BUILD)/context_refinement_builders_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/context_refinement_builders.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/context_refinement_builders.c -o $@

$(BUILD)/induction_native_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/induction_native.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/induction_native.c -o $@

$(BUILD)/elaboration_native_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/elaboration_native.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/elaboration_native.c -o $@

.PHONY: check-schema-dependency
.PHONY: check-schema-dependency-cli
check: check-schema-dependency check-schema-dependency-cli
check-schema-dependency: $(BUILD)/schema_dependency_test
	$(BUILD)/schema_dependency_test
check-schema-dependency-cli: $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/schema_dependency.py $(BUILD)/ir-compile $(BUILD)/ir-solve $(BUILD)/ir-cert $(BUILD)/ir-tool

$(BUILD)/schema_dependency_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/schema_dependency.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/schema_dependency.c -o $@

$(BUILD)/expected_checking_builders_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/expected_checking_builders.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/expected_checking_builders.c -o $@

$(BUILD)/verify_index_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/verify_index.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/verify_index.c -o $@

$(BUILD)/ir-tool: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)dimension.c $(ROOT)module_cli.c $(ROOT)main.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)dimension.c $(ROOT)module_cli.c $(ROOT)main.c -o $@

$(BUILD)/module_test: $(MODULE_SOURCES) $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/module.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)tests/module.c -o $@

$(BUILD)/compute_test: $(MODULE_SOURCES) $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/compute.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)tests/compute.c -o $@

$(BUILD)/dimension_test: $(MODULE_SOURCES) $(ROOT)dimension.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/dimension.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)dimension.c $(ROOT)tests/dimension.c -o $@

$(BUILD)/cbpv_test: $(MODULE_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/cbpv.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/cbpv.c -o $@

$(BUILD)/reference_test: $(MODULE_SOURCES) $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/reference.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)tests/reference.c -o $@

$(BUILD)/hott_test: $(MODULE_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/hott.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/hott.c -o $@

$(BUILD)/verify_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/verify.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/verify.c -o $@

$(BUILD)/ir-cert: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)cert_main.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)cert_main.c -o $@

$(BUILD)/source_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/source.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/source.c -o $@

$(BUILD)/ir-compile: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(ROOT)source_main.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(ROOT)source_main.c -o $@

$(BUILD)/observation_source_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/observation_source.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/observation_source.c -o $@

$(BUILD)/conversion_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/conversion.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/conversion.c -o $@

$(BUILD)/hott_verify_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/hott_verify.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/hott_verify.c -o $@

$(BUILD)/context_map_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/context_map.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/context_map.c -o $@

$(BUILD)/hott_boundary_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/hott_boundary.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/hott_boundary.c -o $@

$(BUILD)/checkpoint_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/checkpoint.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ROOT)cbpv.c $(ROOT)tests/checkpoint.c -o $@

$(BUILD)/ir-solve: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)generate.c $(ROOT)cbpv.c $(ROOT)solve_main.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)generate.c $(ROOT)cbpv.c $(ROOT)solve_main.c -o $@

check-memory: $(BUILD)/memory_test
	$(BUILD)/memory_test

check-allocation-cli: $(BUILD)/solve_fault $(BUILD)/compile_fault $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/allocation.py $(BUILD)/solve_fault $(BUILD)/compile_fault $(BUILD)/ir-cert

$(BUILD)/memory_test: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)generate.c $(ROOT)cbpv.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def $(ROOT)tests/memory.c
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)generate.c $(ROOT)cbpv.c $(ROOT)tests/memory.c -o $@

$(BUILD)/solve_entry.o: $(ROOT)solve_main.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) -Dmain=ir_test_entry -c $(ROOT)solve_main.c -o $@

$(BUILD)/source_entry.o: $(ROOT)source_main.c $(wildcard $(ROOT)*.h) $(ROOT)stage_symbols.def
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT) -Dmain=ir_test_entry -c $(ROOT)source_main.c -o $@

$(BUILD)/solve_fault: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)generate.c $(ROOT)cbpv.c $(BUILD)/solve_entry.o $(ROOT)tests/fault_main.c
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(ELABORATION_SOURCES) $(ROOT)generate.c $(ROOT)cbpv.c $(BUILD)/solve_entry.o $(ROOT)tests/fault_main.c -o $@

$(BUILD)/compile_fault: $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(ROOT)tests/fault_main.c
	$(CC) $(CFLAGS) -I$(ROOT) $(MODULE_SOURCES) $(VERIFY_SOURCES) $(SOURCE_SOURCES) $(ROOT)cbpv.c $(ROOT)module_cli.c $(BUILD)/source_entry.o $(ROOT)tests/fault_main.c -o $@

check-compilation: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/compilation.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

check-quotation: $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-compile $(BUILD)/ir-solve
	python3 $(ROOT)tests/quotation.py $(BUILD)/ir-tool $(BUILD)/ir-cert $(BUILD)/ir-compile $(BUILD)/ir-solve

.PHONY: check-function-graph-boundaries
check: check-function-graph-boundaries
check-function-graph-boundaries: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/function_graph_boundaries.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool

.PHONY: check-match-parameters
check: check-match-parameters
check-match-parameters: $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
	python3 $(ROOT)tests/match_parameters.py $(BUILD)/ir-compile $(BUILD)/ir-cert $(BUILD)/ir-tool
