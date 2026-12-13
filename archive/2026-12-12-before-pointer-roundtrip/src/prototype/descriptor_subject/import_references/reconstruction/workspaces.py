#!/usr/bin/env python3
"""Keep legacy source reconstruction inside the existing workspace contract."""

import argparse
import json
import pathlib
import struct
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "reader", "pending", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
data = args.pending.read_bytes()
assert data[:8] == b"APGART\x01\x00" and struct.unpack_from("<Q", data, 8)[0] == 5
sections = {}
offset = 16
while offset < len(data):
	tag = data[offset:offset + 4]
	size = struct.unpack_from("<Q", data, offset + 4)[0]
	sections[tag] = data[offset + 12:offset + 12 + size]
	offset += 12 + size
assert offset == len(data)
modules = sections[b"MODS"]
assert struct.unpack_from("<8Q", modules) == (1, 0, 1, 0, 0, 0, 1, 0)
length = struct.unpack_from("<Q", modules, 64)[0]
assert modules[72:72 + length] == b"compilation"
pack = lambda *numbers: struct.pack("<" + "Q" * len(numbers), *numbers)
mutations = {
	"required-root": {b"MODS": modules[:56] + pack(3, 0) + modules[72 + length:]},
	"dependency": {b"MODS": pack(2, 1, 1, 0, 0, 0, 0, 1, 1, 0) + modules[32:],
		b"SRCE": pack(2, 0) + sections[b"SRCE"][8:]},
}
report = {"passed": False, "cases": []}
for name, changes in mutations.items():
	fixture, output = args.work / f"{name}.a", args.work / "output.a"
	fixture.write_bytes(data[:16] + b"".join(tag + pack(len(changes.get(tag, payload))) +
		changes.get(tag, payload) for tag, payload in sections.items()))
	# A readable artifact can still violate the narrower compiler workspace contract.
	r = subprocess.run([str(args.reader), "--dump", str(fixture), str(args.work / "readable.txt")], capture_output=True)
	assert not r.returncode, (name, r.stdout, r.stderr)
	output.write_bytes(b"previous output\n")
	command = [str(args.compiler), "--fresh", "--fuel", "1000000", "1000000", str(fixture), str(output)]
	r = subprocess.run(command, capture_output=True, text=True, timeout=180)
	report["cases"].append(dict(name=name, command=command, exit_code=r.returncode, stdout=r.stdout, stderr=r.stderr))
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
	assert r.returncode == 1 and "invalid source compilation workspace" in r.stderr, (name, r.returncode, r.stdout, r.stderr)
	assert output.read_bytes() == b"previous output\n", name
report["passed"] = True
(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")
print("legacy reconstruction: malformed workspace kind/dependency rejected atomically")
