#!/usr/bin/env python3
"""Check completed practical modules through ordinary-source compile cycles."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "checker", "reader", "provider", "artifact", "source", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
parser.add_argument("--root", required=True)
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
pins = {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in [args.provider, args.artifact, args.source]}
report = {"passed": False, "input_sha256": pins, "commands": [], "cycles": []}


def tokens(text):
	text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.DOTALL)
	return re.findall(r"#?[A-Za-z_][A-Za-z0-9_]*|:=|::|->|=>|==|[^\s]", text)


expected = tokens(args.source.read_text())


def run(command):
	start = time.monotonic()
	r = subprocess.run(list(map(str, command)), capture_output=True, timeout=3600)
	report["commands"].append({"command": list(map(str, command)), "exit_code": r.returncode,
		"seconds": time.monotonic() - start, "stdout": r.stdout.decode(), "stderr": r.stderr.decode()})
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
	assert r.returncode == 0, report["commands"][-1]
	assert not any(s in r.stderr for s in [b"ERROR: AddressSanitizer", b"ERROR: LeakSanitizer", b"runtime error:"]), r.stderr
	return r


current = args.artifact
for cycle in range(1, 4):
	projected, target = args.work / f"cycle-{cycle}.p", args.work / f"cycle-{cycle}.a"
	run([args.reader, "--source", current, projected])
	text = projected.read_text()
	assert not re.search(r"#(?:object|binder|root|artifact)\b|:::|elaboration_", text), text
	assert tokens(text) == expected, "Original names, expectations or source tokens changed"
	r = run([args.compiler, "--fuel", 100000000, 10000000, "--imports", args.provider, projected, target])
	assert b"compiled:" in r.stdout, r.stdout
	projected.unlink()
	run([args.checker, target, args.root])
	report["cycles"].append({"cycle": cycle, "source_tokens_unchanged": True,
		"artifact_sha256": hashlib.sha256(target.read_bytes()).hexdigest(), "source_deleted_before_native_check": True})
	current = target
	print("practical source cycle", cycle, "compiled and natively admitted", flush=True)
assert all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() == h for p, h in pins.items())
report["passed"] = True
(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
print("Three completed practical source cycles preserve every source token and pass native checking")
