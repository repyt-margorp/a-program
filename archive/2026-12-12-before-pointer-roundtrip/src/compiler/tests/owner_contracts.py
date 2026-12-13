#!/usr/bin/env python3
"""Check the phase and quotation boundaries used by the R2 owner contract."""

import pathlib
import subprocess
import sys
import tempfile


reader, checker = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
quoted = """#artifact v1; #binder u; #binder q;
e := #proof_context_empty_v1;
a := #proof_universe_v1 e #U1;
f := #proof_f_v1 a #UNSPECIFIED #empty_effects;
uc := #proof_u_v1 f;
gu := #proof_context_extend_v1 e uc u;
vu := #proof_variable_v1 gu u;
forced := #proof_force_v1 vu;
fc := #proof_weaken_v1 f gu;
rel := #proof_diagonal_family_v1 fc;
inner := #proof_family_instance_v1 rel forced forced;
qt := #proof_u_v1 inner;
gq := #proof_context_extend_v1 gu qt q;
qv := #proof_variable_v1 gq q;
v := #proof_weaken_v1 vu gq;
ut := #proof_weaken_v1 uc gq;
opaque := #proof_family_instance_v1 (#proof_diagonal_family_v1 ut) v v;
vr := #proof_reflexivity_v1 ut v;
"""

with tempfile.TemporaryDirectory(prefix="ir-rewrite-owner-contracts-") as directory:
	work = pathlib.Path(directory)

	def check(text, name, valid=True):
		source, artifact, resaved = [work / (name + suffix) for suffix in ["-input.a", ".a", "-resaved.a"]]
		source.write_text(text)
		result = subprocess.run([str(reader), str(source), str(artifact)], capture_output=True)
		assert result.returncode == 0, result.stderr
		source.unlink()
		before = artifact.read_bytes()
		result = subprocess.run([str(checker), str(artifact), "main"], capture_output=True)
		assert (result.returncode == 0) == valid, (name, result.stdout, result.stderr)
		assert artifact.read_bytes() == before
		result = subprocess.run([str(reader), str(artifact), str(resaved)], capture_output=True)
		assert result.returncode == 0 and resaved.read_bytes() == before, result.stderr
		result = subprocess.run([str(checker), str(resaved), "main"], capture_output=True)
		assert (result.returncode == 0) == valid, (name, result.stdout, result.stderr)

	check(quoted + "#root main qt;", "quote-formation")
	check(quoted + "#root main qv;", "quoted-computation-value")
	check(quoted + "#root main vr;", "opaque-value-reflexivity")
	check(quoted + "#root main (#proof_reflexivity_v1 fc forced);", "partial-computation-reflexivity")
	check(quoted + "#root main (#proof_extract_v1 (#proof_reflexivity_v1 fc forced));", "partial-not-value", False)
	check(quoted + "#root main (#proof_convert_v1 qv (#proof_weaken_v1 opaque gq));", "quote-to-diagonal-identity")
	check(quoted + "#root main (#proof_convert_v1 vr (#proof_weaken_v1 qt gq));", "diagonal-identity-to-quote")
	check(quoted + "#root main (#proof_family_value_v1 rel);", "computation-family-is-not-value", False)
	check(quoted + "#root main (#proof_trr_v1 rel forced);", "family-does-not-supply-transport", False)
	phase_claim = """main := #proof_claim_v1 qv #computation_judgement_v1
 (#context_extend_v1 (#context_extend_v1 #context_empty_v1 (#U (#F #UNSPECIFIED #empty_effects #U1)) u)
  (#U ((#Act (#F #UNSPECIFIED #empty_effects #U1)) (#FORCE u) (#FORCE u))) q)
 q (#U ((#Act (#F #UNSPECIFIED #empty_effects #U1)) (#FORCE u) (#FORCE u)));
#root main main;
"""
	check(quoted + phase_claim.replace("#computation_judgement_v1", "#value_judgement_v1"), "honest-quote-phase")
	check(quoted + phase_claim, "quote-does-not-change-phase", False)
	# Diagonal U instances quote the computation identity, preserving VALUE phase.
	check(quoted + """n := #proof_normalize_v1 vr;
main := #proof_claim_v1 n #value_judgement_v1
 (#context_extend_v1 (#context_extend_v1 #context_empty_v1 (#U (#F #UNSPECIFIED #empty_effects #U1)) u)
  (#U ((#Act (#F #UNSPECIFIED #empty_effects #U1)) (#FORCE u) (#FORCE u))) q)
 (#Act u) (#U ((#Act (#F #UNSPECIFIED #empty_effects #U1)) (#FORCE u) (#FORCE u)));
#root main main;
""", "normalized-diagonal-quote")

print("owner-contracts: general diagonal quotation, derived partial CF reflexivity, retained witness phase and rejected value/family/transport promotion passed")
