#!/usr/bin/env python3
"""Save/resume the actual source-module computation, including fresh binders."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
with tempfile.TemporaryDirectory(prefix="ir-rewrite-compilation-") as directory:
	work = pathlib.Path(directory)

	def run(command, code=0):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=60)
		assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
		return result

	def advance(source, target, fuel, validation=1000000, code=0, providers=(), fresh=False):
		args = [compiler, "--fuel", validation, fuel, *(["--fresh"] if fresh else [])]
		for provider in providers:
			args += ["--imports", provider]
		result = run([*args, source, target], code)
		if code == 1:
			return result
		match = re.search(rb"(compiled|pending|validating|failed|blocked): validation=(\d+) work=(\d+); artifact saved\n$", result.stdout)
		assert match, result.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	def aliases(path):
		text = artifact_text(path)
		definitions = dict(re.findall(r"^(\w+) := (.*);$", text, re.MULTILINE))
		roots = re.findall(r"^#root (\w+) (\w+);$", text, re.MULTILINE)
		assert len(roots) == 1

		def spine(ref):
			parts = []
			while ref in definitions:
				words = definitions[ref].split()
				if len(words) != 2:
					break
				parts.append((ref, words[0], words[1])); ref = words[0]
			return definitions.get(ref, ref), list(reversed(parts))

		head, fields = spine(roots[0][1]); assert head == "#verification_request_v1"
		return text, definitions, fields, spine

	def mutate(path, name, field, value):
		text, _, fields, _ = aliases(path)
		alias, function, old = fields[field]
		bad = work / (name + ".a")
		bad.write_text(text.replace(f"{alias} := {function} {old};", f"{alias} := {function} {value};"))
		return bad

	programs = [
		"main := @; main :: #U1;",
		"main := (\\A:#U1 => A) @; main :: #U1;",
		"main := \\A:#U1 => \\x:A => (\\x:A => x) x;",
		"f := \\A:#U1 => \\x:A => x; main := #Act f; main :: f == f;",
	]
	for index, text in enumerate(programs):
		source, whole, eager, pending, output = [work / (str(index) + suffix) for suffix in [".p", "-whole.a", "-eager.a", "-pending.a", "-out.a"]]
		source.write_text(text)
		run([compiler, source, eager])
		state, _, total = advance(source, whole, 1000000)
		assert state == "compiled" and whole.read_bytes() == eager.read_bytes()
		cuts = {0, 1, 2, 17, total // 2, total - 1}
		if index == 1:
			# Cross every early boundary, including a lookahead that would
			# generate a binder if observation incorrectly committed events.
			cuts.update(range(min(24, total)))
		for cut in sorted(cuts):
			state, _, count = advance(source, pending, cut)
			assert state == "pending" and count == cut
			before = pending.read_bytes()
			assert b"#proof_compile_module_v1" in artifact_bytes(before) and b"#verification_fresh_v2" in artifact_bytes(before)
			assert b" ::: " not in artifact_bytes(before)
			run([reader, pending, output]); assert output.read_bytes() == before
			run([checker, output, "compilation"], 1)
			assert advance(pending, output, 0, 0) == ("validating", 0, 0) and output.read_bytes() == before
			assert advance(pending, output, 1000000, 1)[0] == "validating" and output.read_bytes() == before
			assert advance(pending, output, total - cut)[0] == "compiled"
			assert output.read_bytes() == whole.read_bytes(), (index, cut, "split compilation changed output")
			run([checker, output, "main"])
			assert not any(marker in artifact_bytes(output) for marker in [b"#compile_", b"#compilation_", b"#fresh_object", b"#infer_", b"#source_", b"#elaborate_", b"#elaboration_"])
		source.unlink()
		assert advance(pending, output, 1000000)[0] == "compiled"
		run([reader, output, eager]); assert eager.read_bytes() == output.read_bytes()

	# Keep a checkpoint after lambda elaboration has generated a free context
	# binder; neither hash/name matching nor merging an input binder is allowed.
	source = work / "fresh.p"; source.write_text(programs[1])
	pending, target = work / "fresh.a", work / "target.a"
	assert advance(source, pending, 17)[0] == "pending"
	text, definitions, fields, spine = aliases(pending)
	head, strategy = spine(fields[1][2]); assert head == "#verification_fresh_v2"
	head, events = spine(strategy[0][2]); assert head == "#fresh_object_v1"
	original = re.search(r"\\(\w+) =>", text)[1]
	first, function, old = events[0]
	bad = work / "captured-input.a"
	bad.write_text(text.replace(f"{first} := {function} {old};", f"{first} := {function} {original};"))
	invalid = [bad, mutate(pending, "residual", 4, "#context_empty_v1"),
		mutate(pending, "count", 3, "#u64_18446744073709551615"),
		mutate(pending, "missing-events", 1, "(#verification_fresh_v2 #fresh_objects_empty_v1)")]
	bad = work / "extra-workspace-root.a"
	bad.write_text(text + "#root ignored #proof_context_empty_v1;\n"); invalid.append(bad)
	tail, function, previous = events[1]
	for suffix, extra in [("duplicate", old), ("extra", "extra_key")]:
		bad = work / (suffix + ".a")
		prefix = "#binder extra_key;\n" if suffix == "extra" else ""
		bad.write_text(text.replace("#artifact v1;", "#artifact v1;\n" + prefix, 1).replace(f"{tail} := {function} {previous};", f"{tail} := {function} (#fresh_object_v1 {extra} #fresh_objects_empty_v1);"))
		invalid.append(bad)
	head, registry = spine(fields[0][2]); assert head == "#verification_registry_v1"
	alias, function, old = registry[1]
	for suffix, version in [("old-source-policy", 1), ("prior-source-policy", 2), ("observation-trial-policy", 3), ("canonical-observation-policy", 4), ("returning-policy", 5), ("automatic-rewrite-policy", 6), ("explicit-confirmation-policy", 7), ("program-result-trial-policy", 8), ("data-policy", 9), ("universe-policy", 10), ("schema-policy", 11), ("datatype-elaboration-policy", 12), ("constructor-policy", 13), ("induction-policy", 14), ("shared-producer-policy", 15), ("uncaptured-declaration-policy", 16), ("nominal-captures-policy", 17), ("uniform-match-policy", 18), ("preimage-trial-policy", 19), ("equality-progress-policy", 20), ("constructor-action-policy", 21), ("index-signature-policy", 22), ("indexed-introduction-policy", 23), ("indexed-declaration-policy", 24), ("prefix-recovery-policy", 25), ("indexed-elimination-policy", 26), ("computed-witness-policy", 27), ("quoted-identity-policy", 28), ("canonical-unit-policy", 29), ("canonical-source-policy", 30), ("future-source-policy", 32)]:
		bad = work / (suffix + ".a")
		bad.write_text(text.replace(f"{alias} := {function} {old};", f"{alias} := {function} #u64_{version};")); invalid.append(bad)
	for bad in invalid:
		target.write_bytes(b"previous output\n")
		advance(bad, target, 1000000, code=1)
		assert target.read_bytes() == b"previous output\n"
	# Cover recent and genuinely future profiles as the source strategy evolves.
	current_policy = int(spine(old)[0].removeprefix("#u64_"))
	for version in [*range(31, current_policy), current_policy + 1]:
		bad = work / "changed-source-profile.a"
		bad.write_text(text.replace(f"{alias} := {function} {old};", f"{alias} := {function} #u64_{version};"))
		target.write_bytes(b"previous output\n")
		advance(bad, target, 1000000, code=1)
		assert target.read_bytes() == b"previous output\n"
	# Explicit restart discards a corrupt creation trace, preserving the program.
	assert advance(invalid[0], target, 1000000, fresh=True)[0] == "compiled"
	assert advance(work / "program-result-trial-policy.a", target, 1000000, fresh=True)[0] == "compiled"
	run([checker, target, "main"])

	# Required provider siblings and source expectations are retained as task
	# data after both provider and consumer files disappear.
	provider, consumer = work / "provider.p", work / "consumer.p"
	provider.write_text("id := \\A:#U1 => A; sibling := @; sibling :: #U1;")
	consumer.write_text("#import id; main := id @; main :: #U1;")
	assert advance(consumer, pending, 17, providers=(provider,))[0] == "pending"
	provider.unlink(); consumer.unlink()
	assert advance(pending, target, 1000000)[0] == "compiled"
	assert b"#require " in artifact_bytes(target); run([checker, target, "main"])
	provider.write_text("id := \\A:#U1 => A; sibling := @; sibling :: @;")
	consumer.write_text("#import id; main := id @;")
	assert advance(consumer, pending, 2, providers=(provider,))[0] == "pending"
	provider.unlink(); consumer.unlink()
	assert advance(pending, target, 1000000, code=2)[0] == "failed"
	assert b" ::: " not in artifact_bytes(target)
	assert advance(target, pending, 0, code=2)[0] == "failed"
	run([checker, pending, "main"], 1)

	# Re-export ordinary aliases from one decoded artifact world. Equal schemas
	# in a separately decoded provider do not merge its nominal declarations.
	provider, common, consumer = [work / n for n in ["reexport-provider.p", "reexport-common.p", "reexport-consumer.p"]]
	p, c, result, foreign = [work / n for n in ["reexport-provider.a", "reexport-common.a", "reexport-result.a", "foreign.a"]]
	provider.write_text("Nat:=@{zero:*;succ:*->*;};Box:=\\A:@=>@{box:A->*;};")
	run([compiler, provider, p]); provider.unlink()
	foreign.write_text(artifact_text(p).replace("#root Nat ", "#root ForeignNat ").replace("#root Box ", "#root ForeignBox "))
	common.write_text("#import Nat;#import Box;Nat:=Nat;Box:=Box;value:=(Box Nat).box Nat.zero;")
	run([compiler, "--imports", p, common, c]); p.unlink(); common.unlink()
	consumer.write_text("#import Nat;#import Box;#import value;main:=value;main::Box Nat;")
	run([compiler, "--imports", c, consumer, result]); consumer.unlink()
	consumer.write_text("#import ForeignNat;#import Box;#import value;main:=value;main::Box ForeignNat;")
	target.write_bytes(b"previous output\n")
	run([compiler, "--imports", c, "--imports", foreign, consumer, target], 1)
	assert target.read_bytes() == b"previous output\n"
	c.unlink(); foreign.unlink(); consumer.unlink(); run([checker, result, "main"])

	# A module-result judgement is staging authority, not a native term proof.
	stage = work / "staging-authority.a"
	stage.write_text("#artifact v1; p := #proof_compile_module_v1 #elaboration_empty_v1; "
		"d := #inferred_v1 p (#sequent_v1 #data_judgement_v1 #context_empty_v1 #elaboration_empty_v1 (#compiled_module_v1 #elaboration_empty_v1)); #root main d;")
	target.write_bytes(b"previous output\n")
	assert b"source compilation/check rejected" in run([compiler, stage, target], 1).stderr
	assert target.read_bytes() == b"previous output\n"
	# The lightweight reader knows the finite schema, without executing programs.
	inert = work / "staging-data.a"
	run([reader, stage, inert]); run([checker, inert, "main"], 1)
	# Retained facts share one fresh native check. An unused false sibling
	# must still reject, and a forged completed-batch marker grants no authority.
	provider, native, consumer, whole = [work / name for name in
		["batch-provider.p", "batch-provider.a", "batch-client.p", "batch-whole.a"]]
	provider.write_text("good:=@;good::#U1;sibling:=\\A:@=>A;sibling::(A:@)->@;")
	run([compiler, provider, native]); run([checker, native, "good"])
	consumer.write_text("#import good;main:=good;main::#U1;")
	run([compiler, "--imports", native, consumer, whole]); run([checker, whole, "main"])
	text, definitions, roots, spine, _ = graph(native)
	_, descriptor = spine(roots["sibling"])
	sequent = descriptor[1]
	prefix, _ = definitions[sequent].split()
	bad = work / "batch-false-sibling.a"
	bad.write_text(text.replace(f"{sequent} := {definitions[sequent]};", f"{sequent} := {prefix} #U0;"))
	run([reader, bad, inert]); run([checker, inert, "good"], 1)
	target.write_bytes(b"previous output\n")
	run([compiler, "--imports", inert, consumer, target], 1)
	assert target.read_bytes() == b"previous output\n"
	selected = None
	for cut in [1, 2, 4, 8, 16, 32, 64, 128]:
		if advance(consumer, pending, cut, providers=(native,))[0] != "pending":
			continue
		text, definitions, roots, spine, _ = graph(pending)
		_, fields = spine(roots["compilation"])
		stack, seen = [fields[4]], set()
		while stack:
			key = stack.pop()
			if key in seen:
				continue
			seen.add(key); head, arguments = spine(key)
			if head == "#compile_retained_v1" and len(arguments) == 2 and spine(arguments[1])[0] != "#sequent_v1":
				selected = key; break
			if key in definitions:
				stack.extend(token for token in re.findall(r"\b\w+\b", definitions[key]) if token in definitions)
		if selected:
			break
	assert selected, "No pending retained-fact check"
	prefix, _ = definitions[selected].split()
	forged = work / "forged-batch.a"
	completed = "(#sequent_v1 #context_judgement_v1 #context_empty_v1 #context_empty_v1 #no_classifier_v1)"
	forged.write_text(text.replace(f"{selected} := {definitions[selected]};", f"{selected} := {prefix} {completed};"))
	provider.unlink(); consumer.unlink(); native.unlink()
	target.write_bytes(b"previous output\n")
	advance(forged, target, 1000000, code=1)
	assert target.read_bytes() == b"previous output\n"
	assert advance(pending, target, 1000000)[0] == "compiled" and target.read_bytes() == whole.read_bytes()
	assert advance(forged, target, 1000000, fresh=True)[0] == "compiled"
	# An edited legacy graph cannot restore omitted source presentation. Its
	# exact native claims/identities still match; genuine binary replay above
	# keeps the stronger whole-file byte comparison.
	assert artifact_text(target) == artifact_text(whole)
	run([checker, target, "main"])
	print("retained-admission: complete native sibling checks, forged batch rejection, "
		"deleted-provider replay and fresh reconstruction passed")
	print("compilation: shared eager/bounded IR, fresh binder provenance, zero/split/whole, deleted providers, "
		"corrupt/current-profile controls, exact nominal re-exports and staging-authority rejection passed")
