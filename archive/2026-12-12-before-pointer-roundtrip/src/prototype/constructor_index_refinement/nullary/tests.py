#!/usr/bin/env python3
"""Check zero-ambient refinement with explicit motives and nominal negatives."""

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
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
original = (pathlib.Path(__file__).parent.parent / "nullary_explicit.p").read_text()
text = original + """
main := use Nat (\\xs:List Nat => Nat) (Nat.succ Nat.zero)
	(List Nat).nil (Rel Nat).nil;
last_eq := #Act main;
last_eq :: main == (Nat.succ Nat.zero);
"""
report = {"passed": False, "commands": [], "source_sha256": hashlib.sha256(text.encode()).hexdigest()}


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


source, output = args.work / "input.p", args.work / "output.a"
source.write_text(text)
r = run([args.compiler, "--fuel", 1000000, 1000000, source, output])
total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
run([args.checker, output, "last_eq"])
expected = output.read_bytes()
for cut in [0, total // 2, total - 1]:
	pending = args.work / "pending.a"
	run([args.compiler, "--fuel", 1000000, cut, source, pending])
	source.unlink()
	run([args.compiler, "--fuel", 1000000, total - cut, pending, pending])
	assert pending.read_bytes() == expected, cut
	run([args.checker, pending, "last_eq"])
	source.write_text(text)
for cycle in range(3):
	run([args.reader, "--source", output, source])
	projected = source.read_text()
	assert not re.search(r"#(?:object|binder|root|artifact)\b|:::|elaboration_", projected), projected
	assert projected.count("::") == text.count("::"), projected
	run([args.compiler, source, output])
	run([args.checker, output, "last_eq"])

rel = original[original.index("Rel :="):original.index("use :=")]
foreign = text.replace("main :=", rel.replace("Rel :=", "OtherRel :=", 1) + "main :=", 1)
foreign = foreign.replace("(List Nat).nil (Rel Nat).nil", "(List Nat).nil (OtherRel Nat).nil")
negative = {
	"foreign-proof": foreign,
	"missing-compatible-branch": text.replace("nil:* Nat.zero (Vec A).nil (List A).nil;",
		"nil:* Nat.zero (Vec A).nil (List A).nil; other:* Nat.zero (Vec A).nil (List A).nil;"),
	"duplicate-branch": text.replace("@nil => base;", "@nil => base @nil => base;"),
	"wrong-result": text.replace("last_eq :: main == (Nat.succ Nat.zero);", "last_eq :: main == Nat.zero;"),
}
for name, program in negative.items():
	assert program != text, name
	source.write_text(program)
	output.write_bytes(b"previous output\n")
	run([args.compiler, source, output], False)
	assert output.read_bytes() == b"previous output\n", name

provider_source, provider = args.work / "provider.p", args.work / "provider.a"
provider_source.write_text(original)
run([args.compiler, provider_source, provider])
provider_source.unlink()
source.write_text("#import Nat;#import List;#import Vec;#import Rel;#import use;" + text[len(original):])
run([args.compiler, "--imports", provider, source, output])
source.unlink()
run([args.checker, output, "last_eq"])
report.update(passed=True, source_work=total, exact_source_free_replay=True, source_cycles=3,
	negative=list(negative), artifact_only_client=True)
save()
print("nullary refinement: execution, four semantic rejections, exact replay, three source cycles and artifact-only client passed")
