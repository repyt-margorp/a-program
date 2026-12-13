#!/usr/bin/env python3
"""Check native dependent index-kind evidence across inert I/O and imports."""

import pathlib
import subprocess
import sys
import tempfile

compiler, checker, reader, solver = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
fixture = """#artifact v1;
#binder A; #binder x;
#object seal #declaration_v1 v1;
e := #proof_context_empty_v1;
u0 := #proof_universe_v1 e #U0;
u1 := #proof_universe_v1 e #U1;
gA := #proof_context_extend_v1 e u1 A;
at := #proof_value_type_v1 (#proof_variable_v1 gA A);
gAx := #proof_context_extend_v1 gA at x;
tail := #proof_data_signature_v1 (#proof_universe_v1 gAx #U0);
sx := #proof_data_signature_push_v1 at tail x;
sig := #proof_data_signature_push_v1 u1 sx A;
#root K (#proof_data_signature_kind_v1 sig);
"""

with tempfile.TemporaryDirectory(prefix="ir-index-signature-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=60)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	raw, inert, provider, consumer, native = [work / n for n in ["raw.a", "inert.a", "provider.a", "consumer.p", "consumer.a"]]
	raw.write_text(fixture); run([reader, raw, inert]); raw.unlink()
	run([checker, inert, "K"])
	run([solver, inert, "K", provider, 100000, 100000]); inert.unlink()
	consumer.write_text("#import K; main := \\f:K => f; main :: K -> K;")
	run([compiler, "--imports", provider, consumer, native]); provider.unlink(); consumer.unlink()
	run([checker, native, "main"])
	before = native.read_bytes(); run([reader, native, inert]); assert inert.read_bytes() == before
	run([checker, inert, "main"])
	for name, suffix in [
		("untyped-signature", "#root wrong (#proof_data_signature_kind_v1 (#data_indices_push_v1 @ #U1 (\\x => #data_indices_empty_v1)));"),
		("ignored-indices", "#root wrong (#proof_data_type_v1 (#proof_data_schemas_empty_v1 sig) seal);"),
		("wrong-context", "#root wrong (#proof_data_signature_push_v1 u1 (#proof_data_signature_v1 u0) A);"),
	]:
		raw.write_text(fixture + suffix + "\n"); run([reader, raw, inert]); run([checker, inert, "wrong"], 1)
	print("datatype-signature-cli: native dependent kinds, inert I/O, source-free imports and rejected untyped/context/erased-index claims passed")
