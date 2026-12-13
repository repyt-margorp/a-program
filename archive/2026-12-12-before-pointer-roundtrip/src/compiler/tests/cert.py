#!/usr/bin/env python3
"""Exercise certificate admission from fresh processes, including dependencies."""

import pathlib
import subprocess
import sys
import tempfile
from artifact import artifact_bytes


frontend = pathlib.Path(sys.argv[1]).resolve()
checker = pathlib.Path(sys.argv[2]).resolve()
base = "empty := #proof_context_empty_v1; u0 := #proof_universe_v1 empty @;\n"

with tempfile.TemporaryDirectory(prefix="ir-rewrite-cert-") as directory:
	work = pathlib.Path(directory)

	def translate(text, name="input", providers=()):
		source = work / (name + ".p")
		artifact = work / (name + ".a")
		source.write_text(text)
		# Explicitly project these unverified recipes into the native debug
		# grammar; ordinary source packing preserves its source module kind.
		arguments = [str(frontend), "--dump"]
		for provider in providers:
			arguments += ["--imports", str(provider)]
		result = subprocess.run([*arguments, str(source), str(artifact)], capture_output=True)
		assert result.returncode == 0 and result.stdout.startswith(b"unverified IR:"), result.stderr
		packed = work / (name + "-packed.a")
		result = subprocess.run([str(frontend), str(artifact), str(packed)], capture_output=True)
		assert result.returncode == 0, result.stderr
		packed.replace(artifact)
		source.unlink()
		return artifact

	def verify(artifact, valid, root="main", message=None):
		before = artifact.read_bytes()
		result = subprocess.run([str(checker), str(artifact), root], capture_output=True)
		assert (result.returncode == 0) == valid, (result.returncode, result.stdout, result.stderr)
		assert artifact.read_bytes() == before, "verification must not alter its input"
		if valid:
			assert result.stdout.startswith(b"verified certificate ")
			assert b"all certificate obligations checked" in result.stdout
		elif message:
			assert message in result.stderr, result.stderr
		return result

	valid = translate(base + "main := u0;\n", "valid")
	verify(valid, True)
	verify(valid, False, root="missing", message=b"missing certificate root")
	honest = translate(base + "main := #proof_claim_v1 u0 #value_type_judgement_v1 #context_empty_v1 @ #U1;\n", "honest")
	verify(honest, True)
	false = translate(base + "main := #proof_claim_v1 u0 #value_type_judgement_v1 #context_empty_v1 @ @;\n", "false")
	verify(false, False, message=b"certificate rejected")
	sibling = translate(base + "bad := #proof_claim_v1 u0 #value_type_judgement_v1 #context_empty_v1 @ @; main := u0;\n", "sibling")
	verify(sibling, False, message=b"certificate rejected: bad")
	for name, expression in [
		("forged", "#sequent_v1 #value_type_judgement_v1 #context_empty_v1 @ @"),
		("control", "#check_v1 #proof_context_empty_v1"),
		("ordinary", "\\x:@ => x"),
	]:
		verify(translate("main := " + expression + ";\n", name), False, message=b"rejected")
	verify(translate("main := #proof_universe_v1 #proof_context_empty_v1 #U18446744073709551615;", "unbounded-level"), True)
	program_check = translate(base + "main := u0; main :: @;\n", "program-check")
	verify(program_check, False, message=b"native statements require descriptors and evidence")
	provider = work / "provider.p"
	provider.write_text(base + "bad := #proof_claim_v1 u0 #value_type_judgement_v1 #context_empty_v1 @ @; good := u0;\n")
	consumer = translate("#import good; main := good;\n", "consumer", (provider,))
	provider.unlink()
	assert b"#require " in artifact_bytes(consumer)
	verify(consumer, False, message=b"required dependency")

	# The dependent identity's certificate binds its formal identities explicitly.
	dependent = work / "dependent-input.a"
	dependent.write_text("#artifact v1; #binder a; #binder x;\n"
		"e := #proof_context_empty_v1; ua := #proof_universe_v1 e @;\n"
		"ga := #proof_context_extend_v1 e ua a;\n"
		"ap := #proof_variable_v1 ga a; at := #proof_value_type_v1 ap;\n"
		"gax := #proof_context_extend_v1 ga at x; xp := #proof_variable_v1 gax x;\n"
		"r := #proof_return_v1 xp; inner := #proof_lambda_v1 at r x;\n"
		"main := #proof_lambda_v1 ua inner a; #root main main;\n")
	canonical = work / "dependent.a"
	result = subprocess.run([str(frontend), str(dependent), str(canonical)], capture_output=True)
	assert result.returncode == 0, result.stderr
	dependent.unlink()
	verify(canonical, True)
	result = subprocess.run([str(frontend), str(canonical), str(work / "resaved.a")], capture_output=True)
	assert result.returncode == 0 and canonical.read_bytes() == (work / "resaved.a").read_bytes()
	verify(work / "resaved.a", True)
	# Native conversion rechecks the two derived types, including a reducible
	# type computation, without source elaboration or saved normal flags.
	conversion = ("#artifact v1; #binder a; #binder x;\n"
		"e := #proof_context_empty_v1; u0 := #proof_universe_v1 e @; u1 := #proof_universe_v1 e #U1;\n"
		"ga := #proof_context_extend_v1 e u1 a; va := #proof_variable_v1 ga a;\n"
		"id := #proof_lambda_v1 u1 (#proof_return_v1 va) a; app := #proof_application_v1 id u0;\n"
		"ty := #proof_value_type_v1 (#proof_extract_v1 app);\n"
		"gx := #proof_context_extend_v1 e u0 x; vx := #proof_variable_v1 gx x;\n"
		"target := #proof_weaken_v1 ty gx;\n")
	verify(translate(conversion + "main := #proof_normalize_v1 (#proof_convert_v1 vx target); #root main main;", "conversion"), True)
	verify(translate(conversion + "main := #proof_convert_v1 vx (#proof_universe_v1 gx #U1); #root main main;", "wrong-conversion"), False)

	hott = "#artifact v1; e := #proof_context_empty_v1; u0 := #proof_universe_v1 e @; u1 := #proof_universe_v1 e #U1;\n"
	verify(translate(hott + "main := #proof_reflexivity_v1 u1 u0; #root main main;", "hott-refl"), True)
	verify(translate(hott + "fam := #proof_diagonal_family_v1 u1; main := #proof_liftr_v1 fam u0; #root main main;", "hott-lift"), True)
	verify(translate(hott + "main := #proof_reflexivity_v1 u0 u0; #root main main;", "hott-bad-universe"), False)
	verify(translate(hott + "main := #proof_value_family_v1 (#proof_type_value_v1 u0); #root main main;", "hott-not-identification"), False)
	verify(translate(hott + "main := #proof_reflexivity_v1 (#proof_f_v1 u1 #TOTAL #empty_effects) (#proof_return_v1 u0); #root main main;", "hott-computation"), True)
	verify(translate(hott + "main := #proof_family_value_v1 (#proof_diagonal_family_v1 (#proof_f_v1 u0 #TOTAL #empty_effects)); #root main main;", "hott-comp-not-value"), False)
	verify(translate(conversion + "main := #proof_confirmation_v1 u1 u0 (#proof_extract_v1 app); #root main main;", "hott-confirmation"), True)
	chosen = ("#artifact v1; #binder a; #binder b; #binder r; #binder x;\n"
		"e := #proof_context_empty_v1; u1 := #proof_universe_v1 e #U1;\n"
		"ga := #proof_context_extend_v1 e u1 a; at := #proof_value_type_v1 (#proof_variable_v1 ga a);\n"
		"gb := #proof_context_extend_v1 ga (#proof_universe_v1 ga #U1) b;\n"
		"fam := #proof_diagonal_family_v1 (#proof_universe_v1 gb #U1);\n"
		"rt := #proof_family_instance_v1 fam (#proof_variable_v1 gb a) (#proof_variable_v1 gb b);\n"
		"gr := #proof_context_extend_v1 gb rt r; gx := #proof_context_extend_v1 gr (#proof_weaken_v1 at gr) x;\n"
		"chosen := #proof_value_family_v1 (#proof_variable_v1 gx r);\n"
		"main := #proof_liftr_v1 chosen (#proof_variable_v1 gx x); #root main main;\n")
	verify(translate(chosen, "hott-chosen"), True)
	context_map = ("#artifact v1; #binder a; #binder x;\n"
		"e := #proof_context_empty_v1; u0 := #proof_universe_v1 e @; u1 := #proof_universe_v1 e #U1; u2 := #proof_universe_v1 e #U2;\n"
		"ga := #proof_context_extend_v1 e u2 a; at := #proof_value_type_v1 (#proof_variable_v1 ga a);\n"
		"gax := #proof_context_extend_v1 ga at x; vx := #proof_variable_v1 gax x;\n"
		"s0 := #proof_map_empty_v1 e; s1 := #proof_map_extend_v1 s0 ga u1;\n"
		"sigma := #proof_map_extend_v1 s1 gax u0;\n")
	verify(translate(context_map + "main := #proof_substitute_v1 vx sigma; #root main main;", "map-substitute"), True)
	verify(translate(context_map + "main := #proof_map_extend_v1 s1 gax (#proof_return_v1 u0); #root main main;", "map-computation"), False)
	verify(translate(context_map + "main := #proof_substitute_v1 vx s1; #root main main;", "map-missing-entry"), False)
	verify(translate(context_map + "main := #sequent_v1 #local_judgement_v1 #context_empty_v1 #map_empty_v1 (#context_map_v1 #context_empty_v1); #root main main;", "map-forged"), False)
	boundary = ("#artifact v1; #binder t; #binder x;\n"
		"e := #proof_context_empty_v1; u0 := #proof_universe_v1 e @; u1 := #proof_universe_v1 e #U1; u2 := #proof_universe_v1 e #U2;\n"
		"gt := #proof_context_extend_v1 e u2 t; tt := #proof_value_type_v1 (#proof_variable_v1 gt t); gx := #proof_context_extend_v1 gt tt x;\n"
		"m0 := #proof_map_empty_v1 e; mt := #proof_map_extend_v1 m0 gt u1;\n"
		"b0 := #proof_boundary_empty_v1 e; fam := #proof_diagonal_family_v1 u2; r := #proof_reflexivity_v1 u2 u1;\n"
		"bt := #proof_boundary_extend_v1 b0 mt mt fam r; tf := #proof_scoped_action_v1 tt bt;\n"
		"mx := #proof_map_extend_v1 (#proof_boundary_left_v1 bt) gx u0; p := #proof_reflexivity_v1 u1 u0;\n")
	verify(translate(boundary + "bx := #proof_boundary_extend_v1 bt mx mx tf p; main := #proof_scoped_action_v1 (#proof_variable_v1 gx x) bx; #root main main;", "scoped-boundary"), True)
	verify(translate(boundary + "main := #proof_boundary_extend_v1 bt mx mx tf r; #root main main;", "boundary-bad-center"), False)
	cbpv_action = (boundary + "bx := #proof_boundary_extend_v1 bt mx mx tf p;\n"
		"sx := #proof_scoped_action_v1 (#proof_variable_v1 gx x) bx;\n"
		"sf := #proof_f_v1 (#proof_weaken_v1 tt gx) #TOTAL #empty_effects;\n"
		"ff := #proof_scoped_f_v1 sf bx tf; ret := #proof_return_v1 (#proof_variable_v1 gx x);\n")
	verify(translate(cbpv_action + "main := #proof_scoped_return_v1 ret bx ff sx; #root main main;", "scoped-return"), True)
	verify(translate(cbpv_action + "main := #proof_extract_v1 (#proof_normalize_v1 (#proof_scoped_return_v1 ret bx ff sx)); #root main main;", "scoped-return-extract"), True)
	verify(translate(cbpv_action + "main := #proof_scoped_return_v1 ret bx ff r; #root main main;", "scoped-return-wrong-witness"), False)
	verify(translate(cbpv_action + "main := #proof_scoped_return_v1 ret bx tf sx; #root main main;", "scoped-return-wrong-family-phase"), False)
	verify(translate(boundary + "bx := #proof_boundary_extend_v1 bt mx mx tf p; sf := #proof_f_v1 (#proof_weaken_v1 tt gx) #UNSPECIFIED #empty_effects; main := #proof_scoped_f_v1 sf bx tf; #root main main;", "scoped-f-partial"), False)
	maximum = "#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e #U18446744073709551614; f := #proof_diagonal_family_v1 u;\n"
	verify(translate(maximum + "#root main f;", "maximum-family"), True)
	verify(translate(maximum + "main := #proof_family_value_v1 f; #root main main;", "former-maximum-promotion"), True)
	# A classifier at the old word ceiling now has its own formation proof.
	# Large indices still have exact successors, not self-types or wraparound.
	for number, digits in enumerate(["9", "18446744073709551614", "18446744073709551615", "18446744073709551616", "9" * 4096]):
		# Construct the expected successor independently of the C implementation.
		if digits == "9" * len(digits):
			next_digits = "1" + "0" * len(digits)
		else:
			next_digits = str(int(digits) + 1)
		prefix = f"#artifact v1; e := #proof_context_empty_v1; u := #proof_universe_v1 e #U{digits}; "
		claim = f"#proof_claim_v1 u #value_type_judgement_v1 #context_empty_v1 #U{digits} #U{next_digits}"
		verify(translate(prefix + f"#root main ({claim});", f"large-universe-{number}"), True)
		verify(translate(prefix + f"#root main (#proof_universe_v1 e #U{next_digits});", f"large-classifier-{number}"), True)
		verify(translate(prefix + f"#root main ({claim.replace('#U' + next_digits, '#U' + digits)});", f"large-self-type-{number}"), False)
		# Formation, dependent context extension and CF/Pi bounds share the index.
		verify(translate(prefix + f"""#binder x;
g := #proof_context_extend_v1 e u x;
v := #proof_variable_v1 g x;
c := #proof_f_v1 (#proof_weaken_v1 u g) #TOTAL #empty_effects;
p := #proof_pi_v1 u c x;
#root main (#proof_claim_v1 p #computation_type_judgement_v1 #context_empty_v1
 (#pi #U{digits} (\\x => (#F #TOTAL #empty_effects #U{digits}))) #U{next_digits});
""", f"large-pi-bound-{number}"), True)
	mixed = """#artifact v1; #binder x;
e := #proof_context_empty_v1;
a := #proof_universe_v1 e #U9;
g := #proof_context_extend_v1 e a x;
b := #proof_universe_v1 g #U99;
p := #proof_pi_v1 a (#proof_f_v1 b #TOTAL #empty_effects) x;
"""
	claim = "#proof_claim_v1 p #computation_type_judgement_v1 #context_empty_v1 (#pi #U9 (\\x => (#F #TOTAL #empty_effects #U99))) "
	verify(translate(mixed + "#root main (" + claim + "#U100);", "mixed-pi-bound"), True)
	verify(translate(mixed + "#root main (" + claim + "#U10);", "wrong-mixed-pi-bound"), False)
	raw = work / "raw.p"
	raw.write_text(base + "main := u0;\n")
	verify(raw, False, message=b"must be an .a artifact")

print("certificate-cli: fresh-process checking, false/forged conclusions, required siblings, dependent identity and inert input passed")
