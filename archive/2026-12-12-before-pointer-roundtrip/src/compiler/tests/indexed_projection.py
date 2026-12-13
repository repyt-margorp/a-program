#!/usr/bin/env python3
"""Check constructor-index motive inference through public IR clients."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixture = pathlib.Path(__file__).with_name("fixtures") / "indexed_projection.p"
source_text = artifact_text(fixture)
nat = "Nat:=@{zero:*;succ:*->*;};"
boolean = "Bool:=@{false:*;true:*;};"
declarations = source_text[:source_text.index("head :=")]
head_definition = source_text[source_text.index("head :="):source_text.index("tail :=")]

with tempfile.TemporaryDirectory(prefix="ir-indexed-projection-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=240)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(text, name="input"):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		r = run([compiler, "--fuel", 3000000, 3000000, source, native])
		match = re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)
		assert match, r.stdout
		return source, native, int(match[1])

	def compare(native, left_label, right_label, equal=True):
		text, _, roots, spine, _ = graph(native)
		for name, label in [("actual_nf", left_label), ("expected_nf", right_label)]:
			text += f"#root {name} (#proof_reduce_v1 {spine(roots[label])[1][0]});\n"
		request, left, both = [work / n for n in ["request.a", "left.a", "both.a"]]
		request.write_text(text)
		run([solver, request, "actual_nf", left, 1000000, 1000000])
		run([solver, left, "expected_nf", both, 1000000, 1000000])
		text, _, roots, spine, _ = graph(both)
		actual = spine(roots["actual_nf"])[1][0]
		expected = spine(spine(roots["expected_nf"])[1][1])[1]
		both.write_text(text + f"#root same (#proof_claim_v1 {actual} {' '.join(expected)});\n")
		run([checker, both, "same"], 0 if equal else 1)

	source, native, total = compile_text(source_text)
	for label in ["head", "tail", "main", "tail_result"]:
		run([checker, native, label])
	assert not any(marker in artifact_bytes(native) for marker in
		[b"#data_match_", b"#elaboration_match_", b"#data_declaration_"])
	compare(native, "main", "expected")
	compare(native, "tail_result", "tail_expected")
	compare(native, "main", "wrong", False)

	# Assertions are post-checks, never the source of an inferred motive.
	_, unasserted, _ = compile_text(re.sub(r"(?m)^\w+ :: [^;]*;", "", source_text), "unasserted")
	compare(unasserted, "main", "expected")

	# The rule also covers a zero-field index constructor and ordinary names.
	zero = nat + "D:=@\\n:Nat=>{base:Nat->* Nat.zero;step:(k:Nat)->Nat->* (Nat.succ k);};"
	zero += "take:=\\p:D Nat.zero=>p @base x=>x;main:=take (D.base (Nat.succ Nat.zero));expected:=Nat.succ Nat.zero;"
	_, zero_native, _ = compile_text(zero, "zero")
	compare(zero_native, "main", "expected")

	bad = [
		# Omitted constructors that overlap the selected index are reachable.
		declarations.replace("nil:* (List A).nil;", "nil:* (List A).nil;other:(h:A)->(t:List A)->* ((List A).cons h t);") + head_definition,
		# An unknown index is not an impossible branch.
		declarations.replace("nil:* (List A).nil;", "nil:* (List A).nil;other:(xs:List A)->* xs;") + head_definition,
		# A generic index supplies no known constructor to justify omission.
		declarations + "bad:=\\A:@=>\\P:A->@=>\\xs:List A=>\\p:All A P xs=>p @cons h t ph pt=>ph;",
		# The selected branch cannot lie about its field's classifier.
		declarations + head_definition.replace("->P h;", "->Nat;"),
		# Preserve nominal declarations even when their schemas are identical.
		source_text + "Other:=@{zero:*;succ:*->*;};main::Other;",
		# A non-index evidence binder may not escape into an index-only motive.
		nat + "D:=@\\n:Nat=>{base:* Nat.zero;step:(k:Nat)->(A:@)->A->* (Nat.succ k);};"
		"bad:=\\k:Nat=>\\p:D (Nat.succ k)=>p @step n A x=>x;",
		# No partial computation is extracted to populate the type-code function.
		nat + "D:=@\\n:Nat=>{base:* Nat.zero;step:(k:Nat)->#U (#F #UNSPECIFIED #empty_effects Nat)->* (Nat.succ k);};"
		"bad:=\\k:Nat=>\\p:D (Nat.succ k)=>p @step n q=>#FORCE q;",
	]
	for number, text in enumerate(bad):
		invalid, output = work / "bad.p", work / "bad.a"
		invalid.write_text(text); output.write_bytes(b"previous output\n")
		run([compiler, invalid, output], 1)
		assert output.read_bytes() == b"previous output\n", number

	pending, inert, resumed = [work / n for n in ["pending.a", "inert.a", "resumed.a"]]
	for cut in sorted({0, total // 2, total - 1}):
		source.write_text(source_text)
		r = run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
		assert f"pending: validation=3 work={cut};".encode() in r.stdout, r.stdout
		run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
		run([compiler, "--fuel", 1000000, total - cut, inert, resumed])
		assert resumed.read_bytes() == native.read_bytes(), cut
	run([checker, resumed, "head"])

	# The same candidate is abstracted over the preceding dependent indices.
	dependent_text = artifact_text(fixture.with_name("dependent_indexed_projection.p"))
	dependent_source, dependent, dependent_work = compile_text(dependent_text, "dependent")
	dependent_source.unlink()
	for label in ["head", "tail", "main", "tail_result"]:
		run([checker, dependent, label])
	compare(dependent, "main", "expected")
	compare(dependent, "tail_result", "tail_expected")
	compare(dependent, "main", "wrong", False)
	for cut in sorted({dependent_work // 2, dependent_work - 1}):
		dependent_source.write_text(dependent_text)
		run([compiler, "--fuel", 3000000, cut, dependent_source, pending]); dependent_source.unlink()
		run([reader, pending, inert]); assert pending.read_bytes() == inert.read_bytes()
		run([compiler, "--fuel", 3000000, dependent_work - cut, inert, resumed])
		assert resumed.read_bytes() == dependent.read_bytes(), cut
	invalid, output = work / "bad.p", work / "bad.a"
	invalid.write_text(dependent_text + "tail_result :: SizedAll Nat (&predicate) Nat.zero (SizedList Nat).nil;")
	output.write_bytes(b"previous output\n"); run([compiler, invalid, output], 1)
	assert output.read_bytes() == b"previous output\n"
	print("indexed-projection: original omitted All head/tail, checked native results, distinct witnesses, "
		"unasserted inference, zero-field indices, reachable/unknown/escaping/partial/nominal rejection "
		"and exact source-free zero/half/last replay; dependent SizedAll projections/results and half/last replay passed")
