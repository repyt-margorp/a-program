#!/usr/bin/env python3
"""Check exact chosen returning/quoted families, fields and quality boundaries."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

reader, checker, solver = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
base = """#artifact v1; #binder A; #binder r; #binder s; #binder u; #binder q;
e := #proof_context_empty_v1;
un := #proof_universe_v1 e #U1;
ga := #proof_context_extend_v1 e un A;
av := #proof_variable_v1 ga A;
a := #proof_value_type_v1 av;
rt := #proof_family_instance_v1 (#proof_diagonal_family_v1 (#proof_universe_v1 ga #U1)) av av;
gr := #proof_context_extend_v1 ga rt r;
gs := #proof_context_extend_v1 gr (#proof_weaken_v1 rt gr) s;
r0 := #proof_value_family_v1 (#proof_variable_v1 gs r);
r1 := #proof_value_family_v1 (#proof_variable_v1 gs s);
f0 := #proof_returning_family_v1 r0;
f1 := #proof_returning_family_v1 r1;
q0 := #proof_quoted_family_v1 f0 r0;
q1 := #proof_quoted_family_v1 f1 r1;
fc := #proof_f_v1 (#proof_weaken_v1 a gs) #TOTAL #empty_effects;
ut := #proof_u_v1 fc;
gu := #proof_context_extend_v1 gs ut u;
rv := #proof_weaken_v1 r0 gu;
sv := #proof_weaken_v1 f0 gu;
qv := #proof_weaken_v1 q0 gu;
uv := #proof_variable_v1 gu u;
mv := #proof_force_v1 uv;
utv := #proof_weaken_v1 ut gu;
fct := #proof_weaken_v1 fc gu;
"""

with tempfile.TemporaryDirectory(prefix="ir-rewrite-returning-") as directory:
	work = pathlib.Path(directory)

	def run(command, valid=True):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=60)
		assert result.returncode == (0 if valid else 1), (command, result.returncode, result.stdout, result.stderr)
		return result

	def check(text, name, valid=True):
		input_path, artifact, copy = [work / (name + suffix) for suffix in ["-input.a", ".a", "-copy.a"]]
		input_path.write_text(text)
		run([reader, input_path, artifact]); input_path.unlink()
		run([checker, artifact, "main"], valid)
		run([reader, artifact, copy]); assert artifact.read_bytes() == copy.read_bytes()
		run([checker, copy, "main"], valid)
		return artifact

	for name, expression in [("returning", "f0"), ("quoted", "q0"), ("independent-quoted", "q1")]:
		check(base + f"#root main {expression};", name)
	for name in ["trr", "trl", "liftr", "liftl"]:
		comp = f"(#proof_returning_{name}_v1 sv rv mv)"
		quoted = f"(#proof_{name}_v1 qv uv)"
		forced = f"(#proof_force_v1 (#proof_normalize_v1 {quoted}))"
		check(base + f"#root main {comp};", "computation-" + name)
		check(base + f"#root main {quoted};", "quote-" + name)
		check(base + f"#root main (#proof_extract_v1 (#proof_normalize_v1 {forced}));", "logical-" + name)
		if name in ["trr", "trl"]:
			type_proof = "fct"
		else:
			transport = f"(#proof_returning_{'trr' if name == 'liftr' else 'trl'}_v1 sv rv mv)"
			left, right = ("mv", transport) if name == "liftr" else (transport, "mv")
			type_proof = f"(#proof_normalize_v1 (#proof_family_instance_v1 sv {left} {right}))"
		artifact = check(base + f"#root main (#proof_confirmation_v1 {type_proof} {forced} {comp});", "force-field-" + name)
		if name == "liftr": native = artifact
		check(base + f"#root main (#proof_substitute_v1 {forced} (#proof_map_identity_v1 gu));", "reindex-" + name)
	# Changing only a same-endpoint correspondence cannot supply quality or a witness.
	check(base + "#root main (#proof_quoted_family_v1 f0 r1);", "wrong-quality", False)
	check(base + "#root main (#proof_returning_trr_v1 sv (#proof_weaken_v1 r1 gu) mv);", "wrong-transport-family", False)
	check(base + "#root main (#proof_returning_trr_v1 sv rv uv);", "wrong-computation-phase", False)
	check(base + "#root main (#proof_quoted_family_v1 (#proof_diagonal_family_v1 fc) r0);", "same-endpoints-not-quality", False)
	qt = "#proof_family_instance_v1 qv uv uv"
	chosen = f"gq := #proof_context_extend_v1 gu ({qt}) q; vq := #proof_variable_v1 gq q;\n"
	other = "#proof_family_instance_v1 (#proof_weaken_v1 q1 gu) uv uv"
	check(base + chosen + f"#root main (#proof_convert_v1 vq (#proof_weaken_v1 ({other}) gq));", "different-quoted-witness", False)
	check(base + "#root main (#proof_confirmation_v1 utv uv (#proof_thunk_v1 (#proof_return_v1 (#proof_extract_v1 mv))));", "no-quote-eta", False)
	canonical = """
ra := #proof_diagonal_family_v1 (#proof_weaken_v1 a gs);
sf := #proof_diagonal_family_v1 fc;
qf := #proof_quoted_family_v1 sf ra;
"""
	check(base + canonical + "#root main qf;", "canonical-quality")
	check(base + canonical + "#root main (#proof_quoted_family_v1 sf (#proof_diagonal_family_v1 ut));", "wrong-value-endpoints", False)
	partial = "#proof_diagonal_family_v1 (#proof_f_v1 (#proof_weaken_v1 a gs) #UNSPECIFIED #empty_effects)"
	check(base + canonical + f"#root main (#proof_quoted_family_v1 ({partial}) ra);", "partial-no-quality", False)
	check(base.replace("#U1", "#U18446744073709551614") + "#root main q0;", "maximal-representable-bound")
	check(base.replace("#U1", "#U18446744073709551615") + "#root main q0;", "former-unrepresentable-bound")
	# An explicit typed map chooses the diagonal paths for both independent
	# r/s declarations. It must preserve the original destination value u.
	canonical_map = """#binder ud;
ua := #proof_u_v1 (#proof_f_v1 a #TOTAL #empty_effects);
gd := #proof_context_extend_v1 ga ua ud;
ad := #proof_variable_v1 gd A;
udp := #proof_variable_v1 gd ud;
diag := #proof_reflexivity_v1 (#proof_universe_v1 gd #U1) ad;
ma := #proof_map_extend_v1 (#proof_map_empty_v1 gd) ga ad;
mr := #proof_map_extend_v1 ma gr diag;
ms := #proof_map_extend_v1 mr gs diag;
mu := #proof_map_extend_v1 ms gu udp;
udt := #proof_weaken_v1 ua gd;
udr := #proof_reflexivity_v1 udt udp;
udi := #proof_family_instance_v1 (#proof_diagonal_family_v1 udt) udp udp;
"""
	for name in ["trr", "trl", "liftr", "liftl"]:
		mapped = f"(#proof_substitute_v1 (#proof_{name}_v1 qv uv) mu)"
		type_proof, expected = ("udt", "udp") if name in ["trr", "trl"] else ("udi", "udr")
		check(base + canonical_map + f"#root main (#proof_confirmation_v1 {type_proof} {mapped} {expected});", "canonical-substitution-" + name)
	whole, pending, final, inert = [work / name for name in ["whole.a", "pending.a", "final.a", "inert.a"]]
	result = run([solver, native, "main", whole, 1000000, 1000000])
	steps = int(re.search(rb"work=(\d+)", result.stdout)[1])
	run([solver, native, "main", pending, 1000000, steps // 2]); native.unlink()
	run([solver, pending, "main", inert, 0, 0]); assert pending.read_bytes() == inert.read_bytes()
	run([solver, pending, "main", final, 1000000, steps - steps // 2])
	assert final.read_bytes() == whole.read_bytes(); run([checker, final, "main"])
	print("returning: chosen CF/VF quality, four computation/quote fields, logical observations, exact relations, reindexing and rejected eta/phase/partial promotion passed")
