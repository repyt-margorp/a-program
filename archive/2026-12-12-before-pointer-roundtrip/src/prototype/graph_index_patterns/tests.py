#!/usr/bin/env python3
"""Qualify indexed graph patterns, nominal rejection and saved source work."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "checker", "reader", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
parser.add_argument("--old-compiler", type=lambda p: pathlib.Path(p).resolve())
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
fixtures = pathlib.Path(__file__).with_name("fixtures")
report = {"passed": False, "commands": [], "positive": [], "negative": [],
	"input_sha256": {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
		for p in [args.compiler, args.checker, args.reader, *sorted(fixtures.glob("*.p"))]}}


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command, valid=True):
	start = time.monotonic()
	r = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=240)
	report["commands"].append(dict(command=list(map(str, command)), exit_code=r.returncode,
		seconds=time.monotonic() - start, stdout=r.stdout, stderr=r.stderr))
	save()
	assert r.returncode == (0 if valid else 1), (command, r.returncode, r.stdout, r.stderr)
	assert not any(s in r.stderr for s in ["ERROR: AddressSanitizer", "ERROR: LeakSanitizer", "runtime error:"]), r.stderr
	return r


def tokens(text):
	return re.findall(r"[A-Za-z_][A-Za-z_0-9]*|[0-9]+|::|->|=>|\S", text)


for fixture in sorted(fixtures.glob("*.p")):
	text = fixture.read_text()
	directory = args.work / fixture.stem
	directory.mkdir()
	source, target = directory / "input.p", directory / "output.a"
	source.write_text(text)
	r = run([args.compiler, "--fuel", 1000000, 2000000, source, target])
	assert "compiled:" in r.stdout, r.stdout
	total = int(re.search(r"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([args.checker, target, "main"])
	expected = target.read_bytes()
	for cut in [0, total // 2, total - 1]:
		pending = directory / "pending.a"
		run([args.compiler, "--fuel", 1000000, cut, source, pending])
		source.unlink()
		run([args.compiler, "--fuel", 1000000, total - cut, pending, pending])
		assert pending.read_bytes() == expected, (fixture.stem, cut)
		run([args.checker, pending, "main"])
		source.write_text(text)
	cycles = []
	for cycle in range(3):
		projected = directory / "projected.p"
		run([args.reader, "--source", target, projected])
		output = projected.read_text()
		assert tokens(output) == tokens(text), (fixture.stem, output)
		assert not re.search(r"#(?:object|binder|root|artifact)\b|:::|elaboration_", output), output
		run([args.compiler, projected, target])
		projected.unlink()
		run([args.checker, target, "main"])
		cycles.append(hashlib.sha256(target.read_bytes()).hexdigest())
	assert len(set(cycles)) == 1, (fixture.stem, cycles)
	report["positive"].append(dict(name=fixture.stem, source_work=total, exact_source_free_replay=True, source_cycles=cycles))
	save()
	print(fixture.stem, "Native, exact replay and three source cycles passed", flush=True)

fixed = (fixtures / "fixed_false.p").read_text()
multiple = (fixtures / "multiple_compatible.p").read_text()
negatives = {
	"wrong-result": fixed.replace("witness::graph tag.off bool_type.false;", "witness::graph tag.off bool_type.true;"),
	"wrong-input-index": fixed.replace("witness::graph tag.off bool_type.false;", "witness::graph tag.on bool_type.false;"),
	"foreign-input-family": fixed + "other_tag:=@\\b:bool_type=>{off:* bool_type.false;on:* bool_type.true;};bad:=graph other_tag.off bool_type.false;",
	"foreign-graph-family": fixed + "g:=\\x:tag bool_type.false=>x @(b self=>bool_type) @off=>bool_type.false @on=>bool_type.true;other_graph:=@g;bad:=other_graph.case0;bad::graph tag.off bool_type.false;",
	"unreachable-constructor": fixed + "bad:=graph.case1;",
	"different-compatible-input": multiple + "bad:=graph.case0;bad::graph tag.off_other bool_type.false;",
	"missing-reachable-function-branch": fixed.replace("@off=>bool_type.false @on", "@on", 1),
}
for name, text in negatives.items():
	source, target = args.work / f"negative-{name}.p", args.work / "rejected.a"
	source.write_text(text)
	target.write_bytes(b"previous output\n")
	run([args.compiler, source, target], False)
	assert target.read_bytes() == b"previous output\n", name
	report["negative"].append(name)
	save()

# The compiled provider carries its complete graph witness and generic theorem.
provider_source = args.work / "fixed_false/input.p"
provider = args.work / "fixed_false/output.a"
provider_source.unlink()
client, target = args.work / "client.p", args.work / "client.a"
client.write_text("#import bool_type;#import tag;#import f;#import graph;#import witness;#import sound;"
	"main:=sound tag.off bool_type.false witness;main::(#EXTRACT(f tag.off))==bool_type.false;")
run([args.compiler, "--imports", provider, client, target])
client.unlink()
run([args.checker, target, "main"])
report["artifact_only_client"] = True

if args.old_compiler:
	source, pending, fresh, direct = [args.work / name for name in ["old-source.p", "old-pending.a", "fresh.a", "direct.a"]]
	source.write_text(fixed)
	run([args.old_compiler, "--fuel", 1000000, 0, source, pending])
	run([args.compiler, source, direct])
	source.unlink()
	fresh.write_bytes(b"previous output\n")
	run([args.compiler, pending, fresh], False)
	assert fresh.read_bytes() == b"previous output\n"
	run([args.compiler, "--fresh", pending, fresh])
	assert fresh.read_bytes() == direct.read_bytes()
	run([args.checker, fresh, "main"])
	report["old_pending_rejected_and_fresh_exact"] = True

report["inputs_unchanged"] = all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() == h
	for p, h in report["input_sha256"].items())
assert report["inputs_unchanged"]
report["passed"] = True
save()
print("indexed graph patterns: Native/replay/source cycles, seven semantic rejections and artifact-only client passed")
