#!/usr/bin/env python3
"""Check imported fixed-index motives without reducing typed metadata."""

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
fixtures = pathlib.Path(__file__).parent.parent
provider_text = (fixtures / "permutation_provider.p").read_text()
client_text = (fixtures / "imported_fixed.p").read_text() + """
main := use bool_type tag.off;
main :: permutation bool_type (list_type bool_type).nil (list_type bool_type).nil;
observed := #Act main;
observed :: main == (permutation bool_type).nil;
"""
report = {"passed": False, "commands": [], "negative": [],
	"input_sha256": {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
		for p in [args.compiler, args.checker, args.reader,
			fixtures / "permutation_provider.p", fixtures / "imported_fixed.p"]}}


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command, valid=True):
	start = time.monotonic()
	r = subprocess.run(list(map(str, command)), capture_output=True, timeout=120)
	report["commands"].append({"command": list(map(str, command)), "exit_code": r.returncode,
		"seconds": time.monotonic() - start, "stdout": r.stdout.decode(), "stderr": r.stderr.decode()})
	save()
	assert not any(s in r.stderr for s in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), r.stderr
	assert r.returncode == (0 if valid else 1), (command, r.returncode, r.stdout, r.stderr)
	return r


provider_source, provider = args.work / "provider.p", args.work / "provider.a"
provider_source.write_text(provider_text)
run([args.compiler, provider_source, provider])
run([args.checker, provider, "permutation"])
provider_source.unlink()
source, target = args.work / "client.p", args.work / "client.a"
source.write_text(client_text)
r = run([args.compiler, "--fuel", 1000000, 1000000, "--imports", provider, source, target])
total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
run([args.checker, target, "observed"])
expected = target.read_bytes()
for cut in [0, total // 2, total - 1]:
	pending = args.work / "pending.a"
	run([args.compiler, "--fuel", 1000000, cut, "--imports", provider, source, pending])
	source.unlink()
	run([args.compiler, "--fuel", 1000000, total - cut, pending, pending])
	assert pending.read_bytes() == expected, cut
	run([args.checker, pending, "observed"])
	source.write_text(client_text)
cycles = []
for cycle in range(3):
	projected = args.work / f"projected-{cycle}.p"
	run([args.reader, "--source", target, projected])
	text = projected.read_text()
	assert not re.search(r"#(?:object|binder|root|artifact)\b|:::|elaboration_", text), text
	assert re.findall(r"[A-Za-z_][A-Za-z_0-9]*|[0-9]+|::|->|=>|\S", text) == \
		re.findall(r"[A-Za-z_][A-Za-z_0-9]*|[0-9]+|::|->|=>|\S", client_text)
	run([args.compiler, "--imports", provider, projected, target])
	projected.unlink()
	run([args.checker, target, "observed"])
	cycles.append(hashlib.sha256(target.read_bytes()).hexdigest())
assert len(set(cycles)) == 1, cycles

foreign = provider_text[provider_text.index("permutation :="):].replace("permutation :=", "other_permutation :=", 1)
negative = {
	"foreign-family": client_text.replace("use :=", foreign + "\nuse :=", 1).replace(
		"@off=>(permutation a_type).nil;", "@off=>(other_permutation a_type).nil;", 1),
	"missing-compatible-branch": client_text.replace("off:* bool_type.false;", "off:* bool_type.false; off_other:* bool_type.false;", 1),
	"duplicate-branch": client_text.replace("@off=>(permutation a_type).nil;",
		"@off=>(permutation a_type).nil @off=>(permutation a_type).nil;", 1),
	"wrong-result": client_text.replace(
		"main :: permutation bool_type (list_type bool_type).nil (list_type bool_type).nil;",
		"main :: permutation bool_type (list_type bool_type).nil ((list_type bool_type).cons bool_type.false (list_type bool_type).nil);", 1),
	"wrong-index": client_text + "bad := use; bad :: (a_type:@)->tag bool_type.true->permutation a_type (list_type a_type).nil (list_type a_type).nil;\n",
}
for name, text in negative.items():
	assert text != client_text, name
	source.write_text(text)
	target.write_bytes(b"previous output\n")
	run([args.compiler, "--imports", provider, source, target], False)
	assert target.read_bytes() == b"previous output\n", name
	report["negative"].append(name)

if args.old_compiler:
	source.write_text("unit_type:=@{unit:*;};identity:=\\x:unit_type=>x;identity::unit_type->unit_type;\n")
	pending, direct, fresh = [args.work / name for name in ["old-pending.a", "direct.a", "fresh.a"]]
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
report.update(passed=True, source_work=total, exact_source_free_replay=True, source_cycles=cycles,
	artifact_only_client=True)
save()
print("imported fixed-index motive: native admission, Act, five semantic rejections, exact replay and three source cycles passed", flush=True)
