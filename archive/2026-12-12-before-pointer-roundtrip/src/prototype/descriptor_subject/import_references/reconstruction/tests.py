#!/usr/bin/env python3
"""Check source-free legacy imported-task reconstruction and current replay."""

import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "old_compiler", "checker", "reader", "work"]:
	parser.add_argument(name, type=lambda p: pathlib.Path(p).resolve())
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=False)
fixtures = pathlib.Path(__file__).resolve().parents[2]
graph_fixture = pathlib.Path(__file__).resolve().parents[4] / "compiler/tests/fixtures/function_graph_helper_locality.p"
report = {"passed": False, "commands": [], "cases": [], "negative": [],
	"input_sha256": {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
		for p in [args.compiler, args.old_compiler, args.checker, args.reader,
			fixtures / "permutation_provider.p", fixtures / "imported_fixed.p", graph_fixture]}}


def save():
	(args.work / "result.json").write_text(json.dumps(report, indent=2) + "\n")


def run(command, statuses=(0,)):
	start = time.monotonic()
	r = subprocess.run(list(map(str, command)), capture_output=True, text=True, timeout=180)
	report["commands"].append(dict(command=list(map(str, command)), exit_code=r.returncode,
		seconds=time.monotonic() - start, stdout=r.stdout, stderr=r.stderr))
	save()
	assert r.returncode in statuses, (command, r.returncode, r.stdout, r.stderr)
	assert not any(s in r.stderr for s in ["ERROR: AddressSanitizer", "ERROR: LeakSanitizer", "runtime error:"]), r.stderr
	return r


fixed = (fixtures / "imported_fixed.p").read_text() + """
main := use bool_type tag.off;
main :: permutation bool_type (list_type bool_type).nil (list_type bool_type).nil;
observed := #Act main;
observed :: main == (permutation bool_type).nil;
"""
graph_provider, graph_client = graph_fixture.read_text().split("read :=", 1)
cases = {
	"fixed-index": ((fixtures / "permutation_provider.p").read_text(), fixed, "observed"),
	"imported-graph": (graph_provider,
		"#import Nat;#import helper;#import f;#import main;read :=" + graph_client +
		"last_eq:=#Act last;last_eq::last==(Nat.succ Nat.zero);", "last_eq"),
}

for name, (provider_text, client_text, root) in cases.items():
	directory = args.work / name
	directory.mkdir()
	provider_source, provider = directory / "provider.p", directory / "provider.a"
	provider_source.write_text(provider_text)
	run([args.compiler, provider_source, provider])
	provider_source.unlink()
	source, direct = directory / "client.p", directory / "direct.a"
	source.write_text(client_text)
	r = run([args.compiler, "--fuel", 1000000, 1000000, "--imports", provider, source, direct])
	assert "compiled:" in r.stdout, r.stdout
	total = int(re.search(r"compiled: validation=\d+ work=(\d+);", r.stdout)[1])
	run([args.checker, direct, root])
	expected = direct.read_bytes()
	for old_cut in [0, 10, 100]:
		old, fresh = directory / f"old-{old_cut}.a", directory / f"fresh-{old_cut}.a"
		run([args.old_compiler, "--fuel", 1000000, old_cut, "--imports", provider, source, old])
		source.unlink()
		hidden = provider.with_suffix(".hidden")
		provider.rename(hidden)
		fresh.write_bytes(b"previous output\n")
		run([args.compiler, old, fresh], (1,))
		assert fresh.read_bytes() == b"previous output\n"
		r = run([args.compiler, "--fresh", "--fuel", 1000000, 1000000, old, fresh])
		assert "compiled:" in r.stdout and fresh.read_bytes() == expected, (name, old_cut, r.stdout)
		run([args.checker, fresh, root])
		if old_cut == 0:
			for cut in [0, total // 2, total - 1]:
				pending = directory / f"rebuilt-pending-{cut}.a"
				r = run([args.compiler, "--fresh", "--fuel", 1000000, cut, old, pending])
				assert "pending:" in r.stdout
				run([args.compiler, "--fuel", 1000000, total - cut, pending, pending])
				assert pending.read_bytes() == expected, (name, cut)
				run([args.checker, pending, root])
		hidden.rename(provider)
		source.write_text(client_text)
	cycles = []
	for cycle in range(3):
		projected, native = directory / "projected.p", directory / f"cycle-{cycle}.a"
		run([args.reader, "--source", fresh, projected])
		assert not re.search(r"#(?:object|binder|root|artifact)\b|:::|elaboration_", projected.read_text())
		run([args.compiler, "--imports", provider, projected, native])
		run([args.checker, native, root])
		fresh = native
		cycles.append(hashlib.sha256(native.read_bytes()).hexdigest())
	assert len(set(cycles)) == 1
	report["cases"].append(dict(name=name, source_work=total, old_cuts=[0, 10, 100],
		exact_source_free_fresh=True, exact_replay_cuts=[0, total // 2, total - 1], source_cycles=cycles))
	save()

directory = args.work / "fixed-index"
source, provider = directory / "client.p", directory / "provider.a"
negative = {
	"foreign-nominal": fixed + "other_tag:=@\\b:bool_type=>{off:* bool_type.false;on:* bool_type.true;};bad:=use bool_type other_tag.off;",
	"wrong-result": fixed.replace("observed :: main == (permutation bool_type).nil;",
		"observed :: main == (permutation bool_type).keep bool_type.false (list_type bool_type).nil (list_type bool_type).nil (permutation bool_type).nil;"),
}
for name, text in negative.items():
	source.write_text(text)
	old, target = directory / f"negative-{name}.a", directory / f"rejected-{name}.a"
	run([args.old_compiler, "--fuel", 1000000, 0, "--imports", provider, source, old])
	source.unlink()
	r = run([args.compiler, "--fresh", "--fuel", 1000000, 1000000, old, target], (2,))
	assert "failed:" in r.stdout and "compiled:" not in r.stdout
	run([args.checker, target, "observed"], (1,))
	report["negative"].append(name)

report["inputs_unchanged"] = all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest() == h
	for p, h in report["input_sha256"].items())
assert report["inputs_unchanged"]
report["passed"] = True
save()
print("legacy source reconstruction: two imported clients, old source-free fresh/replay, three source cycles and nominal/result rejection passed")
