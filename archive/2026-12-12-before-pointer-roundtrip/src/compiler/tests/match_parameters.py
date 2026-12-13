#!/usr/bin/env python3
"""Check uniform source parameter completion without changing native schemas."""

import pathlib
import re
import subprocess
import sys
import tempfile

compiler, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixture = pathlib.Path(__file__).with_name("fixtures") / "function_graph_opaque_specialization.p"
original = fixture.read_text()
programs = {
	"original-comparator": original,
	"canonical-comparator": original.replace("bound answer self=>general_decision A R h bound answer",
		"left bound answer self=>general_decision A R left bound answer").replace(
		"@case0 bound=>decide h bound", "@call left bound=>decide left bound"),
	'generic-uniform': 'Bool:=@{false:*;true:*;};Box:=\\A:@=>@\\p:A=>{box:(x:A)->* x;};f:=\\A:@=>\\x:A=>\\b:Box A x=>b @(self=>Box A x) @box=>(Box A).box x;f::(A:@)->(x:A)->Box A x->Box A x;main:=f Bool Bool.false ((Box Bool).box Bool.false);main::Box Bool Bool.false;last_eq:=#Act main;last_eq::main==((Box Bool).box Bool.false);',
	'generic-two-prefixes': 'Bool:=@{false:*;true:*;};Pair:=\\A:@=>@\\p:A=>@\\q:A=>{pair:(x:A)->(y:A)->* x y;};f:=\\A:@=>\\x:A=>\\y:A=>\\b:Pair A x y=>b @(self=>Pair A x y) @pair=>(Pair A).pair x y;f::(A:@)->(x:A)->(y:A)->Pair A x y->Pair A x y;main:=f Bool Bool.false Bool.true ((Pair Bool).pair Bool.false Bool.true);last_eq:=#Act main;last_eq::main==((Pair Bool).pair Bool.false Bool.true);',
	'generic-multiple-constructors': 'Bool:=@{false:*;true:*;};Box:=\\A:@=>@\\p:A=>{first:(x:A)->* x;second:(x:A)->* x;};f:=\\A:@=>\\x:A=>\\b:Box A x=>b @(self=>Box A x) @first=>(Box A).first x @second=>(Box A).second x;f::(A:@)->(x:A)->Box A x->Box A x;main:=f Bool Bool.false ((Box Bool).second Bool.false);last_eq:=#Act main;last_eq::main==((Box Bool).second Bool.false);',
}
negative = {
	'wrong-index': 'Bool:=@{false:*;true:*;};Box:=\\A:@=>@\\p:A=>{box:(x:A)->* x;};f:=\\x:Bool=>\\y:Bool=>\\b:Box Bool x=>b @(self=>Box Bool x) @box=>(Box Bool).box y;f::(x:Bool)->(y:Bool)->Box Bool x->Box Bool x;',
	'foreign-label': 'Bool:=@{false:*;true:*;};D:=@{call:*;};f:=\\d:D=>d @case0=>Bool.true;f::D->Bool;',
	'nonuniform-prefix': 'Bool:=@{false:*;true:*;};D:=@\\p:Bool=>{box:* Bool.true;};f:=\\x:Bool=>\\d:D x=>d @(self=>D x) @box=>D.box;f::(x:Bool)->D x->D x;',
	"unknown-opaque-label": original.replace("@case0 bound", "@case1 bound"),
	"duplicate-alias": original.replace("@case0 bound=>decide h bound",
		"@case0 bound=>decide h bound @call bound=>decide h bound"),
	"wrong-opaque-proof": original.replace("@yes proof=>proof", "@yes proof=>Bool.true"),
}


def run(arguments, valid=True):
	result = subprocess.run(list(map(str, arguments)), capture_output=True, timeout=120)
	assert result.returncode == (0 if valid else 1), (arguments, result.returncode, result.stdout, result.stderr)
	return result


with tempfile.TemporaryDirectory(prefix="ir-match-parameters-") as directory:
	work = pathlib.Path(directory)
	for name, text in programs.items():
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		result = run([compiler, "--fuel", 1000000, 1000000, source, target])
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", result.stdout)[1])
		root = "last_eq" if "last_eq" in text else "f"
		run([checker, target, root])
		pending = work / "pending.a"
		for cut in sorted({0, total // 2, total - 1}):
			run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
			run([compiler, "--fuel", 1000000, total - cut, pending, pending])
			assert pending.read_bytes() == target.read_bytes(), (name, cut)
			source.write_text(text)
		projected = work / "projected.p"
		for cycle in range(3):
			run([reader, "--source", target, projected])
			output = projected.read_text()
			assert "::" in output and all(x not in output for x in ["#object", "#binder", ":::", "elaboration_"]), output
			run([compiler, projected, target]); projected.unlink()
			run([checker, target, root])
		print("match-parameters:", name, "native checking, exact source-free replay and three source cycles passed", flush=True)

	for name, text in negative.items():
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], False)
		assert target.read_bytes() == b"previous output\n", name

	text = programs["generic-multiple-constructors"]
	provider_text, client_text = text.split("main:=", 1)
	source, provider, client, target = [work / x for x in ["provider.p", "provider.a", "client.p", "client.a"]]
	source.write_text(provider_text); run([compiler, source, provider]); source.unlink()
	client.write_text("#import Bool;#import Box;#import f;main:=" + client_text)
	run([compiler, "--imports", provider, client, target]); client.unlink()
	run([checker, target, "last_eq"])
	print(f"match-parameters: {len(programs)} positives, {len(negative)} semantic rejections, exact replay, source cycles and artifact-only import passed")
