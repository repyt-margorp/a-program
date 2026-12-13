#!/usr/bin/env python3
"""Check actual typed root rewriting, equality publication and guarded restart."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements
from artifact import artifact_bytes

solver, checker, reader, compiler = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
base = """#artifact v1; #binder x;
e := #proof_context_empty_v1;
u := #proof_universe_v1 e #U1;
v := #proof_type_value_v1 (#proof_universe_v1 e #U0);
gx := #proof_context_extend_v1 e u x;
ret := #proof_return_v1 (#proof_variable_v1 gx x);
lam := #proof_lambda_v1 u ret x;
app := #proof_application_v1 lam v;
value := #proof_extract_v1 app;
pn := #proof_reduce_v1 value;
eq := #proof_confirmation_v1 u value pn;
"""

with tempfile.TemporaryDirectory(prefix="ir-rewrite-program-") as directory:
	work = pathlib.Path(directory)

	def run(command, code=0):
		result = subprocess.run(list(map(str, command)), capture_output=True, timeout=60)
		assert result.returncode == code, (command, result.returncode, result.stdout, result.stderr)
		return result

	def check(text, name, valid=True):
		p, artifact = work / (name + ".txt"), work / (name + ".a")
		p.write_text(text); run([reader, p, artifact]); p.unlink()
		run([checker, artifact, "main"], 0 if valid else 1)
		return artifact

	def advance(source, target, fuel, validation=1000000, root="main", type_root="T", code=0, fresh=False):
		args = [solver, *(["--fresh"] if fresh else []), "--reduce", type_root, source, root, target, validation, fuel]
		result = run(args, code)
		if code == 1:
			return result
		match = re.fullmatch(rb"(reduced|pending|validating|blocked|failed): validation=(\d+) work=(\d+); artifact saved\n", result.stdout)
		assert match, result.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	# The forward certificate rewrites code; the old normalize API keeps code.
	check(base + "#root main (#proof_claim_v1 pn #value_judgement_v1 #context_empty_v1 #U0 #U1);", "forward-subject")
	check(base + "#root main (#proof_claim_v1 (#proof_normalize_v1 value) #value_judgement_v1 #context_empty_v1 #U0 #U1);", "classifier-only", False)
	check(base + "#root main eq;", "typed-confirmation")
	check(base + "#root main (#proof_reduce_v1 u);", "formation-is-not-term", False)
	check(base + "#root main (#reduce_sequent_v1 (#sequent_v1 #value_judgement_v1 #context_empty_v1 #U0 #U1) (#normal_form_v1 #U0));", "controls-not-evidence", False)
	bad = """constant := #proof_lambda_v1 u (#proof_return_v1 (#proof_weaken_v1 v gx)) x;
bad_app := #proof_application_v1 constant (#proof_type_value_v1 u);
"""
	check(base + bad + "#root main (#proof_reduce_v1 bad_app);", "untyped-expansion", False)
	canonical = "#proof_rewrite_v1 u value pn eq #rewrite_label_v1_main #rewrite_label_v1_T"
	check(base + f"#root main ({canonical});", "rewrite-record")
	check(base + f"#root main ({canonical.replace(' pn eq ', ' v (#proof_confirmation_v1 u value v) ')});", "wrong-reduction-association", False)
	check(base + f"#root main ({canonical.replace('#rewrite_label_v1_main', '#compile_label_v1_main')});", "wrong-selector-kind", False)
	check(base + f"#root main (#proof_claim_v1 ({canonical}) #value_judgement_v1 #context_empty_v1 #U0 #U1);", "metadata-is-not-value", False)
	check(base + f"#root main ({canonical.replace('v1 u value', 'v1 (#proof_weaken_v1 u gx) value')});", "foreign-type-context", False)
	# Shared native elaboration now supplies the computation-lambda action.
	check(base + "#root main (#proof_reduce_v1 lam);", "forward-lambda")
	pi_program = check(base + "#root T (#proof_pi_v1 u (#proof_f_v1 (#proof_weaken_v1 u gx) #TOTAL #empty_effects) x); #root main lam;", "unsupported-pi-program")
	assert advance(pi_program, work / "pi-normal.a", 1000000)[0] == "reduced"
	run([checker, work / "pi-normal.a", "main"])

	# End-to-end source -> native artifact -> rewritten program and equality.
	source, initial, whole, pending, final = [work / name for name in ["program.p", "program.a", "whole.a", "pending.a", "final.a"]]
	source.write_text("T := #U1; T_alias := T; main := #EXTRACT ((\\A:#U1 => A) @); alias := main; main :: #U1; _verification0 := @; _reduction0 := @;")
	run([compiler, source, initial]); source.unlink()
	obligations = statements(initial)
	state, _, steps = advance(initial, whole, 1000000)
	assert state == "reduced"
	text, _, roots, _, subject = graph(whole)
	assert subject("main") == "#U0" and subject("alias") != "#U0"
	assert "_reduction1" in roots and "_reduction2" not in roots
	assert all(statement in statements(whole) for statement in obligations), "original obligation/provenance changed"
	assert all(name in artifact_bytes(whole) for name in [b"#proof_reduce_v1", b"#proof_convert_v1", b"#proof_family_instance_v1"])
	assert b"#proof_generate_rewrite_v1" not in artifact_bytes(whole), "certificate producer escaped publication"
	run([checker, whole, "main"]); run([checker, whole, "_reduction1"])
	advance(whole, final, 1000000); assert whole.read_bytes() == final.read_bytes(), "normal code grew history"
	run([reader, whole, final]); assert whole.read_bytes() == final.read_bytes()
	for cut in sorted({0, 1, 2, 17, steps // 2, steps - 1}):
		assert advance(initial, pending, cut)[0] == "pending"
		before = pending.read_bytes(); assert b"_verification1" in before and b"_reduction1" not in before
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final, 1000000, 1)[0] == "validating" and final.read_bytes() == before
		assert advance(pending, final, steps - cut)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	assert advance(initial, pending, 17)[0] == "pending"
	initial.unlink()
	# Changing a selector, even to an alias with identical code/type, must not
	# redirect the saved rewrite's publication target.
	for root, type_root in [("alias", "T"), ("main", "T_alias")]:
		final.write_bytes(b"previous output\n")
		advance(pending, final, 1000000, root=root, type_root=type_root, code=1)
		assert final.read_bytes() == b"previous output\n"
	final.write_bytes(b"previous output\n")
	run([solver, pending, "main", final, 1000000, 1000000], 1); assert final.read_bytes() == b"previous output\n"
	assert advance(pending, final, 1000000)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	assert advance(pending, final, 1000000, fresh=True)[0] == "reduced" and final.read_bytes() == whole.read_bytes()
	# Explicit reset authorizes a new operation; it cannot reuse the rejected
	# selector's work prefix or accidentally publish to the previous selection.
	assert advance(pending, final, 1000000, root="alias", fresh=True)[0] == "reduced"
	assert graph(final)[4]("alias") == "#U0" and graph(final)[4]("main") != "#U0"

	# Raw computation roots use an explicit computation-type certificate.
	comp = check(base + "#root T (#proof_f_v1 u #TOTAL #empty_effects); #root main app;", "computation-program")
	assert advance(comp, final, 1000000)[0] == "reduced"
	run([checker, final, "_reduction0"])
	assert graph(final)[4]("main").startswith("#RETURN")
	wrong = check(base + "#root T (#proof_universe_v1 e #U0); #root main value;", "wrong-type-input")
	assert advance(wrong, pending, 1000000, code=2)[0] == "failed"
	assert b"#root _reduction0 " not in artifact_bytes(pending)
	# Preserve older valid raw roots when publishing the latest shadowing one.
	shadow = work / "shadow.a"
	shadow.write_text("#artifact v1; e := #proof_context_empty_v1; a := #proof_universe_v1 e @; b := #proof_universe_v1 e #U1; #root main a; #root main b;")
	run([solver, shadow, "main", final, 1000000, 1000000]); run([checker, final, "main"])
	print("rewrite: forward typed code, HOTT confirmations, preserved provenance/aliases, exact selector binding, fresh partitions, normal-root idempotence and shadowed-root publication passed")
