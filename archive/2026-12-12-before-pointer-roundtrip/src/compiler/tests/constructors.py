#!/usr/bin/env python3
"""Check native constructor providers, typed weak-head work and IR rewriting."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements, descriptor_fields
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
native = """#artifact v1;
#object declaration #declaration_v1 v1; #object pack_decl #declaration_v1 v1;
#binder self; #binder x; #binder ignored; #binder pack_self; #binder A; #binder px;
e := #proof_context_empty_v1; u := #proof_universe_v1 e @;
sig := #proof_data_signature_v1 u; gs := #proof_context_extend_v1 e u self;
s := #proof_value_type_v1 (#proof_variable_v1 gs self);
c0 := #proof_f_v1 s #TOTAL #empty_effects;
gx := #proof_context_extend_v1 gs s x;
c1 := #proof_pi_v1 s (#proof_f_v1 (#proof_weaken_v1 s gx) #TOTAL #empty_effects) x;
r0 := #proof_data_schema_v1 sig c0 #constructor_label_v1_zero self;
r1 := #proof_data_schema_v1 sig c1 #constructor_label_v1_succ self;
rows := #proof_data_schemas_push_v1 r0 (#proof_data_schemas_push_v1 r1 (#proof_data_schemas_empty_v1 sig));
t := #proof_data_type_v1 rows declaration;
map := #proof_map_extend_v1 (#proof_map_empty_v1 e) gs (#proof_type_value_v1 t);
z := #proof_data_constructor_v1 rows (#proof_substitute_v1 c0 map) declaration #constructor_label_v1_zero;
succ := #proof_data_constructor_v1 rows (#proof_substitute_v1 c1 map) declaration #constructor_label_v1_succ;
v0 := #proof_extract_v1 z;
v1 := #proof_extract_v1 (#proof_application_v1 succ v0);
v2 := #proof_reduce_v1 (#proof_extract_v1 (#proof_application_v1 succ v1));
gi := #proof_context_extend_v1 e t ignored;
constant := #proof_lambda_v1 t (#proof_return_v1 (#proof_weaken_v1 v2 gi)) ignored;
u1 := #proof_universe_v1 e #U1; psig := #proof_data_signature_v1 u1;
gps := #proof_context_extend_v1 e u1 pack_self;
ps := #proof_value_type_v1 (#proof_variable_v1 gps pack_self);
pu0 := #proof_universe_v1 gps @;
ga := #proof_context_extend_v1 gps pu0 A;
at := #proof_value_type_v1 (#proof_variable_v1 ga A);
gpx := #proof_context_extend_v1 ga at px;
pc := #proof_pi_v1 pu0 (#proof_pi_v1 at (#proof_f_v1 (#proof_weaken_v1 ps gpx) #TOTAL #empty_effects) px) A;
pr := #proof_data_schema_v1 psig pc #constructor_label_v1_pack pack_self;
prs := #proof_data_schemas_push_v1 pr (#proof_data_schemas_empty_v1 psig);
pt := #proof_data_type_v1 prs pack_decl;
pm := #proof_map_extend_v1 (#proof_map_empty_v1 e) gps (#proof_type_value_v1 pt);
pk := #proof_data_constructor_v1 prs (#proof_substitute_v1 pc pm) pack_decl #constructor_label_v1_pack;
#root Nat t; #root Zero z; #root Succ succ; #root Two v2;
#root PackType pt; #root Pack pk; #root ConstantTwo constant;
#root HeadSucc (#proof_head_v1 succ);
"""

with tempfile.TemporaryDirectory(prefix="ir-constructors-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def solve(source, root, target, fuel=1000000, validation=1000000, code=0, fresh=False, reduce=False):
		args = [solver, *(["--fresh"] if fresh else []), *(["--reduce", "T"] if reduce else []), source, root, target, validation, fuel]
		r = run(args, code)
		if code == 1:
			return r
		match = re.fullmatch(rb"(verified|reduced|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	raw, whole, pending, final = [work / name for name in ["native.a", "whole.a", "pending.a", "final.a"]]
	raw.write_text(native)
	state, _, total = solve(raw, "HeadSucc", whole); assert state == "verified"
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		assert solve(raw, "HeadSucc", pending, cut)[0] == "pending"
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		assert solve(pending, "HeadSucc", final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert solve(pending, "HeadSucc", final, total - cut)[0] == "verified" and final.read_bytes() == whole.read_bytes()
	# A saved WHNF is not a full NF and cannot replace its wrapper during replay.
	for cut in range(total):
		solve(raw, "HeadSucc", pending, cut)
		if b"#head_form_v1" in artifact_bytes(pending):
			bad = work / "forged-head-mode.a"
			bad.write_bytes(artifact_bytes(pending).replace(b"#head_form_v1", b"#normal_form_v1"))
			final.write_bytes(b"previous artifact\n")
			solve(bad, "HeadSucc", final, code=1); assert final.read_bytes() == b"previous artifact\n"
			assert solve(bad, "HeadSucc", final, fresh=True)[0] == "verified"
			run([checker, final, "HeadSucc"])
			break
	else:
		raise AssertionError("no saved head-form boundary")
	provider = raw
	for name in ["Nat", "Zero", "Succ", "Two", "PackType", "Pack", "ConstantTwo", "HeadSucc"]:
		target = work / (name + ".a"); solve(provider, name, target); provider = target
	source, program = work / "program.p", work / "program.a"
	source.write_text("#import Nat; #import Zero; #import Succ; T := #F #TOTAL #empty_effects Nat; main := Succ (Succ Zero); alias := main; main :: Nat;")
	run([compiler, "--imports", provider, source, program]); source.unlink()
	original = statements(program)
	assert solve(program, "main", final, reduce=True)[0] == "reduced"
	run([checker, final, "main"]); run([checker, final, "_reduction0"])
	assert all(statement in statements(final) for statement in original)
	_, _, roots, spine, _ = graph(final)
	desc = descriptor_fields(spine, roots["main"])
	head, seq = spine(desc[1]); assert head == "#sequent_v1"
	head, returned = spine(seq[2]); assert head == "#RETURN"
	for label in ["#constructor_label_v1_succ", "#constructor_label_v1_succ", "#constructor_label_v1_zero"]:
		head, node = spine(returned[0]); assert head == "#data_value_v1" and spine(node[1])[0] == label
		if label != "#constructor_label_v1_zero":
			head, args = spine(node[2]); assert head == "#data_arguments_push_v1"
			assert spine(args[1])[0] == "#data_arguments_empty_v1"; returned = [args[0]]
		else:
			assert spine(node[2])[0] == "#data_arguments_empty_v1"
	# Dependent fields and a head-expanded partial constructor use Pi, not a
	# separate argument checker. A closed constant function exercises node
	# reconstruction under the existing scoped HOTT/Pi action rules.
	for text in ["#import Nat; #import Zero; #import Pack; main := Pack Nat Zero;",
		"#import Nat; #import Zero; #import HeadSucc; main := HeadSucc Zero; main :: Nat;",
		"#import ConstantTwo; main := #Act ConstantTwo; main :: ConstantTwo == ConstantTwo;"]:
		source.write_text(text); run([compiler, "--imports", provider, source, program]); source.unlink()
		run([checker, program, "main"])
	# Required imported proof closures survive without original providers.
	for path in [raw, *work.glob("Nat.a"), *work.glob("Zero.a"), *work.glob("Succ.a"), *work.glob("Two.a"),
		*work.glob("PackType.a"), *work.glob("Pack.a"), *work.glob("ConstantTwo.a"), *work.glob("HeadSucc.a")]:
		path.unlink()
	run([checker, program, "main"])
	print("constructors-cli: native providers, dependent application, computed Nat values, head-mode replay/forgery rejection, inert I/O and source-free scoped action passed")
