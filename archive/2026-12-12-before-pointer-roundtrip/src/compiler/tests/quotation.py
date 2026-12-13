#!/usr/bin/env python3
"""Check total-returning quotation observations without promoting partial CFs."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

reader, checker, compiler, solver = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

base = """#artifact v1; #binder A; #binder u; #binder r; #binder q;
e := #proof_context_empty_v1;
universe := #proof_universe_v1 e #U1;
ga := #proof_context_extend_v1 e universe A;
at := #proof_value_type_v1 (#proof_variable_v1 ga A);
ft := #proof_f_v1 at #TOTAL #empty_effects;
ut := #proof_u_v1 ft;
gu := #proof_context_extend_v1 ga ut u;
a := #proof_weaken_v1 at gu;
c := #proof_weaken_v1 ft gu;
uc := #proof_weaken_v1 ut gu;
v := #proof_variable_v1 gu u;
m := #proof_force_v1 v;
obs := #proof_extract_v1 m;
ra := #proof_diagonal_family_v1 a;
rc := #proof_diagonal_family_v1 c;
ru := #proof_diagonal_family_v1 uc;
ci := #proof_family_instance_v1 rc m m;
vi := #proof_family_instance_v1 ra obs obs;
qi := #proof_family_instance_v1 ru v v;
observable_c := #proof_f_v1 vi #TOTAL #empty_effects;
observable_q := #proof_u_v1 observable_c;
pc := #proof_reflexivity_v1 c m;
pq := #proof_reflexivity_v1 uc v;
observed := #proof_extract_v1 (#proof_force_v1 (#proof_normalize_v1 pq));
observed_c := #proof_extract_v1 (#proof_normalize_v1 pc);
quoted_lift := #proof_thunk_v1 pc;
"""
context = "(#context_extend_v1 (#context_extend_v1 #context_empty_v1 #U1 A) (#U (#F #TOTAL #empty_effects A)) u)"
observation = "(#EXTRACT (#FORCE u))"
value_identity = f"((#Act A) {observation} {observation})"

with tempfile.TemporaryDirectory(prefix="ir-rewrite-quotation-") as directory:
	work = pathlib.Path(directory)

	def run(command, code=0):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=60)
		assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
		return result

	def check(text, name, valid=True):
		source, artifact, resaved = [work / (name + suffix) for suffix in ["-input.a", ".a", "-copy.a"]]
		source.write_text(text); run([reader, source, artifact]); source.unlink()
		run([checker, artifact, "main"], 0 if valid else 1)
		run([reader, artifact, resaved]); assert artifact.read_bytes() == resaved.read_bytes()
		run([checker, resaved, "main"], 0 if valid else 1)
		return artifact

	# The canonical CF's two transports use the checked computation itself;
	# its lifts are pc. Quoting a lift is checked by ordinary THUNK/conversion.
	for name, expression in [
		("computation-instance", "#proof_convert_v1 pc observable_c"),
		("quoted-lift", "#proof_convert_v1 quoted_lift qi"),
		("value-reflexivity", "#proof_convert_v1 pq observable_q"),
		("computation-observation", "observed_c"),
		("quoted-observation", "observed"),
		("reindexed-observation", "#proof_substitute_v1 observed (#proof_map_identity_v1 gu)"),
	]:
		check(base + f"#root main ({expression});", name)
	claim = (f"#proof_claim_v1 observed #value_judgement_v1 {context} "
		f"(#EXTRACT (#FORCE (#Act u))) {value_identity}")
	native = check(base + f"#root main ({claim});", "observed-exact")
	for field in ["trr", "trl"]:
		check(base + f"#root main (#proof_{field}_v1 ru v);", "value-" + field)
	for field in ["liftr", "liftl"]:
		check(base + f"#root main (#proof_convert_v1 (#proof_{field}_v1 ru v) observable_q);", "value-" + field)
	check(base + "#root main (#proof_confirmation_v1 vi observed observed_c);", "same-computation-observed")
	# The projection equation does not identify the original value witnesses.
	check(base + "#root main (#proof_confirmation_v1 observable_q (#proof_convert_v1 pq observable_q) (#proof_convert_v1 quoted_lift observable_q));", "no-witness-collapse", False)
	closed = """#artifact v1;
e := #proof_context_empty_v1;
a := #proof_universe_v1 e #U1;
x := #proof_type_value_v1 (#proof_universe_v1 e #U0);
c := #proof_f_v1 a #TOTAL #empty_effects;
ut := #proof_u_v1 c;
u := #proof_thunk_v1 (#proof_return_v1 x);
pq := #proof_reflexivity_v1 ut u;
observed := #proof_extract_v1 (#proof_force_v1 (#proof_normalize_v1 pq));
expected := #proof_reflexivity_v1 a x;
identity := #proof_family_instance_v1 (#proof_diagonal_family_v1 a) x x;
qt := #proof_u_v1 (#proof_f_v1 identity #TOTAL #empty_effects);
higher := #proof_reflexivity_v1 qt (#proof_convert_v1 pq qt);
higher_observation := #proof_extract_v1 (#proof_force_v1 (#proof_normalize_v1 higher));
higher_identity := #proof_family_instance_v1 (#proof_diagonal_family_v1 identity) expected expected;
"""
	check(closed + "#root main (#proof_confirmation_v1 identity observed expected);", "closed-computes")
	check(closed + "#root main (#proof_confirmation_v1 higher_identity higher_observation (#proof_reflexivity_v1 identity expected));", "iterated-computes")
	partial = base.replace("#TOTAL", "#UNSPECIFIED")
	check(partial + "#root main pq;", "partial-opaque-reflexivity")
	check(partial + "#root main (#proof_force_v1 (#proof_normalize_v1 pq));", "partial-computation-observation")
	check(partial + "#root main (#proof_extract_v1 (#proof_force_v1 (#proof_normalize_v1 pq)));", "partial-no-value-observation", False)
	check(partial + "#root main pc;", "partial-derived-computation-lift")
	# A genuinely chosen universe identification has the same A endpoints but
	# is not the canonical Act(A) used by the UF identity instance.
	chosen = """
un := #proof_universe_v1 gu #U1;
av := #proof_variable_v1 gu A;
rt := #proof_family_instance_v1 (#proof_diagonal_family_v1 un) av av;
gr := #proof_context_extend_v1 gu rt r;
rf := #proof_value_family_v1 (#proof_variable_v1 gr r);
ob := #proof_weaken_v1 obs gr;
relation := #proof_family_instance_v1 rf ob ob;
quoted := #proof_u_v1 (#proof_f_v1 relation #TOTAL #empty_effects);
gq := #proof_context_extend_v1 gr quoted q;
qv := #proof_variable_v1 gq q;
"""
	check(base + chosen + "#root main qv;", "chosen-quoted-witness")
	check(base + chosen + "#root main (#proof_convert_v1 qv (#proof_weaken_v1 qi gq));", "chosen-is-not-canonical", False)
	# Whole and fresh split native checking retain the same obligation result.
	whole, pending, final = [work / name for name in ["whole.a", "pending.a", "final.a"]]
	result = run([solver, native, "main", whole, 100000, 100000])
	total = int(re.search(rb"work=(\d+)", result.stdout)[1])
	run([solver, native, "main", pending, 100000, total // 2]); native.unlink()
	run([solver, pending, "main", final, 100000, total - total // 2])
	assert final.read_bytes() == whole.read_bytes(); run([checker, final, "main"])

	quote = "#U (#F #TOTAL #empty_effects #U1)"
	obs_u = "#EXTRACT (#FORCE u)"
	projection = f"main := \\u:({quote}) => #EXTRACT (#FORCE (#Act u)); main :: (u:({quote}))->(({obs_u})==({obs_u}));"
	source_cases = [
		projection,
		"main := (\\u:(#U (#F #TOTAL #empty_effects #U1)) => #EXTRACT (#FORCE (#Act u))) (#THUNK (#RETURN @)); main :: @ == @;",
		"main := \\u:(#U (#F #TOTAL #empty_effects (#U (#F #UNSPECIFIED #empty_effects #U1)))) => #EXTRACT (#FORCE (#Act u));",
		"f := \\x:#U1 => #EXTRACT (#RETURN x); main := #Act f; main :: f == f;",
		"f := \\A:#U1 => \\x:A => #EXTRACT (#RETURN x); main := #Act f; main :: f == f;",
		"p := (\\u:(#U (#F #TOTAL #empty_effects #U1)) => #EXTRACT (#FORCE (#Act u))) (#THUNK (#RETURN @)); main := #Act (#EXTRACT p); main :: (#EXTRACT p) == (#Act @);",
		"p := (\\u:(#U (#F #TOTAL #empty_effects #U1)) => #EXTRACT (#FORCE (#Act (#Act u)))) (#THUNK (#RETURN @)); main := #Act (#EXTRACT p); main :: (#EXTRACT p) == (#Act (#Act @));",
		"f := \\A:#U1 => \\u:(#U (#F #TOTAL #empty_effects A)) => #EXTRACT (#FORCE u); main := #Act f; main :: f == f;",
		"f := \\A:#U1 => \\x:A => #THUNK (#RETURN x); main := #Act f; main :: f == f;",
		"f := \\A:#U1 => \\u:(#U (#F #TOTAL #empty_effects A)) => #THUNK (#FORCE u); main := #Act f; main :: f == f;",
		"f := \\A:#U1 => \\u:(#U (#F #TOTAL #empty_effects (#U (#F #TOTAL #empty_effects A)))) => #EXTRACT (#FORCE u); main := #Act f; main :: f == f;",
		"main := \\u:(#U (#F #TOTAL #empty_effects (#U (#F #UNSPECIFIED #empty_effects #U1)))) => #FORCE (#EXTRACT (#FORCE (#Act u)));",
	]
	for i, text in enumerate(source_cases):
		source, artifact, partial, done = [work / (str(i) + suffix) for suffix in [".p", ".a", "-pending.a", "-done.a"]]
		source.write_text(text); run([compiler, source, artifact]); run([checker, artifact, "main"])
		cuts = {17}
		if i >= 7:
			result = run([compiler, "--fuel", 1000000, 1000000, source, done])
			steps = int(re.search(rb"work=(\d+)", result.stdout)[1])
			assert done.read_bytes() == artifact.read_bytes()
			cuts.update([steps // 2, steps - 1])
		for cut in sorted(cuts):
			source.write_text(text)
			run([compiler, "--fuel", 1000000, cut, source, partial]); source.unlink()
			run([compiler, "--fuel", 1000000, 1000000, partial, done]); assert done.read_bytes() == artifact.read_bytes()
			run([checker, done, "main"])
	for i, text in enumerate([
		projection.replace("#TOTAL", "#UNSPECIFIED"),
		"main := \\u:(#U (#F #TOTAL #empty_effects (#U (#F #UNSPECIFIED #empty_effects #U1)))) => #EXTRACT (#FORCE (#EXTRACT (#FORCE (#Act u))));",
	]):
		source, artifact = work / f"bad{i}.p", work / f"bad{i}.a"
		source.write_text(text); artifact.write_bytes(b"previous output\n")
		run([compiler, source, artifact], 1); assert artifact.read_bytes() == b"previous output\n"
	print("quotation: canonical total UF identities, neutral observations, four fields, chosen/partial/nested boundaries and source-free partitions passed")
