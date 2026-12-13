#!/usr/bin/env python3
"""Check guarded native Solve workspaces and fresh-process prefix admission."""

import pathlib
import re
import subprocess
import sys
import tempfile
from artifact import artifact_text
from artifact import artifact_bytes

solve, checker, reader, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]

with tempfile.TemporaryDirectory(prefix="ir-rewrite-solve-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		result = subprocess.run([str(arg) for arg in args], capture_output=True, timeout=60)
		assert result.returncode == code, (args, result.returncode, result.stdout, result.stderr)
		return result

	def advance(source, target, validation, fuel, code=0, fresh=False):
		result = run([solve, *(["--fresh"] if fresh else []), source, "main", target, validation, fuel], code)
		if code != 1:
			match = re.fullmatch(rb"(verified|validating|pending|blocked|failed): validation=(\d+) work=(\d+); artifact saved\n", result.stdout)
			assert match, result.stdout
			return match[1].decode(), int(match[2]), int(match[3])
		return result

	def checkpoint_parts(artifact):
		text = artifact_text(artifact)
		definitions = dict(re.findall(r"^(\w+) := (.*);$", text, re.MULTILINE))
		roots = re.findall(r"^#root (\w+) (\w+);$", text, re.MULTILINE)

		def spine(reference):
			parts = []
			while reference in definitions:
				tokens = definitions[reference].split()
				if len(tokens) != 2:
					break
				parts.append((reference, tokens[0], tokens[1]))
				reference = tokens[0]
			return definitions.get(reference, reference), list(reversed(parts))

		jobs = [(name, ref, spine(ref)[1]) for name, ref in roots if spine(ref)[0] == "#verification_request_v1"]
		assert len(jobs) == 1, jobs
		return text, definitions, jobs[0], spine

	def mutate_field(artifact, name, index, value, registry=False):
		text, definitions, (_, _, fields), spine = checkpoint_parts(artifact)
		if registry:
			head, fields = spine(fields[0][2])
			assert head == "#verification_registry_v1"
		alias, function, previous = fields[index]
		old = f"{alias} := {function} {previous};"
		assert text.count(old) == 1
		target = work / (name + ".a")
		target.write_text(text.replace(old, f"{alias} := {function} {value};"))
		return target

	input_file = work / "input.a"
	input_file.write_text("#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @; #root main u; #root sibling e;")
	canonical = work / "canonical.a"
	run([reader, input_file, canonical])
	whole, partial, continued = [work / name for name in ["whole.a", "partial.a", "continued.a"]]
	state, validation, total = advance(canonical, whole, 100000, 100000)
	assert state == "verified" and validation == 3 and total > 3
	assert b" ::: " in artifact_bytes(whole) and b"#verification_request_v1" not in artifact_bytes(whole)
	run([checker, whole, "main"])
	assert advance(canonical, partial, 100000, 3)[0] == "pending"
	input_file.unlink()
	before = partial.read_bytes()
	assert b" ::: " not in artifact_bytes(before) and b"#root sibling " in artifact_bytes(before)
	assert run([checker, partial, "main"], 1).returncode == 1
	resaved = work / "inert.a"
	run([reader, partial, resaved])
	assert resaved.read_bytes() == before
	assert advance(partial, continued, 0, 0) == ("validating", 0, 0) and continued.read_bytes() == before
	assert advance(partial, continued, 2, 100000)[0] == "validating" and continued.read_bytes() == before
	assert advance(partial, continued, 100000, total - 3)[0] == "verified"
	assert continued.read_bytes() == whole.read_bytes(), "split work changed the completed native artifact"
	run([checker, continued, "main"])

	# Workspace metadata must not consume an ordinary user binding. Malformed
	# workspace selection rejects before replacing the previous output.
	collision = work / "collision.a"
	collision.write_text("#artifact v1; e := #proof_context_empty_v1; #root main e; #root _verification0 e;")
	assert advance(collision, partial, 0, 0) == ("validating", 0, 0)
	assert b"#root _verification0 " in artifact_bytes(partial) and b"#root _verification1 " in artifact_bytes(partial)
	assert advance(partial, continued, 100000, 100000)[0] == "verified"
	run([checker, continued, "_verification0"])
	multiple = work / "multiple.a"
	text, _, (_, job, _), _ = checkpoint_parts(partial)
	multiple.write_text(text + f"#root another_job {job};\n")
	for fixture, root in [(partial, "_verification1"), (partial, "missing"), (multiple, "main")]:
		continued.write_bytes(b"previous output\n")
		run([solve, fixture, root, continued, "100000", "100000"], 1)
		assert continued.read_bytes() == b"previous output\n"
	# Restore the original partial certificate used by the corruption cases.
	assert advance(canonical, partial, 100000, 3)[0] == "pending"

	for name, bad, message in [
		("bad-residual", mutate_field(partial, "bad-residual", 4, "#context_empty_v1"), b"residual"),
		("past-terminal", mutate_field(partial, "past-terminal", 3, "#u64_18446744073709551615"), b"terminal"),
		("universe-is-not-count", mutate_field(partial, "universe-is-not-count", 3, "#U0"), b"mismatch"),
		("changed-version", mutate_field(partial, "changed-version", 1, "#u64_30", True), b"registry"),
		("canonical-source-version", mutate_field(partial, "canonical-source-version", 1, "#u64_28", True), b"registry"),
		("canonical-unit-version", mutate_field(partial, "canonical-unit-version", 1, "#u64_27", True), b"registry"),
		("quoted-identity-version", mutate_field(partial, "quoted-identity-version", 1, "#u64_26", True), b"registry"),
		("returning-witness-version", mutate_field(partial, "returning-witness-version", 1, "#u64_25", True), b"registry"),
		("indexed-elimination-version", mutate_field(partial, "indexed-elimination-version", 1, "#u64_24", True), b"registry"),
		("prefix-recovery-version", mutate_field(partial, "prefix-recovery-version", 1, "#u64_23", True), b"registry"),
		("indexed-introduction-version", mutate_field(partial, "indexed-introduction-version", 1, "#u64_22", True), b"registry"),
		("index-signature-version", mutate_field(partial, "index-signature-version", 1, "#u64_21", True), b"registry"),
		("constructor-action-version", mutate_field(partial, "constructor-action-version", 1, "#u64_20", True), b"registry"),
		("candidate-control-version", mutate_field(partial, "candidate-control-version", 1, "#u64_19", True), b"registry"),
		("uniform-match-version", mutate_field(partial, "uniform-match-version", 1, "#u64_18", True), b"registry"),
		("nominal-captures-version", mutate_field(partial, "nominal-captures-version", 1, "#u64_17", True), b"registry"),
		("uncaptured-declaration-version", mutate_field(partial, "uncaptured-declaration-version", 1, "#u64_16", True), b"registry"),
		("shared-producer-version", mutate_field(partial, "shared-producer-version", 1, "#u64_15", True), b"registry"),
		("induction-version", mutate_field(partial, "induction-version", 1, "#u64_14", True), b"registry"),
		("constructor-version", mutate_field(partial, "constructor-version", 1, "#u64_13", True), b"registry"),
		("datatype-elaboration-version", mutate_field(partial, "datatype-elaboration-version", 1, "#u64_12", True), b"registry"),
		("schema-version", mutate_field(partial, "schema-version", 1, "#u64_11", True), b"registry"),
		("universe-version", mutate_field(partial, "universe-version", 1, "#u64_10", True), b"registry"),
		("data-version", mutate_field(partial, "data-version", 1, "#u64_9", True), b"registry"),
		("program-result-trial-version", mutate_field(partial, "program-result-trial-version", 1, "#u64_8", True), b"registry"),
		("explicit-confirmation-version", mutate_field(partial, "explicit-confirmation-version", 1, "#u64_7", True), b"registry"),
		("automatic-rewrite-version", mutate_field(partial, "automatic-rewrite-version", 1, "#u64_6", True), b"registry"),
		("returning-version", mutate_field(partial, "returning-version", 1, "#u64_5", True), b"registry"),
		("canonical-observation-version", mutate_field(partial, "canonical-observation-version", 1, "#u64_4", True), b"registry"),
		("observation-trial-version", mutate_field(partial, "observation-trial-version", 1, "#u64_3", True), b"registry"),
		("prior-version", mutate_field(partial, "prior-version", 1, "#u64_2", True), b"registry"),
		("old-version", mutate_field(partial, "old-version", 1, "#u64_1", True), b"registry"),
	]:
		continued.write_bytes(b"previous output\n")
		result = advance(bad, continued, 100000, 100000, 1)
		assert message in result.stderr, (name, result.stderr)
		assert continued.read_bytes() == b"previous output\n"
	assert advance(work / "changed-version.a", continued, 100000, 100000, fresh=True)[0] == "verified"
	assert advance(work / "program-result-trial-version.a", continued, 100000, 100000, fresh=True)[0] == "verified"
	run([checker, continued, "main"])
	# Changing an unused sibling cannot reuse the old accepted prefix.
	changed = work / "changed-sibling.a"
	changed.write_text(re.sub(r"^#root sibling \w+;$", "#root sibling (#proof_claim_v1 #proof_context_empty_v1 #context_judgement_v1 #context_empty_v1 #U0 #no_classifier_v1);", artifact_text(partial), flags=re.MULTILINE))
	continued.write_bytes(b"previous output\n")
	assert b"closure changed" in advance(changed, continued, 100000, 100000, 1).stderr
	assert continued.read_bytes() == b"previous output\n"

	false = work / "false.a"
	false.write_text("#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @; bad := #proof_claim_v1 u #value_type_judgement_v1 #context_empty_v1 @ @; #root main u; #require bad;")
	assert advance(false, continued, 100000, 100000, 2)[0] == "failed"
	assert b" ::: " not in artifact_bytes(continued)
	assert advance(continued, partial, 100000, 0, 2)[0] == "failed"
	run([checker, partial, "main"], 1)

	# Supplied assurances remain untrusted input records when checking fails;
	# retaining one must not become a reason to generate any new assurance.
	supplied = work / "supplied.a"
	supplied.write_text("#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e @; "
		"v := #proof_type_value_v1 u; d := #inferred_v1 v (#sequent_v1 #value_judgement_v1 #context_empty_v1 @ #U1); "
		"#root main d; d ::: @;")
	assert advance(supplied, continued, 100000, 100000, 2)[0] == "failed"
	assert artifact_bytes(continued).count(b" ::: ") == 1
	run([checker, continued, "main"], 1)

	# A complex source-produced derivation resumes with no source processor.
	source, compiled = work / "function.p", work / "function.a"
	source.write_text("f := \\A:#U1 => \\x:A => x; main := #Act f; main :: f == f;")
	run([compiler, source, compiled])
	original = compiled.read_bytes()
	assert advance(compiled, partial, 100000, 7)[0] == "pending"
	source.unlink()
	compiled.unlink()
	assert artifact_bytes(partial).count(b" ::: ") == artifact_bytes(original).count(b" ::: ")
	assert advance(partial, continued, 100000, 100000)[0] == "verified"
	assert not any(marker in artifact_bytes(continued) for marker in [b"#source_", b"#infer_", b"#elaboration_", b"#elaborate_"])
	run([checker, continued, "main"])

	for invalid in ["-1", "01", "18446744073709551616"]:
		whole.write_bytes(b"previous output\n")
		run([solve, canonical, "main", whole, invalid, "1"], 1)
		assert whole.read_bytes() == b"previous output\n"

print("solve-cli: guarded native checkpoints, fresh zero/split work, changed states/versions/siblings, failed claims and source-free completion passed")
