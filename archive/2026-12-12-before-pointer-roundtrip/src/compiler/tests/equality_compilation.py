#!/usr/bin/env python3
"""Check abstract Equality dependencies inside saved compiler work."""

import pathlib
import re
import subprocess
import sys
import tempfile

from artifact import graph, statements
from artifact import artifact_bytes

compiler, solver, checker, reader = [pathlib.Path(a).resolve() for a in sys.argv[1:]]
library = ("id:=\\A:#U2=>A;"
	"ap:=\\A:#U2=>\\B:#U2=>\\p:A==B=>#EXTRACT ((#Act id) A B p);"
	"ap2:=\\A:#U2=>\\B:#U2=>\\p:A==B=>\\q:A==B=>ap A B (ap A B p);")
bind = "\\A:#U2=>\\B:#U2=>\\p:A==B=>\\q:A==B=>"
signature = "(A:#U2)->(B:#U2)->(p:A==B)->(q:A==B)->A->B"
program = library + ("main:=" + bind + "\\x:A=>#trr (ap2 A B p q) x;main::" + signature + ";"
	"expected:=" + bind + "\\x:A=>#trr p x;wrong:=" + bind + "\\x:A=>#trr q x;")

with tempfile.TemporaryDirectory(prefix="ir-equality-compilation-") as directory:
	work = pathlib.Path(directory)

	def run(args, code=0):
		r = subprocess.run(list(map(str, args)), capture_output=True, timeout=120)
		assert r.returncode == code, (args, r.returncode, r.stdout, r.stderr)
		return r

	def compile_text(name, text, providers=()):
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(text); args = [compiler]
		for provider in providers:
			args += ["--imports", provider]
		run([*args, source, native]); source.unlink(); run([checker, native, "main"])
		assert not any(marker in artifact_bytes(native) for marker in [b"#elaboration_", b"#elaborate_", b"#proof_compile_"])
		return native

	def certificate(path, label):
		_, _, roots, spine, _ = graph(path)
		return spine(roots[label])[1][0]

	def compare_images(native, wrong=False):
		text, _, roots, spine, _ = graph(native)
		labels = ["main", "expected", *(["wrong"] if wrong else [])]
		for label in labels:
			proof = spine(roots[label])[1][0]
			text += f"#root {label}_nf (#proof_reduce_v1 {proof});\n"
		current = work / "images.a"; current.write_text(text)
		for label in labels:
			next_ = work / (label + "-image.a")
			run([solver, current, label + "_nf", next_, 1000000, 1000000]); current = next_
		text, _, roots, spine, _ = graph(current); actual = spine(roots["main_nf"])[1][0]
		for label in labels[1:]:
			sequent = spine(spine(roots[label + "_nf"])[1][1])[1]
			claim = work / (label + "-claim.a")
			claim.write_text(text + f"#root same_image (#proof_claim_v1 {actual} {' '.join(sequent)});\n")
			run([checker, claim, "same_image"], 1 if label == "wrong" else 0)

	def reachable(definitions, start):
		seen, todo = set(), [start]
		while todo:
			x = todo.pop()
			if x in seen:
				continue
			seen.add(x)
			todo.extend(t for t in re.findall(r"\b\w+\b", definitions.get(x, "")) if t in definitions)
		return seen

	native = compile_text("abstract", program); compare_images(native, True)
	_, definitions, roots, spine, _ = graph(native)
	# Both reusable proof producers are dependencies of the consumer's actual
	# certificate, even though the source reader expanded their named syntax.
	main = spine(roots["main"])[1][0]; ap = spine(roots["ap"])[1][0]; ap2 = spine(roots["ap2"])[1][0]
	assert ap in reachable(definitions, main) and ap2 in reachable(definitions, main)
	assert any(kind == "::" for kind, _, _ in statements(native))
	for field in ["trr", "trl", "liftr", "liftl"]:
		domain = "B" if field in ["trl", "liftl"] else "A"
		prefix = bind + f"\\x:{domain}=>"
		case = library + f"main:={prefix}#{field} (ap2 A B p q) x;expected:={prefix}#{field} p x;"
		compare_images(compile_text(field, case))
	compile_text("forced", "main:=\\A:#U2=>\\B:#U2=>\\q:#U (#F #TOTAL #empty_effects (A==B))=>\\x:A=>#trr (#FORCE q) x;")
	compile_text("curried-family", library + "main:=" + bind + "\\x:A=>(ap A B p) x (#trr (ap A B p) x);")
	compile_text("nonidentity-action", "wrap:=\\A:#U2=>#U (#F #TOTAL #empty_effects A);"
		"ap:=\\A:#U2=>\\B:#U2=>\\p:A==B=>#EXTRACT ((#Act wrap) A B p);"
		"main:=" + bind + "\\x:#U (#F #TOTAL #empty_effects A)=>#trr (ap A B p) x;"
		"main::(A:#U2)->(B:#U2)->(p:A==B)->(q:A==B)->#U (#F #TOTAL #empty_effects A)->#U (#F #TOTAL #empty_effects B);")

	bad_programs = [
		"main:=" + bind + "\\x:A=>x;main::" + signature + ";",
		"id:=\\A:#U2=>A;ap:=\\A:#U2=>\\B:#U2=>\\p:A==B=>#Act A;"
		"main:=" + bind + "\\x:A=>#trr (ap A B p) x;main::" + signature + ";",
		"main:=\\A:#U2=>\\B:#U2=>\\q:#U (#F #UNSPECIFIED #empty_effects (A==B))=>\\x:A=>#trr (#FORCE q) x;",
		library + "main:=" + bind + "\\x:B=>#trr (ap A B p) x;",
		library + "main:=" + bind + "\\x:A=>#trr (ap A A p) x;",
		"main:=#trr (\\A:#U1=>\\B:#U1=>@) @;",
	]
	for number, text in enumerate(bad_programs):
		source, target = work / "bad.p", work / "bad.a"
		source.write_text(text); target.write_bytes(b"previous output\n")
		run([compiler, source, target], 1); assert target.read_bytes() == b"previous output\n", number

	def advance(source, target, fuel, validation=1000000, providers=(), code=0):
		args = [compiler, "--fuel", validation, fuel]
		for provider in providers:
			args += ["--imports", provider]
		r = run([*args, source, target], code)
		if code:
			return None
		match = re.search(rb"(compiled|pending|validating): validation=(\d+) work=(\d+); artifact saved\n$", r.stdout)
		assert match, r.stdout
		return match[1].decode(), int(match[3])

	def prefix(path):
		text, definitions, roots, spine, _ = graph(path); rows = []
		for ref in definitions:
			head, fields = spine(ref)
			if head == "#compiled_statement_v1" and len(fields) == 4:
				rows.append((ref, fields))
		return text, definitions, roots, spine, rows

	source, whole, pending, resumed = [work / name for name in ["work.p", "whole.a", "pending.a", "resumed.a"]]
	source.write_text(program); state, total = advance(source, whole, 1000000); assert state == "compiled"
	# Find the first public contraction after the two Equality producers have
	# been admitted and before the transport consumer starts. This inspects
	# descriptive work data; native checking remains the authority for the fact.
	low, high = 0, total - 1
	while low < high:
		cut = (low + high) // 2; assert advance(source, pending, cut) == ("pending", cut)
		if len(prefix(pending)[4]) >= 3:
			high = cut
		else:
			low = cut + 1
	boundary = low; assert advance(source, pending, boundary) == ("pending", boundary)
	text, _, roots, spine, rows = prefix(pending); assert len(rows) == 3
	selected = [row for row in rows if spine(row[1][1])[0] == "#compile_label_v1_ap2"]
	assert len(selected) == 1
	alias, fields = selected[0]
	run([checker, pending, "compilation"], 1)
	# Replay a prefix certificate independently without claiming the unfinished
	# compilation workspace is complete or discarding its retained obligations.
	fact = work / "prefix-fact.a"
	text_without_root = re.sub(r"^#root .*;\n", "", text, flags=re.M)
	fact.write_text(text_without_root + f"#root main {fields[2]};\n"); run([checker, fact, "main"])
	corrupted = work / "forged-prefix.a"
	old = re.escape(alias) + r" := ([^\n]+);"
	changed = re.sub(old, lambda m: alias + " := " + m[1].rsplit(" ", 1)[0] + " #U0;", text, count=1)
	assert changed != text; corrupted.write_text(changed); resumed.write_bytes(b"previous output\n")
	advance(corrupted, resumed, total, code=1); assert resumed.read_bytes() == b"previous output\n"
	for cut in sorted({0, 17, boundary, boundary + 1, total // 2, total - 1}):
		assert advance(source, pending, cut) == ("pending", cut)
		run([reader, pending, resumed]); assert pending.read_bytes() == resumed.read_bytes()
		assert advance(pending, resumed, 0, 0) == ("validating", 0) and pending.read_bytes() == resumed.read_bytes()
		assert advance(pending, resumed, total - cut) == ("compiled", total - cut) and resumed.read_bytes() == whole.read_bytes()
	assert advance(source, pending, boundary)[0] == "pending"; source.unlink()
	assert advance(pending, resumed, total - boundary)[0] == "compiled" and resumed.read_bytes() == whole.read_bytes()
	compare_images(resumed, True)
	provider = compile_text("library", library + "main:=ap2;")
	source.write_text("#import ap2;main:=" + bind + "\\x:A=>#trr (ap2 A B p q) x;main::" + signature + ";")
	state, total = advance(source, whole, 1000000, providers=[provider]); assert state == "compiled"
	assert advance(source, pending, total // 2, providers=[provider])[0] == "pending"; source.unlink(); provider.unlink()
	assert advance(pending, resumed, total - total // 2)[0] == "compiled" and resumed.read_bytes() == whole.read_bytes()
	run([checker, resumed, "main"])
	print("equality-compilation: abstract first-order Act facts feed all transport/lift fields, exact selected witnesses and proof dependencies, admitted compiler prefixes, no reflection/partial promotion, rejected forged progress and exact source-free replay passed")
