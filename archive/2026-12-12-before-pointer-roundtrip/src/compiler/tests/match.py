#!/usr/bin/env python3
"""Check source Match lowering through independently checked native induction."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph
from artifact import artifact_text
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]
root = pathlib.Path(__file__).resolve().parents[3]
nat = "Nat := @{zero:*; succ:* -> *;}; "
boolean = "Bool := @{false:*; true:*;}; "

with tempfile.TemporaryDirectory(prefix="ir-source-match-") as directory:
	work = pathlib.Path(directory)

	def run(arguments, code=0):
		r = subprocess.run(list(map(str, arguments)), capture_output=True, timeout=120)
		assert r.returncode == code, (arguments, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text, equal=False):
		source, target = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); run([compiler, source, target]); source.unlink()
		run([checker, target, "main"])
		assert not any(x in artifact_bytes(target) for x in [b"#data_match_", b"#elaboration_match_", b"#data_declaration_"])
		if equal:
			run([checker, target, "expected"])
			text, _, roots, spine, _ = graph(target)
			certificates = [spine(roots[label])[1][0] for label in ["main", "expected"]]
			for label, certificate in zip(["actual_nf", "expected_nf"], certificates):
				text += f"#root {label} (#proof_reduce_v1 {certificate});\n"
			raw, reduced, compared = [work / (name + suffix) for suffix in ["-raw.a", "-reduced.a", "-compared.a"]]
			raw.write_text(text)
			run([solver, raw, "actual_nf", reduced, 1000000, 1000000])
			run([solver, reduced, "expected_nf", compared, 1000000, 1000000])
			run([checker, compared, "actual_nf"]); run([checker, compared, "expected_nf"])
			text, _, roots, spine, _ = graph(compared)
			actual = spine(roots["actual_nf"])[1][0]
			expected_sequent = spine(spine(roots["expected_nf"])[1][1])[1]
			# Native alpha comparison preserves free nominal keys and abstracts
			# fresh schema binders; graph-cell names are not semantic equality.
			text += f"#root same_image (#proof_claim_v1 {actual} {' '.join(expected_sequent)});\n"
			compared.write_text(text); run([checker, compared, "same_image"])
		return target

	add = artifact_text(root / "examples/07_add.p")
	add += "expected := Nat.succ (Nat.succ (Nat.succ (Nat.succ (Nat.succ Nat.zero))));\n"
	compile_text("add", add, True)
	compile_text("assertion-free-add", re.sub(r"^add :: .*;\n", "", add, flags=re.M), True)
	compile_text("null", artifact_text(root / "examples/04_match.p") + "expected := Bool.true;", True)
	compile_text("bool-to-nat", artifact_text(root / "examples/05_bool_to_nat.p") + "expected := Nat.succ Nat.zero;", True)
	compile_text("explicit-value-motive", nat + "main := Nat.zero @(z => Nat) @zero => Nat.zero @succ k => Nat.succ *k; expected := Nat.zero;", True)
	compile_text("explicit-function-motive", nat + "f := \\n:Nat => n @(z => Nat -> Nat) "
		"@zero => (\\m:Nat => m) @succ k => (\\m:Nat => Nat.succ (*k m)); "
		"main := f (Nat.succ Nat.zero) (Nat.succ Nat.zero); expected := Nat.succ (Nat.succ Nat.zero);", True)
	compile_text("recursive-first", nat + "f := \\n:Nat => n @succ k => Nat.succ *k @zero => Nat.zero; "
		"main := f (Nat.succ Nat.zero); expected := Nat.succ Nat.zero;", True)
	compile_text("dependent-fields", nat + "Pack := @{pack:(A:@) -> A -> *;}; "
		"f := \\p:Pack => p @pack A x => Nat.zero; main := f (Pack.pack Nat Nat.zero); expected := Nat.zero;", True)
	compile_text("nested", nat + boolean + "f := \\b:Bool => b @false => (Bool.true @false => Nat.succ Nat.zero @true => Nat.zero) "
		"@true => Nat.succ Nat.zero; main := f Bool.false; expected := Nat.zero;", True)
	compile_text("shadowed-field", nat + "f := \\k:Nat => \\n:Nat => n @zero => k @succ k => Nat.succ *k; "
		"main := f Nat.zero (Nat.succ Nat.zero); expected := Nat.succ Nat.zero;", True)
	compile_text("unused-ih", nat + "f := \\n:Nat => n @zero => Nat.zero @succ k => Nat.zero; "
		"main := f (Nat.succ Nat.zero); expected := Nat.zero;", True)
	ordinary_then_recursive = nat + "D := @{nil:*; node:Nat -> * -> *;}; "
	ordinary_then_recursive += "g := \\d:D => d @node x tail => D.node x *tail @nil => D.nil; "
	compile_text("ordinary-before-recursion", ordinary_then_recursive + "main := g (D.node Nat.zero D.nil); expected := D.node Nat.zero D.nil;", True)
	compile_text("empty-explicit-motive", "Empty := @{}; main := \\v:Empty => v @(z => @); main :: Empty -> @;")
	# Canonical CF reflexivity is admissible even while the path action of
	# induction remains an opaque computation, independently of its reduction.
	compile_text("canonical-induction-reflexivity", nat + "f := \\n:Nat => n @zero => Nat.zero @succ k => Nat.succ *k; main := #Act f; main :: f == f;")

	carrier = nat + boolean + "Carrier := \\b:Bool => b @(z => @) @false => Nat @true => Bool; "
	compile_text("type-level", carrier + "main := Carrier Bool.false; main :: @;")
	compile_text("dependent-motive", carrier + "f := \\b:Bool => b @(z => Carrier z) @false => Nat.zero @true => Bool.false; "
		"main := f Bool.false; main :: Nat; expected := Nat.zero;", True)
	varying = nat + boolean + "f := \\b:Bool => b @false => Nat.zero @true => Bool.true; "
	compile_text("inferred-varying-false", varying + "main := f Bool.false; main :: Nat; expected := Nat.zero;", True)
	compile_text("inferred-varying-true", varying + "main := f Bool.true; main :: Bool; expected := Bool.true;", True)
	compile_text("inferred-varying-recursive", nat + boolean +
		"f := \\n:Nat => n @zero => Nat.zero @succ k => Bool.true; "
		"main := f (Nat.succ Nat.zero); main :: Bool; expected := Bool.true;", True)
	compile_text("inferred-unpack", nat + "Pack := @{pack:(A:@) -> A -> *;}; "
		"unpack := \\p:Pack => p @pack A x => x; "
		"main := unpack (Pack.pack Nat Nat.zero); main :: Nat; expected := Nat.zero;", True)
	compile_text("dependent-path-motive", nat + "f := \\n:Nat => n @(z => z == z) "
		"@zero => #Act Nat.zero @succ k => #Act (Nat.succ k); main := f Nat.zero;")
	inferred_path = nat + "f := \\n:Nat => n @zero => #Act Nat.zero @succ k => #Act (Nat.succ k); "
	compile_text("inferred-dependent-path", inferred_path + "main := f (Nat.succ Nat.zero);")
	compile_text("inferred-dependent-path-post-check", inferred_path + "f :: (n:Nat) -> n == n; main := f (Nat.succ Nat.zero);")
	compile_text("inferred-field-preimage", nat + "Pair := @{pair:Nat -> Nat -> *;}; "
		"f := \\p:Pair => p @pair x y => #Act (Pair.pair x y); f :: (p:Pair) -> p == p; "
		"main := f (Pair.pair Nat.zero (Nat.succ Nat.zero));")
	compile_text("dependent-unpack", nat + "Pack := @{pack:(A:@) -> A -> *;}; "
		"typeOf := \\p:Pack => p @(z => @) @pack A x => A; "
		"unpack := \\p:Pack => p @(z => typeOf z) @pack A x => x; "
		"main := unpack (Pack.pack Nat Nat.zero); main :: Nat; expected := Nat.zero;", True)
	partial = "#F #UNSPECIFIED #empty_effects Nat"
	partial_program = nat + f"f := \\q:#U ({partial}) => \\n:Nat => n @(z => {partial}) "
	partial_program += "@zero => #FORCE q @succ k => #FORCE q; main := f;"
	compile_text("partial-motive", partial_program)
	match_capture = nat + "D := @{box:Nat -> *;}; F := \\d:D => d @box n => @{one:*;}; X := F (D.box Nat.zero); "
	compile_text("match-capture-same", match_capture + "Y := F (D.box Nat.zero); main := X.one; main :: Y;")
	constant_nominal = nat + "Box := \\n:Nat => @{box:*;}; T := Box Nat.zero; "
	compile_text("constant-before-preimage", constant_nominal + "f := \\n:Nat => n @zero => T.box @succ k => T.box; "
		"f :: Nat -> T; main := f (Nat.succ Nat.zero); main :: T;")
	one_family = "One := @{one:*;}; Box := \\x:One => @{box:*;}; T := Box One.one; "
	compile_text("explicit-candidate-selection", one_family + "f := \\x:One => x @(z => Box z) @one => T.box; "
		"f :: (x:One) -> Box x; main := f One.one;")
	# The authored expectation also supplies the motive through expected checking.
	compile_text("expected-candidate-selection", one_family + "f := \\x:One => x @one => T.box; "
		"f :: (x:One) -> Box x; main := f One.one;")

	bad_programs = [
		varying + "main := f Bool.false; main :: Bool;",
		varying + "main := f Bool.true; main :: Nat;",
		match_capture + "Y := F (D.box (Nat.succ Nat.zero)); main := X.one; main :: Y;",
		partial_program + f"bad := \\q:#U ({partial}) => #EXTRACT (f q Nat.zero);",
		carrier + "f := \\b:Bool => b @(z => Carrier z) @false => Bool.false @true => Bool.false; main := f Bool.false;",
		artifact_text(root / "examples/negative/04_recursive_motive_conflict.p"),
		artifact_text(root / "examples/negative/03_ih_on_nonrecursive_field.p"),
		nat + "f := \\n:Nat => n @zero => Nat.zero; main := f Nat.zero;",
		nat + "f := \\n:Nat => n @zero => Nat.zero @succ k => Nat.zero @zero => Nat.zero; main := f Nat.zero;",
		nat + "f := \\n:Nat => n @zero => Nat.zero @unknown => Nat.zero; main := f Nat.zero;",
		nat + "f := \\n:Nat => n @zero k => Nat.zero @succ k => Nat.zero; main := f Nat.zero;",
		nat + "f := \\n:Nat => n @zero => Nat.zero @succ => Nat.zero; main := f Nat.zero;",
		nat + "f := \\n:Nat => n @zero => Nat.zero @succ k extra => Nat.zero; main := f Nat.zero;",
		nat + boolean + "main := Nat.zero @(z => Bool) @zero => Nat.zero @succ k => Nat.zero;",
		nat + boolean + "f := \\n:Nat => n @zero => Nat.zero @succ k => Nat.succ *k; main := f Nat.zero; main :: Bool;",
		nat + "f := \\n:Nat => n @zero => Nat.zero @succ k => ((\\k:Nat => *k) k); main := f Nat.zero;",
		nat + "main := *Nat;",
		"main := @ @false => @;",
		nat + "main := Nat.zero @zero => Nat.zero @(z => Nat) @succ k => Nat.zero;",
		nat + "f := \\n:Nat => n @zero => Nat.zero @succ k => Nat.succ *k; main := #Act f; main :: f == (\\n:Nat => Nat.zero);",
	]
	for number, text in enumerate(bad_programs):
		source, target = work / "bad.p", work / "bad.a"
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1)
		assert target.read_bytes() == b"previous output\n", number

	def advance(source, target, fuel=1000000, validation=1000000, fresh=False):
		r = run([compiler, "--fuel", validation, fuel, *(["--fresh"] if fresh else []), source, target])
		match = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[2]), int(match[3])

	# A small uniform Match keeps exhaustive replay checks independent of .p.
	source, whole, pending, final = [work / name for name in ["replay.p", "whole.a", "pending.a", "final.a"]]
	path_definition = inferred_path[len(nat):].replace("f :=", "path :=")
	varying_definition = varying[len(nat + boolean):].replace("f :=", "varying :=")
	source.write_text(ordinary_then_recursive + path_definition + boolean + varying_definition +
		"f := \\b:Bool => b @false => Bool.true @true => Bool.false; main := f Bool.true;")
	assert advance(source, whole)[0] == "compiled"
	_, _, total = advance(source, whole)
	for cut in sorted({0, 1, 17, total // 2, total - 1}):
		state, _, count = advance(source, pending, cut); assert state == "pending" and count == cut
		before = pending.read_bytes(); run([reader, pending, final]); assert final.read_bytes() == before
		run([checker, pending, "compilation"], 1)
		assert advance(pending, final, 0, 0) == ("validating", 0, 0) and final.read_bytes() == before
		assert advance(pending, final, total - cut)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	source.unlink(); assert advance(pending, final)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	# Observe corruption at a real Match stage of a smaller independent input.
	source.write_text(boolean + "f := \\b:Bool => b @false => Bool.true @true => Bool.false; main := f Bool.true;")
	state, _, total = advance(source, whole); assert state == "compiled"
	for cut in [*range(1, min(total, 128)), 128, 256, 512, 1024, 2048, total // 2]:
		if cut >= total:
			continue
		assert advance(source, pending, cut)[0] == "pending"
		stage = re.search(rb"#elaboration_match_\w+", artifact_bytes(pending))
		if stage:
			break
	else:
		raise AssertionError("no saved Match stage")
	bad = work / "bad-stage.a"; bad.write_bytes(artifact_bytes(pending).replace(stage[0], b"#elaboration_data_bound_v1"))
	final.write_bytes(b"previous output\n")
	run([compiler, "--fuel", 1000000, 1000000, bad, final], 1); assert final.read_bytes() == b"previous output\n"
	assert advance(bad, final, fresh=True)[0] == "compiled"
	assert artifact_text(final) == artifact_text(whole)
	run([checker, final, "main"])
	source.unlink(); assert advance(pending, final)[0] == "compiled" and final.read_bytes() == whole.read_bytes()
	run([checker, final, "main"])
	provider = final; consumer = work / "consumer.p"; native = work / "consumer.a"
	consumer.write_text("#import Bool; #import f; main := f Bool.false; main :: Bool;")
	run([compiler, "--imports", provider, consumer, native]); provider.unlink(); consumer.unlink()
	run([checker, native, "main"])
	# Native Solve receives only checked lowered induction, never Match syntax.
	run([solver, native, "main", final, 1000000, 1000000]); run([checker, final, "main"])
	print("match: shared native lowering, source examples/images, inferred returning families and dependent unpacking, checked motives/IHs, rejected arity/coverage/phase/conflicts, exact staged replay and deleted-provider native use passed")
