#!/usr/bin/env python3
"""Check original Acc/QuickSort through public IR clients.

The optional library is untrusted artifact-only diagnostic input. It skips the
original-source gate and is reported separately from source acceptance.
"""

import argparse
import json
import pathlib
import re
import shutil
import subprocess
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes


parser = argparse.ArgumentParser(description=__doc__)
for name in ["compiler", "solver", "checker", "reader"]:
	parser.add_argument(name, type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--stage", required=True, choices=["acc", "helpers", "quicksort"])
parser.add_argument("--library", type=lambda s: pathlib.Path(s).resolve())
parser.add_argument("--work", type=lambda s: pathlib.Path(s).resolve())
args = parser.parse_args()
fixtures = pathlib.Path(__file__).parent / "fixtures"


with tempfile.TemporaryDirectory(prefix="ir-original-acceptance-") as directory:
	work = args.work or pathlib.Path(directory)
	work.mkdir(parents=True, exist_ok=True)
	log = work / "commands.log"

	def run(command, code=0, timeout=600):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=timeout)
		with log.open("ab") as output:
			output.write((" ".join(map(str, command)) + "\n").encode())
			output.write(result.stdout + result.stderr)
		assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
		return result

	def compile_source(source):
		total = 0
		for chunk in range(16):
			native = work / f"compilation-{chunk}.a"
			result = run([args.compiler, "--fuel", 16001000, 1000000, source, native])
			match = re.search(rb"(compiled|pending|validating): validation=\d+ work=(\d+);", result.stdout)
			assert match, result.stdout
			total += int(match[2])
			print(args.stage, "compilation", chunk, match[1].decode(), total, flush=True)
			if match[1] == b"compiled":
				return native, total
			source = native
		raise AssertionError("Original source did not finish in the recorded 16-million work bound")

	source = work / "original.p"
	if args.stage == "acc":
		program = artifact_text(fixtures / "acc_accessibility.p")
		original = artifact_text(fixtures / "acc_quicksort.p")
		assert program.startswith(original[:original.index("SizedList :=")])
	elif args.stage == "helpers":
		original = artifact_text(fixtures / "acc_quicksort.p")
		program = original[:original.index("quickSortAcc :=")]
	else:
		program = artifact_text(fixtures / "acc_quicksort.p")
	source.write_text(program)
	if args.library:
		native = work / "untrusted-library.a"
		shutil.copyfile(args.library, native)
		total = None
	else:
		native, total = compile_source(source)
	root = {"acc": "natAccessible", "helpers": "append", "quicksort": "quickSort"}[args.stage]
	run([args.checker, native, root])

	if total is not None:
		pending, resumed = work / "source-pending.a", work / "source-resumed.a"
		cut = total // 2
		run([args.compiler, "--fuel", 16001000, cut, source, pending])
		source.unlink()
		run([args.compiler, "--fuel", 16001000, total - cut, pending, resumed])
		assert resumed.read_bytes() == native.read_bytes(), "original source replay"
	else:
		source.unlink()

	if args.stage == "quicksort":
		# The nested runner bounds every public client and its finite loops.
		# Its complete corpus and three source replays have no single-client
		# deadline; that cumulative limit would terminate valid progress.
		run(["python3", pathlib.Path(__file__).with_name("quicksort_explicit.py"),
			args.compiler, args.solver, args.checker, args.reader,
			"--library", native, "--work", work / "results"], timeout=None)
	else:
		labels = ["zero", "one", "two"]
		if args.stage == "helpers":
			provider = native
			source = work / "helper-results.p"
			source.write_bytes((fixtures / "quicksort_helper_results.p").read_bytes())
			results = work / "helper-results.a"
			result = run([args.compiler, "--fuel", 16001000, 3000000,
				"--imports", native, source, results])
			assert b"compiled:" in result.stdout, result.stdout
			run([args.checker, results, "lower_result"])
			source.unlink()
			native = results
			labels = ["lower", "upper", "decision_lower", "decision_upper",
				"partition_empty", "partition_mixed", "measure_empty", "measure_nonempty",
				"append_empty", "append_nonempty", "bounds_lower", "bounds_upper", "bounds_mixed"]
		false_controls = {labels[0]: f"{labels[1]}_expected"}
		if args.stage == "helpers":
			false_controls["bounds_mixed"] = "bounds_mixed_wrong"
		text, _, roots, spine, _ = graph(native)
		definitions = "\n".join(line for line in text.splitlines()
			if not line.startswith("#root ") and not re.search(r"\s:::{0,1}\s", line)) + "\n"
		for label in labels:
			case = work / label
			case.mkdir(exist_ok=True)
			selected = {name: spine(roots[f"{label}_{name}"])[1][0]
				for name in ["result", "expected"]}
			if label in false_controls:
				selected["wrong"] = spine(roots[false_controls[label]])[1][0]
			request, inert, actual, both = [case / name for name in
				["request.a", "inert.a", "actual.a", "both.a"]]
			request.write_text(definitions + "".join(
				f"#root {name}_nf (#proof_reduce_v1 {proof});\n"
				for name, proof in selected.items()))
			run([args.reader, request, inert])
			reduction = run([args.solver, inert, "result_nf", actual, 3000000, 2000000])
			if label == labels[1]:
				steps = int(re.search(rb"verified: validation=\d+ work=(\d+);", reduction.stdout)[1])
				pending, resumed = case / "pending.a", case / "resumed.a"
				cut = steps // 2
				run([args.solver, inert, "result_nf", pending, 3000000, cut])
				run([args.solver, pending, "result_nf", resumed, 3000000, steps - cut])
				assert resumed.read_bytes() == actual.read_bytes(), f"original {args.stage} reduction replay"
			run([args.solver, actual, "expected_nf", both, 3000000, 2000000])
			if label in false_controls:
				run([args.solver, both, "wrong_nf", both, 3000000, 2000000])
			result_text, _, result_roots, result_spine, _ = graph(both)
			proof = result_spine(result_roots["result_nf"])[1][0]
			sequent = result_spine(result_spine(result_roots["expected_nf"])[1][1])[1]
			both.write_text(result_text + f"#root same (#proof_claim_v1 {proof} {' '.join(sequent)});\n")
			run([args.checker, both, "same"])
			if label in false_controls:
				wrong = result_spine(result_spine(result_roots["wrong_nf"])[1][1])[1]
				both.write_text(result_text + f"#root wrong (#proof_claim_v1 {proof} {' '.join(wrong)});\n")
				run([args.checker, both, "wrong"], 1)
			print("original", args.stage, label, "result verified", flush=True)

	if args.stage == "helpers":
		for name in ["wrong_bound", "swapped_fields"]:
			bad_source, failed, resumed = [work / f"{name}{suffix}" for suffix in
				[".p", "-failed.a", "-resumed.a"]]
			bad_source.write_bytes((fixtures / f"quicksort_helper_{name}.p").read_bytes())
			result = run([args.compiler, "--fuel", 3000000, 2000000,
				"--imports", provider, bad_source, failed], 2)
			assert b"failed:" in result.stdout, result.stdout
			bad_source.unlink()
			result = run([args.compiler, "--fuel", 3000000, 0, failed, resumed], 2)
			assert b"failed:" in result.stdout, result.stdout
			assert resumed.read_bytes() == failed.read_bytes(), name
			print("original helpers", name, "terminal rejection and exact source-free replay", flush=True)

	mode = "artifact-only diagnostic" if args.library else "original-source acceptance"
	(work / "result.json").write_text(json.dumps({"stage": args.stage,
		"mode": mode, "source_work": total, "passed": True}, indent=2) + "\n")
	print(f"{args.stage}: {mode}, independent checks, actual results and replay passed", flush=True)
