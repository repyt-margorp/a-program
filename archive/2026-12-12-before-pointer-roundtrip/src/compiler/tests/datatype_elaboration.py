#!/usr/bin/env python3
"""Exercise shared datatype reconstruction in source action and native Solve."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements, descriptor_fields
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-data-elaboration-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		result = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
		return result

	def advance(source, target, fuel=1000000, validation=1000000, code=0):
		result = run([solver, "--reduce", "T", source, "main", target, validation, fuel], code)
		if code == 1:
			return result
		match = re.fullmatch(rb"(reduced|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n", result.stdout)
		assert match, result.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	raw = work / "native.a"
	raw.write_text("""#artifact v1;
#object first #declaration_v1 v1; #object second #declaration_v1 v1;
#binder self;
e := #proof_context_empty_v1; u := #proof_universe_v1 e @;
sig := #proof_data_signature_v1 u; gs := #proof_context_extend_v1 e u self;
s := #proof_value_type_v1 (#proof_variable_v1 gs self);
r := #proof_data_schema_v1 sig (#proof_f_v1 s #TOTAL #empty_effects) #constructor_label_v1_one self;
rows := #proof_data_schemas_push_v1 r (#proof_data_schemas_empty_v1 sig);
a := #proof_data_type_v1 rows first; b := #proof_data_type_v1 rows second;
#root D a; #root Other b; #root Alias a;
""")
	provider = raw
	for name in ["D", "Other", "Alias"]:
		target = work / (name + ".a")
		run([solver, provider, name, target, 1000000, 1000000]); provider = target
	# Source action on the closed datatype domain requires reconstruction of
	# raw native types; it introduces no datatype-specific conversion equation.
	action_source, action = work / "action.p", work / "action.a"
	action_source.write_text("#import D; f := \\x:D => x; main := #Act f; main :: f == f;")
	run([compiler, "--imports", provider, action_source, action]); action_source.unlink()
	run([checker, action, "main"])
	alias_source, alias = work / "alias.p", work / "alias.a"
	alias_source.write_text("#import D; #import Alias; main := \\x:D => x; main :: Alias -> Alias;")
	run([compiler, "--imports", provider, alias_source, alias]); run([checker, alias, "main"])
	foreign_source = work / "foreign.p"
	foreign_source.write_text("#import D; #import Other; main := \\x:D => x; main :: Other -> Other;")
	alias.write_bytes(b"previous artifact\n")
	run([compiler, "--imports", provider, foreign_source, alias], 1)
	assert alias.read_bytes() == b"previous artifact\n"

	source, initial = work / "program.p", work / "program.a"
	source.write_text("#import D; T := D -> D; main := \\x:D => #EXTRACT ((\\y:D => y) x); alias := main; main :: T;")
	run([compiler, "--imports", provider, source, initial])
	for path in [source, alias_source, foreign_source, work / "D.a", work / "Other.a", work / "Alias.a", raw]:
		path.unlink()
	run([checker, initial, "main"])
	original = statements(initial)
	whole, pending, final = [work / name for name in ["whole.a", "pending.a", "final.a"]]
	state, _, total = advance(initial, whole); assert state == "reduced"
	assert all(statement in statements(whole) for statement in original)
	run([checker, whole, "main"]); run([checker, whole, "_reduction0"])
	assert not any(marker in artifact_bytes(whole) for marker in [b"#elaboration_data_", b"#proof_generate_", b"#elaborate_"])
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		assert advance(initial, pending, cut)[0] == "pending"
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		run([checker, pending, "main"], 1)
		assert advance(pending, final, total - cut)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	# Reusing existing native schemas can avoid source reconstruction entirely.
	# Its pending generation still retains checked dependencies and the governed
	# fresh Pi binders, and remains readable without an elaboration interpreter.
	found = False
	for cut in sorted({total // 4, total // 2, total - 1}):
		assert advance(initial, pending, cut)[0] == "pending"
		if b"#proof_require_v1" in artifact_bytes(pending) and b"#fresh_object_v1" in artifact_bytes(pending):
			found = True
			assert b"#proof_generate_rewrite_v1" in artifact_bytes(pending)
			before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
			break
	assert found, "no sampled pending native-premise generation boundary"
	initial.unlink()
	assert advance(pending, final)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	assert advance(whole, final)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	_, _, roots, spine, _ = graph(final)
	assert "alias" in roots
	descriptor_fields(spine, roots["main"])
	# A parameterized family keeps the parameter in its explicit schema. A
	# closed specialization uses the same reconstruction and generic action.
	factory_raw, factory = work / "factory-native.a", work / "factory.a"
	factory_raw.write_text("""#artifact v1;
#object declaration #declaration_v1 v1; #binder A; #binder self; #binder x;
e := #proof_context_empty_v1; u := #proof_universe_v1 e #U1;
ga := #proof_context_extend_v1 e u A; ua := #proof_universe_v1 ga #U1;
sig := #proof_data_signature_v1 ua; gs := #proof_context_extend_v1 ga ua self;
pa := #proof_value_type_v1 (#proof_variable_v1 gs A);
gx := #proof_context_extend_v1 gs pa x;
s := #proof_value_type_v1 (#proof_variable_v1 gx self);
ct := #proof_pi_v1 pa (#proof_f_v1 s #TOTAL #empty_effects) x;
r := #proof_data_schema_v1 sig ct #constructor_label_v1_box self;
t := #proof_data_type_v1 (#proof_data_schemas_push_v1 r (#proof_data_schemas_empty_v1 sig)) declaration;
#root Factory (#proof_lambda_v1 u (#proof_return_v1 t) A);
""")
	run([solver, factory_raw, "Factory", factory, 1000000, 1000000]); factory_raw.unlink()
	factory_source, specialized = work / "specialized.p", work / "specialized.a"
	factory_source.write_text("#import Factory; D := #EXTRACT (Factory #U0); f := \\x:D => x; main := #Act f; main :: f == f;")
	run([compiler, "--imports", factory, factory_source, specialized])
	factory_source.unlink(); run([checker, specialized, "main"])
	factory_source.write_text("#import Factory; D := #EXTRACT (Factory #U0); T := D -> D; main := \\x:D => #EXTRACT ((\\y:D => y) x); main :: T;")
	run([compiler, "--imports", factory, factory_source, specialized]); factory_source.unlink()
	# Canonical CF reflexivity is already valid for these checked functions.
	# Admitting their opaque witnesses does not implement varying-field action.
	for body in ["main := #Act Factory; main :: Factory == Factory;",
		"f := \\A:#U1 => \\x:#EXTRACT (Factory A) => x; main := #Act f; main :: f == f;"]:
		factory_source.write_text("#import Factory; " + body)
		run([compiler, "--imports", factory, factory_source, final]); run([checker, final, "main"])
	factory_source.write_text("#import Factory; D:=#EXTRACT (Factory #U0);"
		"E:=#EXTRACT (Factory (#U (#F #TOTAL #empty_effects #U0)));"
		"main:=\\x:D=>x;main::D->E;")
	final.write_bytes(b"previous artifact\n")
	run([compiler, "--imports", factory, factory_source, final], 1)
	assert final.read_bytes() == b"previous artifact\n"
	factory_source.unlink(); factory.unlink()
	state, _, total = advance(specialized, whole); assert state == "reduced"
	assert advance(specialized, pending, total // 2)[0] == "pending"; specialized.unlink()
	assert advance(pending, final)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"]); run([checker, final, "_reduction0"])
	print("datatype-elaboration-cli: closed-domain source Act, source-free native rewriting, retained seals/aliases, inert staged replay and nominal rejection passed")
