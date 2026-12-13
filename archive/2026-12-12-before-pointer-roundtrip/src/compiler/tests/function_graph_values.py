#!/usr/bin/env python3
"""Check delayed values and computed cases through native graph proofs."""

import pathlib
import re
import subprocess
import sys
import tempfile

compiler, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]


def run(command, valid=True):
	result = subprocess.run(list(map(str, command)), capture_output=True, timeout=180)
	assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
	return result


programs = {
	'latent-recursion': 'graph_latent_recursion.p',
	'constructor-code': 'graph_constructor_code.p',
	'returned-code': 'graph_returned_code.p',
	'latent-partial': 'graph_latent_partial.p',
	'latent-named': 'graph_latent_named.p',
	'stored-partial-code': 'graph_stored_partial_code.p',
	'constructor-context': 'graph_constructor_context.p',
	'computed-constructor': 'graph_computed_constructor.p',
	'computed-pi-tail': 'graph_computed_pi_tail.p',
	'nested-computed': 'graph_nested_computed.p',
	'computed-opaque': 'graph_computed_opaque.p',
	'computed-named': 'graph_computed_named.p',
	'observed-recursive-case': 'graph_observed_recursive_case.p',
	'observed-named-case': 'graph_observed_named_case.p',
}
programs = {name: pathlib.Path(__file__).with_name("fixtures").joinpath(fixture).read_text()
	for name, fixture in programs.items()}

negative = {
	"partial-callee-not-graph": "Bool:=@{false:*;true:*;};"
		"f:=\\g:#U (Bool->#F #UNSPECIFIED #empty_effects Bool)=>@g;",
	"delayed-wrong-value": programs["returned-code"].replace("w::(x:Bool)->G x &(\\y:Bool=>x);",
		"w::(x:Bool)->G x &(\\y:Bool=>Bool.true);"),
	"computed-wrong-result": programs["computed-opaque"].replace("->G g x Bool.true;", "->G g x Bool.false;"),
	"computed-wrong-premise": programs["computed-opaque"].replace("\\q:(@g) x Bool.false=>", "\\q:(@g) x Bool.true=>"),
	"observed-foreign-helper": programs["observed-named-case"].replace("f:=", "other:=\\b:Bool=>Box.box b;f:=", 1).replace("((@make).case0 b)", "((@other).case0 b)"),
	"observed-wrong-result": programs["observed-recursive-case"].replace("->G xs v;", "->G xs (Nat.succ v);"),
	"computed-foreign-origin": programs["computed-opaque"].replace("f:=", "other:=\\b:Bool=>b;f:=", 1).replace(
		"\\q:(@g) x Bool.false=>", "\\q:(@other) x Bool.false=>"),
}
assert all(text != programs["computed-opaque"] for name, text in negative.items() if name.startswith("computed"))
assert negative["delayed-wrong-value"] != programs["returned-code"]

with tempfile.TemporaryDirectory(prefix="a-program-graph-values-") as directory:
	work = pathlib.Path(directory)
	for name, text in programs.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		result = run([compiler, "--fuel", 1000000, 1000000, source, native])
		assert b"compiled:" in result.stdout, result.stdout
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", result.stdout)[1])
		run([checker, native, "G"]); run([checker, native, "w"])
		if name in ["latent-recursion", "nested-computed", "constructor-context", "computed-constructor", "computed-pi-tail", "observed-recursive-case", "observed-named-case"]:
			pending, resumed = work / "pending.a", work / "resumed.a"
			cut = total // 2
			run([compiler, "--fuel", 1000000, cut, source, pending])
			run([reader, pending, resumed]); assert pending.read_bytes() == resumed.read_bytes()
			source.unlink()
			run([compiler, "--fuel", 1000000, total - cut, pending, resumed])
			assert native.read_bytes() == resumed.read_bytes(), name
			for cycle in range(3):
				run([reader, "--source", native, source])
				projected = source.read_text()
				assert "#binder" not in projected and "#object" not in projected and "elaboration_graph_" not in projected
				run([compiler, source, native]); source.unlink()
				run([checker, native, "G"]); run([checker, native, "w"])
		print("graph-value:", name, "native proofs and applicable replay/source checks passed", flush=True)
	for name, text in negative.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); native.write_bytes(b"previous output\n")
		run([compiler, source, native], valid=False)
		assert native.read_bytes() == b"previous output\n", name
	print(f"graph values: {len(programs)} positive programs, {len(negative)} semantic rejections, exact source-free replay and three source cycles passed")
