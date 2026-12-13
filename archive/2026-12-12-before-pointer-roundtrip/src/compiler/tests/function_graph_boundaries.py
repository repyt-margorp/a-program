#!/usr/bin/env python3
"""Check typed helper locality through wrappers, sequencing and saved work."""

import pathlib
import re
import subprocess
import sys
import tempfile

compiler, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
fixtures = pathlib.Path(__file__).with_name("fixtures")


def run(command, valid=True):
	result = subprocess.run(list(map(str, command)), capture_output=True, timeout=180)
	assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
	return result


original = (fixtures / "function_graph_helper_locality.p").read_text()
forwarded = original.replace("f :=", "wrapper := \\n : Nat => helper n;\nf :=", 1).replace(
	"=> helper n;\nmain", "=> wrapper n;\nmain")
sequenced = forwarded.replace("wrapper := \\n : Nat => helper n;", "wrapper := \\n : Nat => { copy := n; helper copy; };")
partial = original.replace("helper := \\n : Nat =>", "poly := \\A : @ => \\n : Nat =>").replace(
	"f :=", "helper := poly Nat;\nf :=", 1)
programs = {"direct": original, "forwarded": forwarded, "sequenced": sequenced, "partial": partial,
	"sequenced-partial": partial.replace("f :=", "wrapper := \\n : Nat => { copy := n; helper copy; };\nf :=", 1).replace(
		"=> helper n;\nmain", "=> wrapper n;\nmain")}
for name in programs:
	programs[name] += "last_eq:=#Act last;last_eq::last==(Nat.succ Nat.zero);"

nat = "Nat:=@{zero:*;succ:*->*;};"
helper = "helper:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ k;"
fixed = nat + "Bool:=@{false:*;true:*;};" + helper + \
	"f:=\\b:Bool=>\\n:Nat=>b @false=>helper n @true=>Nat.succ (helper n);G:=@f;" \
	"w:=\\n:Nat=>\\r:Nat=>\\p:(@helper) n r=>G.case0 n r p;" \
	"w::(n:Nat)->(r:Nat)->(@helper) n r->G Bool.false n r;"
programs["fixed"] = fixed
programs["sequenced-fixed"] = fixed.replace(helper,
	"helper:=\\n:Nat=>{copy:=n;copy @zero=>Nat.zero @succ k=>Nat.succ k;};")
recursive = nat + "helper:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;" \
	"f:=\\x:Nat=>x @zero=>Nat.zero @succ n=>helper n;G:=@f;" \
	"w:=\\n:Nat=>\\r:Nat=>\\p:(@helper) n r=>G.case1 n r p;" \
	"w::(n:Nat)->(r:Nat)->(@helper) n r->G (Nat.succ n) r;"
programs["recursive-helper"] = recursive
programs["returned-callable"] = (fixtures / "function_graph_returned_function_call.p").read_text()
programs["dependent-position"] = (fixtures / "graph_dependent_position.p").read_text()

negative = {
	"wrong-result": programs["sequenced"].replace("last==(Nat.succ Nat.zero)", "last==Nat.zero"),
	"foreign-recursive-helper": recursive.replace("f:=", "other:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;f:=", 1).replace(
		"\\p:(@helper) n r=>", "\\p:(@other) n r=>"),
	"missing-branch": original.replace("\n\t@case2 k => Nat.succ k", ""),
}

with tempfile.TemporaryDirectory(prefix="a-program-helper-boundaries-") as directory:
	work = pathlib.Path(directory)
	for name, text in programs.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text)
		result = run([compiler, "--fuel", 1000000, 1000000, source, native])
		assert b"compiled:" in result.stdout, result.stdout
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", result.stdout)[1])
		root = "last_eq" if "last_eq:=" in text else "w"
		run([checker, native, root])
		if name in ["sequenced", "sequenced-partial", "sequenced-fixed"]:
			pending = work / "pending.a"
			for cut in [0, total // 2, total - 1]:
				run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
				run([compiler, "--fuel", 1000000, total - cut, pending, pending])
				assert native.read_bytes() == pending.read_bytes(), (name, cut)
				source.write_text(text)
			projected = work / "projected.p"
			for cycle in range(3):
				run([reader, "--source", native, projected])
				output = projected.read_text()
				assert all(token not in output for token in ["#binder", "#object", "elaboration_graph_", ":::"]), output
				assert "::" in output, output
				run([compiler, projected, native]); projected.unlink()
				run([checker, native, root])
		print("typed-helper-boundary:", name, "native checking and applicable replay/source cycles passed", flush=True)

	for name, text in negative.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); native.write_bytes(b"previous output\n")
		run([compiler, source, native], valid=False)
		assert native.read_bytes() == b"previous output\n", name

	# Artifact providers require explicit source imports; source files can be gone.
	prefix, client_text = programs["sequenced-partial"].split("read :=", 1)
	provider_source, provider = work / "provider.p", work / "provider.a"
	provider_source.write_text(prefix); run([compiler, provider_source, provider]); provider_source.unlink()
	client, native = work / "client.p", work / "client.a"
	client.write_text("#import Nat;#import poly;#import helper;#import wrapper;#import f;#import main;read :=" + client_text)
	run([compiler, "--imports", provider, client, native]); client.unlink()
	run([checker, native, "last_eq"])
	print(f"typed helper boundaries: {len(programs)} positives, {len(negative)} semantic rejections, exact source-free replay, three source cycles and an artifact-only client passed")
