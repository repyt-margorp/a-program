#!/usr/bin/env python3
"""Qualify dependent type-code choice with native admission and replay."""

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
fixtures = pathlib.Path(__file__).parent
report = {"passed": False, "commands": [], "positive": [], "negative": [],
	"input_sha256": {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
		for p in [args.compiler, args.checker, args.reader, *sorted(fixtures.glob("*.p"))]}}


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command, valid=True):
	start = time.monotonic()
	r = subprocess.run(list(map(str, command)), capture_output=True, timeout=240)
	report["commands"].append({"command": list(map(str, command)), "exit_code": r.returncode,
		"seconds": time.monotonic() - start, "stdout": r.stdout.decode(), "stderr": r.stderr.decode()})
	save()
	assert not any(s in r.stderr for s in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), r.stderr
	assert r.returncode == (0 if valid else 1), (command, r.returncode, r.stdout, r.stderr)
	return r


def tokens(text):
	return re.findall(r"[A-Za-z_][A-Za-z_0-9]*|[0-9]+|::|->|=>|\S", text)


for name in ["self_witness", "index_tail", "dependent_tail", "constructor_field", "captured_prefix"]:
	text = (fixtures / (name + ".p")).read_text()
	directory = args.work / name
	directory.mkdir()
	source, target = directory / "input.p", directory / "output.a"
	source.write_text(text)
	r = run([args.compiler, "--fuel", 1000000, 1000000, source, target])
	total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([args.checker, target, "witness"])
	expected = target.read_bytes()
	for cut in [0, total // 2, total - 1]:
		pending = directory / "pending.a"
		run([args.compiler, "--fuel", 1000000, cut, source, pending])
		source.unlink()
		run([args.compiler, "--fuel", 1000000, total - cut, pending, pending])
		assert pending.read_bytes() == expected, (name, cut)
		run([args.checker, pending, "witness"])
		source.write_text(text)
	cycles = []
	for cycle in range(3):
		projected = directory / f"projected-{cycle}.p"
		run([args.reader, "--source", target, projected])
		output = projected.read_text()
		assert not re.search(r"#(?:object|binder|root|artifact)\b|:::|elaboration_", output), output
		assert tokens(output) == tokens(text), (name, output)
		run([args.compiler, projected, target])
		projected.unlink()
		run([args.checker, target, "witness"])
		cycles.append(hashlib.sha256(target.read_bytes()).hexdigest())
	assert len(set(cycles)) == 1, (name, cycles)
	report["positive"].append({"name": name, "source_work": total,
		"source_sha256": hashlib.sha256(text.encode()).hexdigest(),
		"exact_source_free_replay": True, "source_cycles": cycles})
	save()
	print(name, "native admission, exact source-free replay and three source cycles passed", flush=True)

original = (fixtures / "self_witness.p").read_text()
other_graph = "other_graph := @\\x:tag bool_type.false=>@\\r:bool_type=>{ off:* tag.off bool_type.false; };\n"
foreign = original.replace("witness :=", other_graph + "witness :=", 1)
foreign = foreign.replace("@off=>graph.off;", "@off=>other_graph.off;", 1)
possible = original.replace("off:* bool_type.false;", "off:* bool_type.false; off_other:* bool_type.false;", 1)
possible = possible.replace("@on=>bool_type.true;", "@on=>bool_type.true @off_other=>bool_type.false;", 1)
possible = possible.replace("{ off:* tag.off bool_type.false; };", "{ off:* tag.off bool_type.false; off_other:* tag.off_other bool_type.false; };", 1)
wrong_result = original.replace("{ off:* tag.off bool_type.false; };", "{ off:* tag.off bool_type.false; bad:* tag.off bool_type.true; };", 1)
wrong_result = wrong_result.replace("@off=>graph.off;", "@off=>graph.bad;", 1)
negative = {
	"foreign-graph": foreign,
	"wrong-result": wrong_result,
	"missing-compatible-branch": possible,
	"duplicate-branch": original.replace("@off=>graph.off;", "@off=>graph.off @off=>graph.off;", 1),
	"wrong-expectation": original + "bad := witness; bad :: (x:tag bool_type.false)->graph x bool_type.true;\n",
}
for name, text in negative.items():
	assert text != original, name
	source, target = args.work / (name + ".p"), args.work / (name + ".a")
	source.write_text(text)
	target.write_bytes(b"previous output\n")
	run([args.compiler, source, target], False)
	assert target.read_bytes() == b"previous output\n", name
	report["negative"].append(name)

provider_source, provider = args.work / "provider.p", args.work / "provider.a"
provider_source.write_text(original)
run([args.compiler, provider_source, provider])
provider_source.unlink()
client, target = args.work / "client.p", args.work / "client.a"
client.write_text("#import bool_type;#import tag;#import f;#import graph;#import witness;\n"
	"concrete := witness tag.off; concrete :: graph tag.off bool_type.false;\n"
	"observed := #Act concrete; observed :: concrete == graph.off;\n")
run([args.compiler, "--imports", provider, client, target])
client.unlink()
run([args.checker, target, "observed"])
report["artifact_only_client"] = True
if args.old_compiler:
	source = args.work / "compatibility.p"
	source.write_text("unit_type:=@{unit:*;};identity:=\\x:unit_type=>x;identity::unit_type->unit_type;\n")
	pending, direct, fresh = [args.work / name for name in ["old-pending.a", "new-direct.a", "new-fresh.a"]]
	run([args.old_compiler, "--fuel", 1000000, 10, source, pending])
	run([args.compiler, source, direct])
	source.unlink()
	fresh.write_bytes(b"previous output\n")
	run([args.compiler, pending, fresh], False)
	assert fresh.read_bytes() == b"previous output\n"
	run([args.compiler, "--fresh", pending, fresh])
	assert fresh.read_bytes() == direct.read_bytes()
	run([args.checker, fresh, "identity"])
	report["old_pending_rejected_and_source_free_fresh_exact"] = True
report["inputs_unchanged"] = all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() == h
	for p, h in report["input_sha256"].items())
assert report["inputs_unchanged"]
report["passed"] = True
save()
print("dependent type-code choice: five positives, five semantic rejections, replay, source cycles and artifact-only client passed", flush=True)
