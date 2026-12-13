#!/usr/bin/env python3
"""Check the original content theorem in an artifact-only numeric client."""

import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import time


parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "checker", "provider", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
inputs = [pathlib.Path(__file__).resolve(), args.compiler, args.checker, args.provider]
pins = {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
report = {"passed": False, "input_sha256": pins, "commands": [], "negative_outputs_preserved": []}


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command):
	start = time.monotonic()
	r = subprocess.run(list(map(str, command)), cwd=args.work, capture_output=True)
	record = {"command": list(map(str, command)), "exit_code": r.returncode,
		"seconds": time.monotonic() - start, "stdout": r.stdout.decode(), "stderr": r.stderr.decode()}
	report["commands"].append(record)
	save()
	assert not any(s in r.stderr for s in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), record
	return r


provider = args.work / "provider.a"
shutil.copyfile(args.provider, provider)
providers = ["--imports", provider]
prefix = """#import Nat;
#import List;
#import natLessOrEqual;
#import permutation;
#import quick_content_result;
one := Nat.succ Nat.zero;
two := Nat.succ one;
three := Nat.succ two;
input := (List Nat).cons two ((List Nat).cons one ((List Nat).cons two (List Nat).nil));
main := quick_content_result Nat natLessOrEqual input;
"""


def list_term(values):
	result = "(List Nat).nil"
	for value in reversed(values):
		result = f"((List Nat).cons {value} {result})"
	return result


source, native = args.work / "correct.p", args.work / "correct.a"
source.write_text(prefix + f"main :: permutation Nat input {list_term(['one', 'two', 'two'])};\n")
r = run([args.compiler, "--fuel", 100000000, 8000000, *providers, source, native])
assert r.returncode == 0 and b"compiled:" in r.stdout, report["commands"][-1]
source.unlink()
r = run([args.checker, native, "main"])
assert r.returncode == 0 and b"all certificate obligations checked" in r.stdout, report["commands"][-1]
report["positive_source_deleted_before_native_check"] = True
save()
print("Original ordinary-result theorem proves the concrete duplicate-containing output", flush=True)

for name, values in {
	"missing-element": ["one", "two"],
	"changed-element": ["one", "two", "three"],
	"wrong-multiplicity": ["one", "one", "two"],
}.items():
	source, native = args.work / (name + ".p"), args.work / (name + ".a")
	source.write_text(prefix + f"main :: permutation Nat input {list_term(values)};\n")
	native.write_bytes(b"previous output\n")
	r = run([args.compiler, *providers, source, native])
	assert r.returncode != 0, report["commands"][-1]
	assert native.read_bytes() == b"previous output\n", name
	source.unlink()
	report["negative_outputs_preserved"].append(name)
	save()
	print("Original content theorem rejects", name, flush=True)

assert all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() == h for p, h in pins.items())
assert hashlib.sha256(provider.read_bytes()).hexdigest() == pins[str(args.provider)]
assert not list(args.work.glob("*.p"))
report["passed"] = True
save()
print("Artifact-only original content theorem: native positive and three semantic negatives passed", flush=True)
