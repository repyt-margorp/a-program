#!/usr/bin/env python3
"""Check native recursive graph proofs, origins, source projection and replay."""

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


nat = "Nat:=@{zero:*;succ:*->*;};"
fold = nat + "f:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;G:=@f;"
programs = {
	"unused-ih": nat + "f:=\\n:Nat=>n @zero=>Nat.zero @succ k=>k;G:=@f;"
		"w:=G.case1 Nat.zero;w::G (Nat.succ Nat.zero) Nat.zero;",
	"fold": fold + "w:=G.case1 Nat.zero Nat.zero G.case0;w::G (Nat.succ Nat.zero) (Nat.succ Nat.zero);",
	"list-length": nat + "List:=@{nil:*;cons:Nat->*->*;};"
		"f:=\\xs:List=>xs @nil=>Nat.zero @cons x tail=>Nat.succ *tail;G:=@f;"
		"w:=G.case1 Nat.zero List.nil Nat.zero G.case0;w::G (List.cons Nat.zero List.nil) (Nat.succ Nat.zero);",
	"soundness": fold + "w:=\\n:Nat=>\\r:Nat=>\\p:G n r=>p @(i j self=>(#EXTRACT(f i))==j) "
		"@case0=>#Act Nat.zero @case1 k r q=>(#Act Nat.succ) (#EXTRACT(f k)) r *q;"
		"w::(n:Nat)->(r:Nat)->G n r->(#EXTRACT(f n))==r;",
	"completeness": fold + "w:=\\n:Nat=>n @(x=>G x (#EXTRACT(f x))) @zero=>G.case0 "
		"@succ k=>G.case1 k (#EXTRACT(f k)) *k;w::(n:Nat)->G n (#EXTRACT(f n));",
	"pi-tail": nat + "f:=\\n:Nat=>n @(x=>Nat->Nat) @zero=>\\x:Nat=>x "
		"@succ k=>\\x:Nat=>Nat.succ (*k x);G:=@f;"
		"w:=G.case1 Nat.zero Nat.zero Nat.zero (G.case0 Nat.zero);"
		"w::G (Nat.succ Nat.zero) Nat.zero (Nat.succ Nat.zero);",
	"duplicate": nat + "D:=@{leaf:*;node:*->*->*;};"
		"f:=\\n:Nat=>n @zero=>D.leaf @succ k=>D.node *k *k;G:=@f;"
		"w:=G.case1 Nat.zero D.leaf G.case0 D.leaf G.case0;"
		"w::G (Nat.succ Nat.zero) (D.node D.leaf D.leaf);",
	"higher-order": "Bool:=@{false:*;true:*;};" + nat + "Tree:=@{leaf:*;branch:(Bool->*)->*;};"
		"f:=\\t:Tree=>t @leaf=>Nat.zero @branch children=>Nat.succ (*children Bool.false);G:=@f;"
		"w:=\\children:Bool->Tree=>\\r:Nat=>\\q:G (#EXTRACT(children Bool.false)) r=>"
		"G.case1 children (#EXTRACT(children Bool.false)) ((@children).call Bool.false) r q;"
		"w::(children:Bool->Tree)->(r:Nat)->G (#EXTRACT(children Bool.false)) r->"
		"G (Tree.branch children) (Nat.succ r);",
}


for name, fixture in [("nested-indexed", "graph_nested_indexed_recursion.p"),
	("acc-indexed", "graph_acc_indexed_recursion.p")]:
	programs[name] = pathlib.Path(__file__).with_name("fixtures").joinpath(fixture).read_text()


for name, fixture in [("dependent-position", "graph_dependent_position.p"),
	("named-type-argument", "graph_named_type_argument.p"), ("opaque-type-argument", "graph_opaque_type_argument.p")]:
	programs[name] = pathlib.Path(__file__).with_name("fixtures").joinpath(fixture).read_text()

negative = {
	"wrong-child": fold + "w:=G.case1 (Nat.succ Nat.zero) Nat.zero G.case0;",
	"wrong-result": fold + "w:=G.case1 Nat.zero (Nat.succ Nat.zero) G.case0;",
	"missing-premise": fold + "w:=G.case1 Nat.zero Nat.zero;w::G (Nat.succ Nat.zero) (Nat.succ Nat.zero);",
	"foreign-origin": fold + "g:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;H:=@g;"
		"w:=G.case1 Nat.zero Nat.zero H.case0;",
	"duplicate-missing": programs["duplicate"].split("w:=")[0] +
		"w:=G.case1 Nat.zero D.leaf G.case0;w::G (Nat.succ Nat.zero) (D.node D.leaf D.leaf);",
	"wrong-family": fold + "Other:=@{zero:*;succ:*->*;};"
		"w:=G.case1 Other.zero Nat.zero G.case0;",
	"higher-order-foreign-child": programs["higher-order"].split("w:=")[0] +
		"w:=\\children:Bool->Tree=>\\r:Nat=>\\q:G (#EXTRACT(children Bool.true)) r=>"
		"G.case1 children (#EXTRACT(children Bool.false)) ((@children).call Bool.false) r q;",
}


negative["dependent-position-wrong-child"] = programs["dependent-position"].replace(
	"\\q:G (#EXTRACT(g Nat Nat.zero)) r=>", "\\q:G (#EXTRACT(g Nat (Nat.succ Nat.zero))) r=>", 1)
negative["acc-wrong-result"] = programs["acc-indexed"].replace("(D.cons m tail) (Nat.succ r);", "(D.cons m tail) r;")
negative["acc-wrong-edge"] = programs["acc-indexed"].replace("down m (LT.step m)", "down m (LT.step (Nat.succ m))")

with tempfile.TemporaryDirectory(prefix="a-program-recursive-graphs-") as directory:
	work = pathlib.Path(directory)
	for name, text in programs.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		result = run([compiler, "--fuel", 1000000, 1000000, source, native])
		assert b"compiled:" in result.stdout, result.stdout
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", result.stdout)[1])
		run([checker, native, "G"])
		if "w:=" in text: run([checker, native, "w"])
		if name in ["fold", "pi-tail", "higher-order", "nested-indexed", "acc-indexed", "dependent-position"]:
			pending, resumed = work / "pending.a", work / "resumed.a"
			for cut in [total // 2, total - 1]:
				run([compiler, "--fuel", 1000000, cut, source, pending])
				run([reader, pending, resumed]); assert pending.read_bytes() == resumed.read_bytes()
				run([compiler, "--fuel", 1000000, total - cut, resumed, resumed])
				assert native.read_bytes() == resumed.read_bytes(), (name, cut)
			run([compiler, "--fuel", 1000000, total // 2, source, pending]); source.unlink()
			run([compiler, "--fuel", 1000000, total - total // 2, pending, resumed])
			assert native.read_bytes() == resumed.read_bytes(), name
			for cycle in range(3):
				run([reader, "--source", native, source])
				projected = source.read_text()
				assert "#binder" not in projected and "#object" not in projected and "elaboration_graph_" not in projected
				run([compiler, source, native]); source.unlink()
				run([checker, native, "G"])
				if "w:=" in text: run([checker, native, "w"])
		print("recursive-graph:", name, "native proofs and applicable replay/source checks passed", flush=True)

	for name, text in negative.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); native.write_bytes(b"previous output\n")
		run([compiler, source, native], valid=False)
		assert native.read_bytes() == b"previous output\n", name
	print(f"recursive graphs: {len(programs)} positive programs, {len(negative)} semantic rejections, exact source-free replay and three source cycles passed")
