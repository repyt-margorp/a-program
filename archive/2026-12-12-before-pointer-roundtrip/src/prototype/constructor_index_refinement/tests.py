#!/usr/bin/env python3
"""Qualify constructor-index inference, rejection, replay and source readback."""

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
report = {"passed": False, "commands": [], "positive": [], "negative": []}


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


original = (fixtures / "unhinted_result.p").read_text()
programs = {"indexed": ((fixtures / "indexed_pattern.p").read_text(), "last_eq"),
	"unhinted": (original, "verified")}
for name, (text, root) in programs.items():
	directory = args.work / name
	directory.mkdir()
	source, target = directory / "input.p", directory / "output.a"
	source.write_text(text)
	r = run([args.compiler, "--fuel", 3000000, 3000000, source, target])
	total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([args.checker, target, root])
	expected = target.read_bytes()
	for cut in [0, total // 2, total - 1]:
		pending = directory / "pending.a"
		run([args.compiler, "--fuel", 3000000, cut, source, pending])
		source.unlink()
		run([args.compiler, "--fuel", 3000000, total - cut, pending, pending])
		assert pending.read_bytes() == expected, (name, cut)
		run([args.checker, pending, root])
		source.write_text(text)
	for cycle in range(3):
		projected = directory / f"projected-{cycle}.p"
		run([args.reader, "--source", target, projected])
		output = projected.read_text()
		assert all(s not in output for s in ["#object", "#binder", ":::", "elaboration_"]), output
		assert output.count("::") == text.count("::"), output
		run([args.compiler, projected, target])
		run([args.checker, target, root])
	report["positive"].append({"name": name, "source_work": total,
		"source_sha256": hashlib.sha256(text.encode()).hexdigest()})
	print(name, "native admission, exact source-free replay and three source cycles passed", flush=True)

rel = original[original.index("Rel :="):original.index("use :=")]
foreign = original.replace("use :=", rel.replace("Rel :=", "OtherRel :=", 1) + "use :=", 1)
foreign = foreign.replace("Rel A k t xs", "OtherRel A k t xs")
other = "\tother:(k:Nat)->(h:A)->(t:Vec A k)->(xs:List A)->* (Nat.succ k) ((Vec A).cons k h t) ((List A).cons h xs);\n"
possible = original.replace(rel, rel.replace("\n};", "\n" + other + "};"), 1)
branch = "\t@cons j a b xs prior => g a xs (ih xs prior)"
negative = {
	"foreign-premise": foreign,
	"missing-compatible-branch": possible,
	"duplicate-branch": original.replace(branch, branch + "\n" + branch, 1),
	"wrong-result-family": original.replace("ys->Q h ys;", "ys->P ys;"),
	"wrong-runtime-result": programs["indexed"][0].replace("last_eq :: main == (Nat.succ Nat.zero);", "last_eq :: main == Nat.zero;"),
}
for name, text in negative.items():
	assert text != original
	source, target = args.work / (name + ".p"), args.work / (name + ".a")
	source.write_text(text)
	previous = b"previous output\n"
	target.write_bytes(previous)
	run([args.compiler, source, target], False)
	assert target.read_bytes() == previous, name
	report["negative"].append(name)

provider_source, provider = args.work / "provider.p", args.work / "provider.a"
prefix, client_body = original.split("verified :=", 1)
provider_source.write_text(prefix)
run([args.compiler, provider_source, provider])
provider_source.unlink()
client, target = args.work / "client.p", args.work / "client.a"
client.write_text("#import Nat;#import List;#import Vec;#import Rel;#import use;verified :=" + client_body)
run([args.compiler, "--imports", provider, client, target])
client.unlink()
run([args.checker, target, "verified"])
report["artifact_only_client"] = True
if args.old_compiler:
	source = args.work / "compatibility.p"
	source.write_text("Nat:=@{zero:*;succ:*->*;};identity:=\\n:Nat=>n;identity::Nat->Nat;")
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
report["passed"] = True
save()
print("constructor index refinement: two positives, five semantic rejections and artifact-only client passed", flush=True)
