#!/usr/bin/env python3
"""Check ordinary indexed context generalization through public IR clients."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixture = pathlib.Path(__file__).with_name("fixtures") / "context_refinement.p"
program = artifact_text(fixture)

with tempfile.TemporaryDirectory(prefix="ir-context-refinement-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	source, native = work / "input.p", work / "whole.a"
	source.write_text(program)
	r = run([compiler, "--fuel", 2000000, 2000000, source, native])
	total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	for root in ["transport", "twice", "main", "second", "truth", "first", "second_token", "rebuild", "transport_eq", "proof_again", "chain"]:
		run([checker, native, root])

	def compare(left, right, equal=True):
		text, _, roots, spine, _ = graph(native)
		for label, root in [("actual_nf", left), ("expected_nf", right)]:
			text += f"#root {label} (#proof_reduce_v1 {spine(roots[root])[1][0]});\n"
		request, first, both = [work / n for n in ["request.a", "first.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "actual_nf", first, 2000000, 2000000])
		run([solver, first, "expected_nf", both, 2000000, 2000000])
		text, _, roots, spine, _ = graph(both)
		proof = spine(roots["actual_nf"])[1][0]
		sequent = spine(spine(roots["expected_nf"])[1][1])[1]
		both.write_text(text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
		run([checker, both, "same"], 0 if equal else 1)

	for left, right in [("main", "expected"), ("second", "second_expected"),
		("truth", "truth_expected"), ("first", "first_expected"),
		("second_token", "second_token_expected"), ("proof_again", "proof_expected"),
		("chain", "chain_expected")]:
		compare(left, right)
	compare("first", "second_token_expected", False)
	compare("second", "expected", False)

	# Candidate construction may change scopes, but every actual branch and
	# call still needs native evidence. These are not unreachable branches.
	bad = [
		program.replace("@refl z=>q;", "@refl z=>Nat.zero;", 1),
		program.replace("@refl z=>f q;", "@refl z=>q;", 1).replace(
			"twice::(A:@)->(P:A->@)->(x:A)->(y:A)->P x->(P y->P y)->Eq A x y->P y;",
			"twice::(A:@)->(P:A->@)->(x:A)->(y:A)->P x->(P y->P y)->Eq A x y->Nat;"),
		program.replace("@refl z=>q;", "@refl z=>*z;", 1),
		program + "bad:=transport Bool P Bool.false Bool.true (Nat.succ Nat.zero) ((Eq Bool).refl Bool.false);",
		program + "bad:=transport Bool P Bool.false Bool.false Bool.true ((Eq Bool).refl Bool.false);",
		program + "Other:=\\A:@=>@\\l:A=>@\\r:A=>{refl:(z:A)->* z z;};bad:=transport Bool P Bool.false Bool.false Nat.zero ((Other Bool).refl Bool.false);",
	]
	for number, text in enumerate(bad):
		source.write_text(text)
		target = work / "invalid.a"; target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1)
		assert target.read_bytes() == b"previous output\n", number

	pending, inert, resumed = [work / n for n in ["pending.a", "inert.a", "resumed.a"]]
	for cut in sorted({0, total // 2, total - 1}):
		source.write_text(program)
		run([compiler, "--fuel", 2000000, cut, source, pending]); source.unlink()
		run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
		run([compiler, "--fuel", 2000000, total - cut, inert, resumed])
		assert resumed.read_bytes() == native.read_bytes(), cut
		run([checker, resumed, "main"])

	# A constructor in the index needs an ordinary type-code motive. The
	# original ambient value is passed to the corresponding specialized branch.
	constructor = artifact_text(fixture.with_name("constructor_context.p"))
	constructor += ("second:=use (\\n:Nat=>Nat) (\\k:Nat=>\\x:Nat=>Nat.succ x) "
		"Nat.zero (Nat.succ (Nat.succ Nat.zero)) (Step.step Nat.zero);"
		"second_expected:=Nat.succ (Nat.succ (Nat.succ Nat.zero));")
	source.write_text(constructor)
	r = run([compiler, "--fuel", 2000000, 2000000, source, native])
	constructor_work = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	for label in ["use", "main", "second"]:
		run([checker, native, label])
	compare("main", "expected")
	compare("second", "second_expected")
	compare("second", "expected", False)
	for cut in sorted({0, constructor_work // 2, constructor_work - 1}):
		source.write_text(constructor)
		run([compiler, "--fuel", 2000000, cut, source, pending]); source.unlink()
		run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
		run([compiler, "--fuel", 2000000, constructor_work - cut, inert, resumed])
		assert resumed.read_bytes() == native.read_bytes(), cut

	# The type-code universe comes from a checked formation, including U1.
	high = constructor[:constructor.index("main:=")].replace("P:Nat->@", "P:Nat->#U1")
	high += ("main:=use (\\n:Nat=>#U0) (\\k:Nat=>\\x:#U0=>Nat.succ Nat.zero) "
		"Nat.zero Nat (Step.step Nat.zero);expected:=Nat.succ Nat.zero;")
	source.write_text(high)
	run([compiler, "--fuel", 2000000, 2000000, source, native])
	run([checker, native, "main"]); compare("main", "expected")

	# Both indices matter here: the motive is omitted, the return type follows
	# the first index, and the ambient value follows the successor in the second.
	inferred = artifact_text(fixture.with_name("constructor_context_inferred.p"))
	source.write_text(inferred)
	r = run([compiler, "--fuel", 2000000, 2000000, source, native])
	inferred_work = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	for label in ["use", "main", "second"]:
		run([checker, native, label])
	compare("main", "expected"); compare("second", "second_expected")
	compare("second", "expected", False)
	run([compiler, "--fuel", 2000000, inferred_work // 2, source, pending]); source.unlink()
	run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
	run([compiler, "--fuel", 2000000, inferred_work - inferred_work // 2, inert, resumed])
	assert resumed.read_bytes() == native.read_bytes()

	# The second ambient argument's domain depends on the first one; their
	# exact witness and declaration survive constructor specialization.
	multiple = artifact_text(fixture.with_name("constructor_context_multiple.p"))
	source.write_text(multiple)
	r = run([compiler, "--fuel", 2000000, 2000000, source, native])
	multiple_work = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([checker, native, "use"]); compare("main", "expected")
	run([compiler, "--fuel", 2000000, multiple_work // 2, source, pending]); source.unlink()
	run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
	run([compiler, "--fuel", 2000000, multiple_work - multiple_work // 2, inert, resumed])
	assert resumed.read_bytes() == native.read_bytes()
	wrong_witness = multiple.replace("((Eq Nat).refl (Nat.succ Nat.zero))", "((Eq Nat).refl Nat.zero)")
	assert wrong_witness != multiple
	source.write_text(wrong_witness); native.write_bytes(b"previous output\n")
	run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n"

	for invalid in [
		constructor.replace("@step k=>f k q;", "@step k=>f k Nat.zero;"),
		constructor + "bad:=use (\\n:Nat=>Nat) (\\k:Nat=>\\x:Nat=>x) Nat.zero Nat.zero (Step.step (Nat.succ Nat.zero));",
		constructor + "Other:=@\\n:Nat=>{step:(k:Nat)->* (Nat.succ k);};"
			"bad:=use (\\n:Nat=>Nat) (\\k:Nat=>\\x:Nat=>x) Nat.zero Nat.zero (Other.step Nat.zero);",
	]:
		source.write_text(invalid); native.write_bytes(b"previous output\n")
		run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n"

	# Context generalization also changes every recursive IH telescope. Its
	# authored interface must be restored after the shared pointwise prefix.
	for name, labels in [
		("context_recursive_pointwise.p", ["fold", "result"]),
		("context_recursive_graph.p", ["f", "trace", "result"]),
		("context_recursive_constructor.p", ["use", "result"]),
	]:
		program = artifact_text(fixture.with_name(name))
		source.write_text(program)
		r = run([compiler, "--fuel", 2000000, 2000000, source, native])
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
		for label in labels:
			run([checker, native, label])
		compare("result", "expected")
		for cut in sorted({0, total // 2, total - 1}):
			source.write_text(program)
			run([compiler, "--fuel", 2000000, cut, source, pending]); source.unlink()
			run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
			run([compiler, "--fuel", 2000000, total - cut, inert, resumed])
			assert resumed.read_bytes() == native.read_bytes(), (name, cut)
			run([checker, resumed, labels[0]])
		for cycle in range(3):
			run([reader, "--source", native, source])
			recovered = source.read_text()
			assert not re.search(r"#(?:object|binder|root|artifact)\b", recovered)
			assert labels[0] + " :=" in recovered or labels[0] + ":=" in recovered
			run([compiler, "--fuel", 2000000, 2000000, source, resumed])
			run([checker, resumed, labels[0]])
			native.write_bytes(resumed.read_bytes()); compare("result", "expected")
		if name == "context_recursive_pointwise.p":
			invalid = [program.replace("@node down=>*down x", "@node down=>*down Bool.false"),
				program + "result::Tree Bool;"]
		elif name == "context_recursive_graph.p":
			invalid = [program.replace("(G.case0 Bool (List Bool).nil)",
				"(G.case0 Bool ((List Bool).cons Bool.false (List Bool).nil))"),
				program.replace("Token:=@{token:*;};", "Token:=@{token:*;};Foreign:=@{token:*;};")
					.replace("Token.token", "Foreign.token")]
		else:
			invalid = [program.replace("D.leaf Nat.zero", "D.leaf (Nat.succ Nat.zero)"),
				program + "result::D (Nat.succ Nat.zero);"]
		for text in invalid:
			assert text != program
			source.write_text(text); native.write_bytes(b"previous output\n")
			run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n"

	# A parent's P (succ k) cannot serve the recursive child's P k. The
	# internal IH adaptation supplies proposals, never transport evidence.
	invalid = ("Nat:=@{zero:*;succ:*->*;};"
		"D:=@\\n:Nat=>{base:* Nat.zero;more:(k:Nat)->* k->* (Nat.succ k);};"
		"bad:=\\P:Nat->@=>\\n:Nat=>\\q:P n=>\\d:D n=>d @(at self=>P at) "
		"@base=>q @more k child=>*child;"
		"bad::(P:Nat->@)->(n:Nat)->P n->D n->P n;")
	source.write_text(invalid); native.write_bytes(b"previous output\n")
	run([compiler, source, native], 1); assert native.read_bytes() == b"previous output\n"

	print("context-refinement: generic indexed transport, two dependent ambient arguments, "
		"constructor indices and U1, recursive ambient and pointwise IHs, nonempty graph proofs, actual distinct values, native checks, wrong-body/endpoint/nominal/IH rejection "
		"and exact source-free zero/half/last replay passed")
