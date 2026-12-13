#!/usr/bin/env python3
"""Check nominal schema formation, persisted verification and native providers."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, descriptor_fields
from artifact import artifact_bytes

reader, checker, solver, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
base = """#artifact v1;
#object da #declaration_v1 v1;
#object db #declaration_v1 v1;
#binder self; #binder x;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e @;
sig := #proof_data_signature_v1 u;
gs := #proof_context_extend_v1 e u self;
s := #proof_value_type_v1 (#proof_variable_v1 gs self);
c := #proof_f_v1 s #TOTAL #empty_effects;
rz := #proof_data_schema_v1 sig c #constructor_label_v1_zero self;
ro := #proof_data_schema_v1 sig c #constructor_label_v1_one self;
empty := #proof_data_schemas_empty_v1 sig;
rows := #proof_data_schemas_push_v1 rz (#proof_data_schemas_push_v1 ro empty);
ta := #proof_data_type_v1 rows da;
tb := #proof_data_type_v1 rows db;
"""

with tempfile.TemporaryDirectory(prefix="ir-datatype-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		result = subprocess.run(list(map(str, args)), capture_output=True, timeout=60)
		assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
		return result

	def native(text, name, valid=True):
		source, artifact = work / (name + ".txt"), work / (name + ".a")
		source.write_text(text); run([reader, source, artifact]); source.unlink()
		before = artifact.read_bytes(); run([checker, artifact, "T"], 0 if valid else 1)
		assert artifact.read_bytes() == before
		return artifact

	def advance(source, target, fuel=1000000, validation=1000000, code=0, fresh=False):
		result = run([solver, *(["--fresh"] if fresh else []), source, "T", target, validation, fuel], code)
		if code == 1:
			return result
		match = re.fullmatch(rb"(verified|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n", result.stdout)
		assert match, result.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	initial = native(base + "#root T ta;", "finite")
	whole, pending, final = [work / name for name in ["whole.a", "pending.a", "final.a"]]
	state, _, total = advance(initial, whole); assert state == "verified"
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		assert advance(initial, pending, cut)[0] == "pending"
		before = pending.read_bytes()
		run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "verified" and final.read_bytes() == whole.read_bytes()
	# A displayed local schema conclusion/control is not accepted as a saved
	# checking result: replay reconstructs it from the original certificate.
	for cut in range(total):
		advance(initial, pending, cut)
		text, definitions, _, spine, _ = graph(pending)
		controls = [name for name in definitions
			if spine(name)[0] == "#check_data_schema_v1" and len(spine(name)[1]) == 4]
		if controls:
			assert len(controls) == 1
			name = controls[0]; old = definitions[name]; function, _ = old.split()
			bad_pending = work / "forged-schema-control.a"
			bad_pending.write_text(text.replace(f"{name} := {old};",
				f"{name} := {function} #constructor_label_v1_forged;"))
			final.write_bytes(b"previous artifact\n")
			advance(bad_pending, final, code=1)
			assert final.read_bytes() == b"previous artifact\n"
			assert advance(bad_pending, final, fresh=True)[0] == "verified"
			assert final.read_bytes() == whole.read_bytes()
			break
	else:
		raise AssertionError("schema checking had no saved local control boundary")
	initial.unlink()
	assert advance(pending, final)[0] == "verified" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "T"])
	# The same nominal seal is retained; the unused independent declaration is
	# not merged into it or needed as a hidden provider on restart.
	assert b"#declaration_v1 v1" in artifact_bytes(final)
	_, _, roots, spine, _ = graph(final)
	descriptor = descriptor_fields(spine, roots["T"])
	head, sequent = spine(descriptor[1]); assert head == "#sequent_v1"
	head, fiber = spine(sequent[2]); assert head == "#data_type_v1"
	head, family = spine(fiber[0]); assert head == "#data_family_v1" and len(family) == 4
	assert spine(family[1])[0] == "#U0" and spine(family[2])[0] == "#data_indices_empty_v1"

	# A root's native proof remains independent of source elaboration. Providers
	# expose that checked descriptor to ordinary functions, not a private AST.
	source, output = work / "consumer.p", work / "consumer.a"
	source.write_text("#import T; main := \\x:T => x; main :: T -> T;\n")
	run([compiler, "--imports", whole, source, output]); source.unlink(); whole.unlink()
	run([checker, output, "main"])

	recursive = base + """gx := #proof_context_extend_v1 gs s x;
sx := #proof_weaken_v1 s gx;
ct := #proof_pi_v1 s (#proof_f_v1 sx #TOTAL #empty_effects) x;
rs := #proof_data_schema_v1 sig ct #constructor_label_v1_succ self;
nr := #proof_data_schemas_push_v1 rz (#proof_data_schemas_push_v1 rs empty);
#root T (#proof_data_type_v1 nr da);
"""
	native(recursive, "direct-recursion")
	native(base + "#root T (#proof_data_type_v1 empty da);", "empty-type")
	for name, text in {
		"duplicate-label": base + "#root T (#proof_data_type_v1 (#proof_data_schemas_push_v1 rz (#proof_data_schemas_push_v1 rz empty)) da);",
		"wrong-self": (base + "#root T ta;").replace("#constructor_label_v1_zero self", "#constructor_label_v1_zero x"),
		"partial-result": (base + "#root T ta;").replace("c := #proof_f_v1 s #TOTAL", "c := #proof_f_v1 s #UNSPECIFIED"),
		"wrong-label-role": (base + "#root T ta;").replace("#constructor_label_v1_zero", "#compile_label_v1_zero"),
		"nonseal": base + "#root T (#proof_data_type_v1 rows self);",
		"wrong-row-phase": (base + "#root T ta;").replace("#proof_data_schema_v1 sig c", "#proof_data_schema_v1 sig s"),
		"nominal-collapse": base + """va := #proof_type_value_v1 ta; vb := #proof_type_value_v1 tb;
id := #proof_reflexivity_v1 u va;
eq := #proof_family_instance_v1 (#proof_diagonal_family_v1 u) va vb;
#root T (#proof_convert_v1 id eq);
""",
	}.items():
		native(text, name, False)
	# Invalid code stays a failed obligation and cannot replace output roots
	# or gain assurances merely by saving a completed-looking workspace.
	bad = native(base + "#root T (#proof_data_type_v1 (#proof_data_schemas_push_v1 rz (#proof_data_schemas_push_v1 rz empty)) da);", "bad-work", False)
	assert advance(bad, final, code=2)[0] == "failed" and b" ::: " not in artifact_bytes(final)
	final.write_bytes(b"previous artifact\n")
	bad.write_text(base.replace("#declaration_v1 v1", "#declaration_v1 v2") + "#root T ta;")
	run([reader, bad, final], 1); assert final.read_bytes() == b"previous artifact\n"
	print("datatype-cli: independent nominal formation, source-free partitions/providers, inert I/O and rejected scope/phase/bound/label/identity forgeries passed")
