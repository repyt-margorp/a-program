#!/usr/bin/env python3
"""Qualify generated native calls against the admitted native computation."""

import argparse
import hashlib
import itertools
import json
import pathlib
import random
import re
import subprocess
import sys
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "compiler" / "tests"))
from artifact import graph

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("backend", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("compiler", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("reader", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--work", required=True, type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--actual-artifact", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--model-fault", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--san", action="store_true")
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=True)
root = pathlib.Path(__file__).resolve().parent
records = []
flags = ["-std=c11", "-Wall", "-Wextra", "-Werror"] + (["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"] if args.san else ["-O2"])


def run(command, expected=0, stdout=None):
	start = time.monotonic()
	result = subprocess.run(list(map(str, command)), capture_output=True, timeout=900)
	record = {"command": list(map(str, command)), "seconds": time.monotonic() - start,
		"exit_code": result.returncode, "stderr": result.stderr.decode(errors="replace")}
	if len(result.stdout) < 12000:
		record["stdout"] = result.stdout.decode(errors="replace")
	records.append(record)
	(args.work / "commands.json").write_text(json.dumps(records, indent=2) + "\n")
	assert (result.returncode == expected if expected is not None else result.returncode != 0), record
	if stdout is not None:
		assert result.stdout == stdout, (record, result.stdout, stdout)
	return result


base = "Nat:=@{zero:*;succ:*->*;};List:=@{nil:*;cons:Nat->*->*;};"
programs = {
	"identity": base + "sort:=\\xs:List=>xs;sort::List->List;",
	"map": base + "sort:=\\xs:List=>xs @nil=>List.nil @cons h t=>List.cons (Nat.succ h) *t;sort::List->List;",
	"pointwise": base + "W:=@{leaf:*;node:((x:Nat)->(y:Nat)->*)->*;};"
		"fold:=\\xs:List=>\\w:W=>w @leaf=>xs @node children=>*children Nat.zero Nat.zero;"
		"sort:=\\xs:List=>fold xs (W.node (&(\\x:Nat=>\\y:Nat=>W.node (&(\\a:Nat=>\\b:Nat=>W.leaf)))));sort::List->List;",
	"lazy": base + "burn:=\\n:Nat=>n @zero=>Nat.zero @succ k=>Nat.succ *k;"
		"choose:=\\xs:List=>xs @nil=>(\\u:List=>\\keep:List=>keep) @cons h t=>(\\u:List=>\\keep:List=>keep);"
		"bad:=\\xs:List=>xs @nil=>xs @cons h t=>{force:=burn h;xs;};"
		"sort:=\\xs:List=>(choose xs) (bad xs) xs;sort::List->List;",
}


def text_result(values):
	return (" ".join(map(str, values)) + "\n").encode()


def compile_c(source, output, extra=()):
	run(["cc", *flags, "-I" + str(root), *extra, source, root / "target.c", "-o", output])


def qualify(name, artifact, actual=False):
	before = hashlib.sha256(artifact.read_bytes()).hexdigest()
	c, exe = args.work / (name + ".c"), args.work / name
	run([args.backend, artifact, "sort", c])
	assert before == hashlib.sha256(artifact.read_bytes()).hexdigest()
	if not actual:
		if args.model_fault:
			run([args.model_fault, artifact, "sort"])
		inventory = json.loads(run([args.backend, artifact, "sort"]).stdout)
		if name == "pointwise":
			assert inventory["max_pointwise_arity"] == 2 and inventory["pointwise_fields"]
		if name == "lazy":
			assert inventory["forms"]["bind"] and inventory["forms"]["induction"] > 1
		duplicate = args.work / (name + "-again.c")
		run([args.backend, artifact, "sort", duplicate]); assert duplicate.read_bytes() == c.read_bytes()
	compile_c(c, exe)
	symbols = run(["nm", exe]).stdout.decode()
	assert not any(line.split()[-1].startswith(("ir_", "pg_")) for line in symbols.splitlines() if line.split())
	random_source = random.Random(924812)
	cases = [list(xs) for n in range(4) for xs in itertools.product(range(3), repeat=n)]
	cases += [[random_source.randrange(9) for _ in range(random_source.randrange(1, 12))] for _ in range(30)]
	transform = sorted if actual else (lambda xs: [x + 1 for x in xs]) if name == "map" else list
	for xs in cases:
		run([exe, *xs], stdout=text_result(transform(xs)))
	# These are three independent representations: source/native equations,
	# generated calls, and the test's ordinary numeric expectation.
	reference_cases = [[], [2, 0, 1], [3, 1, 3, 0]]
	batch = []
	for i, xs in enumerate(reference_cases):
		if i:
			batch.append("--")
		batch.extend(xs)
	run([args.backend, "--native-batch", artifact, "sort", *batch],
		stdout=b"".join(text_result(transform(xs)) for xs in reference_cases))
	# The generated executable keeps computing after its provider is absent.
	hidden = artifact.with_suffix(".hidden")
	artifact.rename(hidden)
	try:
		run([exe, 5, 0, 2, 2, 1], stdout=text_result(transform([5, 0, 2, 2, 1])))
	finally:
		hidden.rename(artifact)
	if name == "lazy":
		run([exe, "--alloc-limit", 21000, 5000, 2, 3], stdout=b"5000 2 3\n")
	for invalid in ["-1", "x", "4294967296"]:
		run([exe, invalid], expected=1, stdout=b"")
	with open("/dev/full", "wb") as destination:
		r = subprocess.run([str(exe), "1"], stdout=destination, stderr=subprocess.PIPE)
		assert r.returncode == 2, r
	fault = args.work / (name + "-fault")
	compile_c(root / "target_fault.c", fault, [f'-DNC_GENERATED_SOURCE="{c}"'])
	run([fault], stdout=text_result(transform([2, 0, 1])))
	print("native-c:", name, len(cases), "inputs, native differential, source-free execution and target fault/I/O checks passed", flush=True)
	return artifact


artifacts = {}
for name, text in programs.items():
	source, artifact = args.work / (name + ".p"), args.work / (name + ".a")
	source.write_text(text); run([args.compiler, source, artifact]); source.unlink()
	artifacts[name] = qualify(name, artifact)

# A valid export cannot hide a forged required sibling.
artifact = artifacts["identity"]
text, definitions, roots, spine, _ = graph(artifact)
_, fields = spine(roots["sort"]); _, sequent = spine(fields[1])
forged = args.work / "forged.a"
forged.write_text(text + "#require (#proof_claim_v1 #proof_context_empty_v1 " + " ".join(sequent) + ");\n")
prior = b"previous output\n"
output = args.work / "rejected.c"
for bad in [forged, args.work / "truncated.a"]:
	if bad.name == "truncated.a":
		bad.write_bytes(artifact.read_bytes()[:40])
	output.write_bytes(prior); run([args.backend, bad, "sort", output], expected=None)
	assert output.read_bytes() == prior

negative = {
	"foreign-result": base + "Other:=@{nil:*;cons:Nat->*->*;};sort:=\\xs:List=>Other.nil;sort::List->Other;",
	"unknown-owner": base + "choose:=\\n:Nat=>\\xs:List=>xs @nil=>(\\p:n==n=>\\keep:List=>keep) @cons h t=>(\\p:n==n=>\\keep:List=>keep);"
		"sort:=\\xs:List=>xs @nil=>List.nil @cons h t=>(choose h xs) (#Act h) xs;sort::List->List;",
}
for name, text in negative.items():
	source, artifact = args.work / (name + ".p"), args.work / (name + ".a")
	source.write_text(text); run([args.compiler, source, artifact]); source.unlink()
	if name == "unknown-owner":
		inventory = json.loads(run([args.backend, artifact, "sort"]).stdout)
		assert inventory["forms"]["unknown"] and inventory["unknown_owners"]
	output.write_bytes(prior); run([args.backend, artifact, "sort", output], expected=None); assert output.read_bytes() == prior

directory = args.work / "output-directory"; directory.mkdir(exist_ok=True)
run([args.backend, artifacts["identity"], "sort", directory], expected=None); assert directory.is_dir()

if args.actual_artifact:
	# Do not rename a caller's canonical artifact during the source-free check.
	private = args.work / "actual-provider.a"; private.write_bytes(args.actual_artifact.read_bytes())
	qualify("actual-sort", private, actual=True)

report = {"passed": True, "san": args.san, "actual_sort": bool(args.actual_artifact),
	"commands": len(records), "records": records,
	"source_sha256": {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in root.iterdir() if p.is_file()}}
(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
print("native C qualification passed; full E5/E6 remains a separate gate", flush=True)
