#!/usr/bin/env python3
"""Exercise source-driven action planning and source-free native admission."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_bytes

compiler, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-rewrite-source-action-") as directory:
	work = pathlib.Path(directory)

	def run(args, valid=True):
		result = subprocess.run([str(arg) for arg in args], capture_output=True, timeout=60)
		assert (result.returncode == 0) == valid, (args, result.returncode, result.stdout, result.stderr)
		return result

	def compile_text(text, name, valid=True, root="main", providers=()):
		source, artifact, resaved = [work / (name + suffix) for suffix in [".p", ".a", "-resaved.a"]]
		source.write_text(text)
		artifact.write_bytes(b"previous artifact\n")
		arguments = [compiler]
		for provider in providers:
			arguments += ["--imports", provider]
		run([*arguments, source, artifact], valid)
		source.unlink()
		if not valid:
			assert artifact.read_bytes() == b"previous artifact\n"
			return artifact
		before = artifact.read_bytes()
		assert not any(marker in artifact_bytes(before) for marker in [b"#source_", b"#infer_", b"#elaboration_", b"#elaborate_", b"#proof_compile_"])
		run([checker, artifact, root])
		assert artifact.read_bytes() == before
		run([reader, artifact, resaved])
		assert resaved.read_bytes() == before
		run([checker, resaved, root])
		return artifact

	identity = "id := \\A:#U1 => A; "
	compile_text(identity + "main := #Act id; main :: id == id;", "identity")
	compile_text(identity + "main := (#Act id) @ @ (#Act @); main :: @ == @;", "identity-apply")
	compile_text("f := \\A:#U1 => @; main := #Act f; main :: f == f;", "constant")
	compile_text("f := \\A:#U1 => \\x:A => x; main := #Act f; main :: f == f;", "dependent-nested")
	compile_text("f := \\A:#U1 => \\B:#U1 => A; main := #Act f; main :: f == f;", "nested-capture")
	compile_text("f := \\A:#U1 => (\\B:#U1 => B) A; main := #Act f; main :: f == f;", "body-application")
	compile_text("main := \\A:#U1 => #Act (\\x:A => x);", "ambient-type")
	compile_text("main := \\A:#U1 => \\x:A => #Act (\\y:A => x);", "ambient-value")
	compile_text("main := \\A:#U1 => \\x:A => #Act (\\y:A => x); main :: (A:#U1)->(x:A)->((\\y:A => x)==(\\y:A => x));", "ambient-expectation")
	compile_text("f := \\A:#U1 => \\A:A => A; main := #Act f; main :: f == f;", "shadowing")
	# Accumulating abstract equality assumptions must not require higher Act on
	# assumptions unrelated to the operand. The nonconvertible x/y remain open.
	open_identity = "id := \\A:#U1 => A; main := \\x:#U1 => \\y:#U1 => \\p:(x==y) => "
	compile_text(open_identity + "(#Act id) x y p; main :: (x:#U1)->(y:#U1)->(p:(x==y))->x==y;", "equality-context")
	compile_text(open_identity + "(#Act (\\A:#U1 => A)) x y p; "
		"main :: (x:#U1)->(y:#U1)->(p:(x==y))->x==y;", "equality-context-literal")
	compile_text("main := \\A:#U1 => \\x:A => \\y:A => \\p:(x==y) => "
		"(#Act (\\z:A => z)) x y p;", "equality-context-dependent-prefix")
	compile_text(open_identity + "\\q:(x==y) => (#Act id) x y q; "
		"main :: (x:#U1)->(y:#U1)->(p:(x==y))->(q:(x==y))->x==y;", "accumulated-equality-context")
	compile_text(open_identity + "(#Act id) x y (#Act x);", "equality-context-wrong-endpoint", False)
	# Local action planning is ordinary saved IR, including its conservative
	# alternative. Resuming without the source must preserve exact creation keys.
	source, whole, pending, final = [work / name for name in ["local.p", "whole.a", "pending.a", "final.a"]]
	source.write_text(open_identity + "\\q:(x==y) => (#Act id) x y q;")
	def advance(input_, output, fuel):
		r = run([compiler, "--fuel", 1000000, fuel, input_, output])
		m = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert m, r.stdout
		return m[1], int(m[3])
	state, total = advance(source, whole, 1000000); assert state == b"compiled"
	for cut in sorted({17, total // 2, total - 1}):
		assert advance(source, pending, cut) == (b"pending", cut)
		assert advance(pending, final, total - cut)[0] == b"compiled"
		assert final.read_bytes() == whole.read_bytes()
	source.unlink()
	assert advance(pending, final, total)[0] == b"compiled"
	assert final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	compile_text(identity.replace("#U1", "#U18446744073709551614") + "main := #Act id; main :: id == id;", "maximal-bound")
	compile_text(identity.replace("#U1", "#U9999999999999999999999999999999999999999") + "main := #Act id; main :: id == id;", "unbounded-universe-action")
	computed = "family := \\A:#U2 => A; f := \\x:(family #U1) => x; main := #Act f; main :: f == f;"
	compile_text(computed, "computed-domain")
	compile_text("f := \\A:#U1 => #THUNK (#RETURN A); main := #Act f; main :: f == f;", "checked-quotation")
	compile_text("f := \\u:(#U (#F #UNSPECIFIED #empty_effects #U1)) => #FORCE u; main := #Act f; main :: f == f;", "partial-force")
	compile_text("f := \\u:(#U (#F #UNSPECIFIED #empty_effects #U1)) => #THUNK (#FORCE u); main := #Act f; main :: f == f;", "partial-quotation")
	for name, text in {
		"different-function": identity + "other := \\A:#U1 => @; main := #Act id; main :: id == other;",
		"wrong-domain": identity + "main := (#Act id) @ #U1 (#Act @);",
		"wrong-path": identity + "main := (#Act id) @ @ @;",
		"private-control": "main := #elaborate_action_v1;",
		"no-judgemental-eta": "D:=@\\u:#U (#F #UNSPECIFIED #empty_effects #U1)=>{point:(v:#U (#F #UNSPECIFIED #empty_effects #U1))->* v;}; main:=\\u:#U (#F #UNSPECIFIED #empty_effects #U1)=>#EXTRACT (D.point (#THUNK (#FORCE u))); main::(u:#U (#F #UNSPECIFIED #empty_effects #U1))->D u;",
	}.items():
		compile_text(text, name, False)

	provider = compile_text(identity + "action := #Act id;", "provider", root="action")
	consumer = compile_text("#import action; main := action @ @ (#Act @); main :: @ == @;", "consumer", providers=(provider,))
	provider.unlink()
	run([checker, consumer, "main"])

	# Context projections require genuine derivations and preserve every field.
	base = """#artifact v1; #binder x;
e := #proof_context_empty_v1; u := #proof_universe_v1 e #U1;
gx := #proof_context_extend_v1 e u x; v := #proof_variable_v1 gx x;
c := #proof_context_of_v1 v;
"""
	for name, text, valid in [
		("context-of", base + "main := #proof_claim_v1 c #context_judgement_v1 (#context_extend_v1 #context_empty_v1 #U1 x) (#context_extend_v1 #context_empty_v1 #U1 x) #no_classifier_v1; #root main main;", True),
		("parent-context", base + "main := #proof_context_parent_v1 c; #root main main;", True),
		("parent-empty", base + "main := #proof_context_parent_v1 e; #root main main;", False),
		("parent-value", base + "main := #proof_context_parent_v1 v; #root main main;", False),
		("forged-context", base + "main := #proof_context_of_v1 (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ @); #root main main;", False),
	]:
		native = work / (name + ".a")
		native.write_text(text)
		run([checker, native, "main"], valid)

print("source-action: owner-dispatched Pi/CBPV planning, scope-local Act under accumulated equality assumptions, exact source-free replay, dependent/ambient application and independent expectations passed")
