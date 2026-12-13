#!/usr/bin/env python3
"""Check graph origins through public source, native imports and exact replay."""

import pathlib
import re
import struct
import subprocess
import sys
import tempfile

from artifact import artifact_bytes


compiler, checker, reader = [pathlib.Path(arg).resolve() for arg in sys.argv[1:]]


def run(command, valid=True):
	result = subprocess.run(list(map(str, command)), capture_output=True, timeout=120)
	assert (result.returncode == 0) == valid, (command, result.returncode, result.stdout, result.stderr)
	return result


def legacy_source_view(data):
	"""Encode the documented schema-2 absence of token origin references."""
	assert data[:8] == b"APGART\x01\x00"
	sections = []
	count = struct.unpack_from("<Q", data, 8)[0]
	position = 16
	for _ in range(count):
		tag = data[position:position + 4]
		length = struct.unpack_from("<Q", data, position + 4)[0]
		payload = data[position + 12:position + 12 + length]
		position += 12 + length
		if tag == b"META":
			assert struct.unpack_from("<QQ", payload) == (1, 3)
			payload = payload[:8] + struct.pack("<Q", 2) + payload[16:]
		if tag == b"SRCE":
			cursor = 0
			output = bytearray()

			def number():
				nonlocal cursor
				value = struct.unpack_from("<Q", payload, cursor)[0]
				output.extend(payload[cursor:cursor + 8])
				cursor += 8
				return value

			for _ in range(number()):
				if not number():
					continue
				number(); number()
				for _ in range(number()):
					number()
					size = number()
					output.extend(payload[cursor:cursor + size]); cursor += size
					for _ in range(5):
						number()
					cursor += 8
				for _ in range(number()):
					for _ in range(7):
						number()
			assert cursor == len(payload)
			payload = bytes(output)
		sections.append(tag + struct.pack("<Q", len(payload)) + payload)
	assert position == len(data)
	return data[:16] + b"".join(sections)


with tempfile.TemporaryDirectory(prefix="a-program-function-graph-") as directory:
	work = pathlib.Path(directory)
	base = "Bool:=@{false:*;true:*;};f:=\\x:Bool=>x;alias:=f;G:=@f;H:=@alias;"
	programs = {
		"alias": base + "w:=\\x:Bool=>G.case0 x;w::(x:Bool)->H x x;",
		"grouped": base.replace("G:=@f", "G:=(@) f") + "w:=\\x:Bool=>G.case0 x;w::(y:Bool)->(@alias) y y;",
		"opaque": "Bool:=@{false:*;true:*;};w:=\\f:Bool->Bool=>\\x:Bool=>(@f).call x;"
			"w::(g:Bool->Bool)->(y:Bool)->(@g) y (#EXTRACT(g y));",
		"dependent": "w:=\\A:@=>\\f:A->A=>\\x:A=>(@f).call x;"
			"w::(A:@)->(g:A->A)->(y:A)->(@g) y (#EXTRACT(g y));",
		"two-arguments": "Bool:=@{false:*;true:*;};f:=\\x:Bool=>\\y:Bool=>x;G:=@f;"
			"w:=\\x:Bool=>\\y:Bool=>G.case0 x y;w::(x:Bool)->(y:Bool)->G x y x;",
		"polymorphic": "f:=\\A:@=>\\x:A=>x;G:=@f;"
			"w:=\\B:@=>\\y:B=>G.case0 B y;w::(A:@)->(x:A)->G A x x;",
		"dependent-capture": "w:=\\A:@=>\\f:A->A->A=>\\x:A=>\\y:A=>(@f).call x y;"
			"w::(A:@)->(g:A->A->A)->(x:A)->(y:A)->(@g) x y (#EXTRACT(g x y));",
		"four-arguments": "f:=\\A:@=>\\x:A=>\\B:@=>\\y:B=>x;G:=@f;"
			"w:=\\A:@=>\\x:A=>\\B:@=>\\y:B=>G.case0 A x B y;"
			"w::(A:@)->(x:A)->(B:@)->(y:B)->G A x B y x;",
		"opaque-polymorphic": "w:=\\f:((A:@)->A->A)=>\\B:@=>\\x:B=>(@f).call B x;"
			"w::(g:((A:@)->A->A))->(B:@)->(x:B)->(@g) B x (#EXTRACT(g B x));",
		"returned-callable": "Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>g;G:=@f;"
			"w:=\\g:Bool->Bool=>G.case0 g;w::(g:Bool->Bool)->G g g;",
		"boolean-case": "Bool:=@{false:*;true:*;};f:=\\x:Bool=>x @(s=>Bool) @false=>Bool.true @true=>Bool.false;G:=@f;"
			"w:=\\x:Bool=>x @(s=>G s (#EXTRACT(f s))) @false=>G.case0 @true=>G.case1;"
			"w::(x:Bool)->G x (#EXTRACT(f x));",
		"case-field": "Bool:=@{false:*;true:*;};Box:=@{box:(v:Bool)->*;};"
			"f:=\\x:Box=>x @(s=>Bool) @box v=>v;G:=@f;"
			"w:=\\x:Box=>x @(s=>G s (#EXTRACT(f s))) @box v=>G.case0 v;"
			"w::(x:Box)->G x (#EXTRACT(f x));",
		"case-trailing-argument": "Bool:=@{false:*;true:*;};"
			"f:=\\x:Bool=>x @(s=>Bool->Bool) @false=>(\\y:Bool=>y) @true=>(\\y:Bool=>Bool.false);G:=@f;"
			"w:=\\x:Bool=>x @(s=>(y:Bool)->G s y (#EXTRACT(f s y))) "
			"@false=>(\\y:Bool=>G.case0 y) @true=>(\\y:Bool=>G.case1 y);"
			"w::(x:Bool)->(y:Bool)->G x y (#EXTRACT(f x y));",
		"case-after-all-arguments": "Bool:=@{false:*;true:*;};"
			"f:=\\x:Bool=>\\y:Bool=>x @(s=>Bool) @false=>y @true=>Bool.false;G:=@f;"
			"w:=\\x:Bool=>x @(s=>(y:Bool)->G s y (#EXTRACT(f s y))) "
			"@false=>(\\y:Bool=>G.case0 y) @true=>(\\y:Bool=>G.case1 y);"
			"w::(x:Bool)->(y:Bool)->G x y (#EXTRACT(f x y));",
		"case-generic-field": "Option:=\\A:@=>@{none:*;some:(v:A)->*;};"
			"f:=\\A:@=>\\d:A=>\\x:Option A=>x @(s=>A) @none=>d @some v=>v;G:=@f;"
			"w:=\\A:@=>\\d:A=>\\x:Option A=>x @(s=>G A d s (#EXTRACT(f A d s))) "
			"@none=>G.case0 A d @some v=>G.case1 A d v;"
			"w::(A:@)->(d:A)->(x:Option A)->G A d x (#EXTRACT(f A d x));",
		"nested-case-soundness": "Bool:=@{false:*;true:*;};"
			"f:=\\x:Bool=>\\y:Bool=>x @(s=>Bool) "
			"@false=>(y @(s=>Bool) @false=>Bool.true @true=>Bool.false) "
			"@true=>(y @(s=>Bool) @false=>Bool.false @true=>Bool.true);G:=@f;"
			"w:=\\x:Bool=>\\y:Bool=>\\z:Bool=>\\g:G x y z=>g "
			"@(i j output self=>(#EXTRACT(f i j))==output) "
			"@case0=>#Act Bool.true @case1=>#Act Bool.false @case2=>#Act Bool.false @case3=>#Act Bool.true;"
			"w::(x:Bool)->(y:Bool)->(z:Bool)->G x y z->(#EXTRACT(f x y))==z;",
		"reverse-branch-order": "Bool:=@{false:*;true:*;};"
			"f:=\\x:Bool=>\\y:Bool=>y @(s=>Bool) "
			"@false=>(x @(s=>Bool) @false=>Bool.true @true=>Bool.false) "
			"@true=>(x @(s=>Bool) @false=>Bool.true @true=>Bool.true);G:=@f;"
			"w:=G.case1;w::G Bool.true Bool.false Bool.false;",
		"dependent-trailing-domain": "Bool:=@{false:*;true:*;};Unit:=@{unit:*;};"
			"Family:=\\b:Bool=>b @(s=>@) @false=>Bool @true=>Unit;"
			"f:=\\b:Bool=>b @(s=>(x:Family s)->Family s) @false=>(\\x:Bool=>x) @true=>(\\x:Unit=>x);G:=@f;"
			"w:=\\b:Bool=>b @(s=>(x:Family s)->G s x x) "
			"@false=>(\\x:Bool=>G.case0 x) @true=>(\\x:Unit=>G.case1 x);"
			"w::(b:Bool)->(x:Family b)->G b x x;",
		"indexed-case": "Bool:=@{false:*;true:*;};Tag:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"f:=\\b:Bool=>\\x:Tag b=>x @(k self=>Bool) @off=>Bool.false @on=>Bool.true;G:=@f;"
			"w:=\\b:Bool=>\\x:Tag b=>x @(k self=>G k self (#EXTRACT(f k self))) @off=>G.case0 @on=>G.case1;"
			"w::(b:Bool)->(x:Tag b)->G b x (#EXTRACT(f b x));",
		"indexed-dependent-result": "Point:=@\\A:@=>@\\x:A=>{point:(B:@)->(y:B)->* B y;};"
			"f:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>B) @point B y=>y;G:=@f;"
			"w:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>G B y self (#EXTRACT(f B y self))) "
			"@point B y=>G.case0 B y;w::(A:@)->(x:A)->(p:Point A x)->G A x p (#EXTRACT(f A x p));",
		"indexed-interleaved-argument": "Bool:=@{false:*;true:*;};Tag:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"f:=\\b:Bool=>\\z:Bool=>\\x:Tag b=>x @(k self=>Bool) @off=>z @on=>Bool.true;G:=@f;"
			"w:=\\b:Bool=>\\z:Bool=>\\x:Tag b=>(x @(k self=>(z:Bool)->G k z self (#EXTRACT(f k z self))) "
			"@off=>(\\z:Bool=>G.case0 z) @on=>(\\z:Bool=>G.case1 z)) z;"
			"w::(b:Bool)->(z:Bool)->(x:Tag b)->G b z x (#EXTRACT(f b z x));",
		"indexed-captured-family": "Bool:=@{false:*;true:*;};Tag:=\\A:@=>@\\b:Bool=>{off:A->* Bool.false;on:A->* Bool.true;};"
			"f:=\\A:@=>\\b:Bool=>\\x:Tag A b=>x @(k self=>A) @off v=>v @on v=>v;G:=@f;"
			"w:=\\A:@=>\\b:Bool=>\\x:Tag A b=>x @(k self=>G A k self (#EXTRACT(f A k self))) "
			"@off v=>G.case0 A v @on v=>G.case1 A v;"
			"w::(A:@)->(b:Bool)->(x:Tag A b)->G A b x (#EXTRACT(f A b x));",
		"indexed-reversed-parameters": "Bool:=@{false:*;true:*;};"
			"D:=@\\b:Bool=>@\\c:Bool=>{point:(b:Bool)->(c:Bool)->* b c;};"
			"f:=\\c:Bool=>\\b:Bool=>\\x:D b c=>x @(i j self=>Bool) @point i j=>i;G:=@f;"
			"w:=\\c:Bool=>\\b:Bool=>\\x:D b c=>x @(i j self=>G j i self (#EXTRACT(f j i self))) "
			"@point i j=>G.case0 i j;w::(c:Bool)->(b:Bool)->(x:D b c)->G c b x (#EXTRACT(f c b x));",
		"indexed-dependent-tail": "Point:=@\\A:@=>@\\x:A=>{point:(B:@)->(y:B)->* B y;};"
			"f:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>B->B) @point B y=>(\\z:B=>z);G:=@f;"
			"w:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>(z:B)->G B y self z z) "
			"@point B y=>(\\z:B=>G.case0 B y z);w::(A:@)->(x:A)->(p:Point A x)->(z:A)->G A x p z z;",
		"indexed-nested-case": "Bool:=@{false:*;true:*;};Tag:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"f:=\\b:Bool=>\\x:Tag b=>\\z:Bool=>x @(k self=>Bool) "
			"@off=>(z @(s=>Bool) @false=>Bool.true @true=>Bool.false) @on=>Bool.true;G:=@f;"
			"w:=G.case1;w::G Bool.false Tag.off Bool.true Bool.false;",
		"named-helper": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;f:=\\x:Bool=>helper x;G:=@f;"
			"w:=\\x:Bool=>G.case0 x x ((@helper).case0 x);w::(x:Bool)->G x (#EXTRACT(f x));",
		"named-helper-alias": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;alias:=helper;f:=\\x:Bool=>alias x;G:=@f;"
			"w:=\\x:Bool=>G.case0 x x ((@helper).case0 x);w::(x:Bool)->G x (#EXTRACT(f x));",
		"named-helper-soundness": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;f:=\\x:Bool=>helper x;G:=@f;"
			"helper_sound:=\\x:Bool=>\\r:Bool=>\\p:(@helper) x r=>p @(i j self=>i==j) @case0 i=>#Act i;"
			"w:=\\x:Bool=>\\r:Bool=>\\p:G x r=>p @(i j self=>(#EXTRACT(f i))==j) @case0 i j t=>helper_sound i j t;"
			"w::(x:Bool)->(r:Bool)->G x r->(#EXTRACT(f x))==r;",
		"named-helper-polymorphic": "helper:=\\A:@=>\\x:A=>x;f:=\\A:@=>\\x:A=>helper A x;G:=@f;"
			"w:=\\A:@=>\\x:A=>G.case0 A x x ((@helper).case0 A x);w::(A:@)->(x:A)->G A x (#EXTRACT(f A x));",
		"named-helper-chain": "Bool:=@{false:*;true:*;};first:=\\x:Bool=>x;helper:=\\x:Bool=>first x;f:=\\x:Bool=>helper x;G:=@f;"
			"w:=\\x:Bool=>G.case0 x x ((@helper).case0 x x ((@first).case0 x));w::(x:Bool)->G x (#EXTRACT(f x));",
		"named-helper-branch": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;"
			"f:=\\x:Bool=>x @(s=>Bool) @false=>helper Bool.true @true=>Bool.false;G:=@f;"
			"w:=\\x:Bool=>x @(s=>G s (#EXTRACT(f s))) @false=>G.case0 Bool.true ((@helper).case0 Bool.true) @true=>G.case1;"
			"w::(x:Bool)->G x (#EXTRACT(f x));",
		"opaque-direct-call": "Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>\\x:Bool=>g x;G:=@f;"
			"w:=\\g:Bool->Bool=>\\x:Bool=>G.case0 g x (#EXTRACT(g x)) ((@g).call x);"
			"w::(g:Bool->Bool)->(x:Bool)->G g x (#EXTRACT(f g x));",
		"opaque-call-soundness": "Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>\\x:Bool=>g x;G:=@f;"
			"callee_sound:=\\g:Bool->Bool=>\\x:Bool=>\\r:Bool=>\\t:(@g) x r=>"
			"t @(i output self=>(#EXTRACT(g i))==output) @call i=>#Act (#EXTRACT(g i));"
			"w:=\\g:Bool->Bool=>\\x:Bool=>\\r:Bool=>\\p:G g x r=>"
			"p @(h i j self=>(#EXTRACT(f h i))==j) @case0 h i j t=>callee_sound h i j t;"
			"w::(g:Bool->Bool)->(x:Bool)->(r:Bool)->G g x r->(#EXTRACT(f g x))==r;",
		"opaque-polymorphic-call": "f:=\\A:@=>\\g:A->A=>\\x:A=>g x;G:=@f;"
			"w:=\\A:@=>\\g:A->A=>\\x:A=>G.case0 A g x (#EXTRACT(g x)) ((@g).call x);"
			"w::(A:@)->(g:A->A)->(x:A)->G A g x (#EXTRACT(f A g x));",
		"opaque-multiargument-call": "f:=\\A:@=>\\g:A->A->A=>\\x:A=>\\y:A=>g x y;G:=@f;"
			"w:=\\A:@=>\\g:A->A->A=>\\x:A=>\\y:A=>G.case0 A g x y (#EXTRACT(g x y)) ((@g).call x y);"
			"w::(A:@)->(g:A->A->A)->(x:A)->(y:A)->G A g x y (#EXTRACT(f A g x y));",
		"opaque-branch-call": "Bool:=@{false:*;true:*;};"
			"f:=\\g:Bool->Bool=>\\b:Bool=>b @(s=>Bool) @false=>g Bool.false @true=>Bool.true;G:=@f;"
			"w:=\\g:Bool->Bool=>\\b:Bool=>b @(s=>G g s (#EXTRACT(f g s))) "
			"@false=>G.case0 g (#EXTRACT(g Bool.false)) ((@g).call Bool.false) @true=>G.case1 g;"
			"w::(g:Bool->Bool)->(b:Bool)->G g b (#EXTRACT(f g b));",
		"opaque-constructor-call": "Bool:=@{false:*;true:*;};Box:=@{box:(v:Bool)->*;};"
			"f:=\\g:Box->Bool=>\\x:Bool=>g (Box.box x);G:=@f;"
			"w:=\\g:Box->Bool=>\\x:Bool=>G.case0 g x (#EXTRACT(g (Box.box x))) ((@g).call (Box.box x));"
			"w::(g:Box->Bool)->(x:Bool)->G g x (#EXTRACT(f g x));",
	}
	programs["constructor-argument-helper"] = "Bool:=@{false:*;true:*;};Box:=@{box:(v:Bool)->*;};helper:=\\x:Bool=>x;" \
		"f:=\\g:Box->Bool=>\\x:Bool=>g (Box.box (helper x));G:=@f;" \
		"w:=\\g:Box->Bool=>\\x:Bool=>G.case0 g x x ((@helper).case0 x) (#EXTRACT(g (Box.box x))) ((@g).call (Box.box x));" \
		"w::(g:Box->Bool)->(x:Bool)->G g x (#EXTRACT(f g x));"
	programs.update({
		'named-nested-calls': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_named_nested_calls.p').read_text(),
		'named-duplicate-calls': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_named_duplicate_calls.p').read_text(),
		'opaque-nested-calls': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_opaque_nested_calls.p').read_text(),
		'nested-call-soundness': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_nested_call_soundness.p').read_text(),
	})
	programs.update({
		'sequential-calls': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_sequential_calls.p').read_text(),
		'opaque-sequential-calls': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_opaque_sequential_calls.p').read_text(),
		'returned-function-call': (pathlib.Path(__file__).with_name("fixtures") / 'function_graph_returned_function_call.p').read_text(),
	})
	programs["ordered-distinct-callees"] = "Bool:=@{false:*;true:*;};Pair:=@{pair:Bool->Bool->*;};first:=\\x:Bool=>x;second:=\\x:Bool=>x;" \
		"f:=\\x:Bool=>Pair.pair (first x) (second x);G:=@f;w:=\\x:Bool=>G.case0 x x ((@first).case0 x) x ((@second).case0 x);" \
		"w::(x:Bool)->G x (#EXTRACT(f x));"
	programs["unused-sequenced-call"] = "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;f:=\\x:Bool=>{unused:=helper x;helper x;};G:=@f;" \
		"w:=\\x:Bool=>G.case0 x x ((@helper).case0 x) x ((@helper).case0 x);w::(x:Bool)->G x (#EXTRACT(f x));"
	programs.update({
		name.replace("_", "-"): (pathlib.Path(__file__).with_name("fixtures") / ("function_graph_" + name + ".p")).read_text()
		for name in ["call_result_case", "opaque_result_case", "call_result_branch_call", "call_result_case_soundness", "call_result_field_case", "call_result_nested_cases", "call_result_indexed_case"]
	})
	programs.update({
		name: (pathlib.Path(__file__).with_name("fixtures") / ("function_graph_" + name.replace("-", "_") + ".p")).read_text()
		for name in ["partial-identity", "partial-caller", "partial-canonical", "partial-alias", "generic-prefix-method",
			"partial-value", "partial-multiple", "partial-chain", "partial-local", "partial-opaque", "namespace-nonuniform", "constant-namespace", "computed-namespace"]
	})
	programs.update({
		"context-" + name.replace("_", "-"): (pathlib.Path(__file__).with_name("fixtures") / ("function_graph_context_" + name + ".p")).read_text()
		for name in ["argument", "field", "call_prefix", "arguments", "bind", "fields", "indexed", "opaque", "nested_fields", "callee", "soundness"]
	})
	for name, program in programs.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(program)
		run([compiler, source, native]); source.unlink()
		run([checker, native, "w"])
		canonical = None
		for cycle in range(3):
			recovered = work / f"{name}-{cycle}.p"
			run([reader, "--source", native, recovered])
			text = recovered.read_bytes()
			assert all(token not in text for token in [b"#binder", b"#object", b"source_graph", b"elaboration_graph_", b"opaque_function_graph_origin", b":::"])
			assert b"@" in text and b"::" in text
			if canonical is not None:
				assert text == canonical
			canonical = text
			run([compiler, recovered, native]); recovered.unlink()
			run([checker, native, "w"])

	negative = {
		"independent": base + "other:=\\x:Bool=>x;w:=\\x:Bool=>G.case0 x;w::(x:Bool)->(@other) x x;",
		"wrong-output": base + "w:=G.case0 Bool.false;w::G Bool.false Bool.true;",
		"foreign-parameter": "Bool:=@{false:*;true:*;};w:=\\f:Bool->Bool=>\\g:Bool->Bool=>\\x:Bool=>(@f).call x;"
			"w::(f:Bool->Bool)->(g:Bool->Bool)->(x:Bool)->(@g) x (#EXTRACT(g x));",
		"named-helper-foreign-origin": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;other:=\\x:Bool=>x;f:=\\x:Bool=>helper x;G:=@f;"
			"w:=\\x:Bool=>G.case0 x x ((@other).case0 x);",
		"named-helper-wrong-result": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;f:=\\x:Bool=>helper x;G:=@f;"
			"w:=G.case0 Bool.false Bool.true ((@helper).case0 Bool.false);",
		"nested-missing-pair": "Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;f:=\\x:Bool=>helper (helper x);G:=@f;"
			"w:=\\x:Bool=>G.case0 x x ((@helper).case0 x);w::(x:Bool)->G x x;",
		"ordered-swapped-origins": "Bool:=@{false:*;true:*;};Pair:=@{pair:Bool->Bool->*;};first:=\\x:Bool=>x;second:=\\x:Bool=>x;"
			"f:=\\x:Bool=>Pair.pair (first x) (second x);G:=@f;w:=\\x:Bool=>G.case0 x x ((@second).case0 x) x ((@first).case0 x);",
		"wrong-case-output": "Bool:=@{false:*;true:*;};f:=\\x:Bool=>x @(s=>Bool) @false=>Bool.true @true=>Bool.false;G:=@f;"
			"w:=G.case0;w::G Bool.false Bool.false;",
		"swapped-case": "Bool:=@{false:*;true:*;};f:=\\x:Bool=>x @(s=>Bool) @false=>Bool.true @true=>Bool.false;G:=@f;"
			"w:=G.case1;w::G Bool.false Bool.true;",
		"multi-wrong-output": "Bool:=@{false:*;true:*;};f:=\\x:Bool=>\\y:Bool=>x;G:=@f;"
			"w:=G.case0 Bool.false Bool.true;w::G Bool.false Bool.true Bool.true;",
		"multi-independent": "Bool:=@{false:*;true:*;};f:=\\x:Bool=>\\y:Bool=>x;g:=\\x:Bool=>\\y:Bool=>x;"
			"w:=(@f).case0 Bool.false Bool.true;w::(@g) Bool.false Bool.true Bool.false;",
		"multi-foreign-parameter": "Bool:=@{false:*;true:*;};w:=\\f:Bool->Bool->Bool=>\\g:Bool->Bool->Bool=>"
			"\\x:Bool=>\\y:Bool=>(@f).call x y;w::(f:Bool->Bool->Bool)->(g:Bool->Bool->Bool)->"
			"(x:Bool)->(y:Bool)->(@g) x y (#EXTRACT(g x y));",
		"dependent-wrong-type": "T:=@{zero:*;};S:=@{zero:*;};f:=\\A:@=>\\x:A=>x;G:=@f;"
			"w:=G.case0 T S.zero;",
		"returned-callable-not-flattened": "Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>g;G:=@f;"
			"w:=\\g:Bool->Bool=>G.case0 g Bool.false;",
		"indexed-wrong-result": "Bool:=@{false:*;true:*;};Tag:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"f:=\\b:Bool=>\\x:Tag b=>x @(k self=>Bool) @off=>Bool.false @on=>Bool.true;G:=@f;"
			"w:=G.case0;w::G Bool.true Tag.on Bool.false;",
		"indexed-foreign-family": "Bool:=@{false:*;true:*;};Tag:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"Other:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"f:=\\b:Bool=>\\x:Tag b=>x @(k self=>Bool) @off=>Bool.false @on=>Bool.true;G:=@f;"
			"w:=G.case0;w::G Bool.false Other.off Bool.false;",
		"indexed-fixed-input": "Bool:=@{false:*;true:*;};Tag:=@\\b:Bool=>{off:* Bool.false;on:* Bool.true;};"
			"f:=\\x:Tag Bool.false=>x @(k self=>Bool) @off=>Bool.false @on=>Bool.true;G:=@f;",
		"opaque-call-wrong-input": "Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>\\x:Bool=>g x;G:=@f;"
			"w:=\\g:Bool->Bool=>G.case0 g Bool.false (#EXTRACT(g Bool.true)) ((@g).call Bool.true);",
		"opaque-call-foreign-callee": "Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>\\x:Bool=>g x;G:=@f;"
			"w:=\\g:Bool->Bool=>\\h:Bool->Bool=>\\x:Bool=>G.case0 g x (#EXTRACT(h x)) ((@h).call x);",

	}
	negative.update({
		"call-result-wrong-branch": programs["call-result-case"].split("w:=")[0] +
			"w:=G.case0 Bool.false ((@helper).case0 Bool.false);w::G Bool.false Bool.false;",
		"call-result-missing-premise": programs["call-result-case"].split("w:=")[0] +
			"w:=G.case0 Bool.false;w::G Bool.false Bool.true;",
		"call-result-foreign-premise": programs["call-result-case"].split("w:=")[0] +
			"other:=\\x:Bool=>x;w:=G.case0 Bool.false ((@other).case0 Bool.false);",
	})
	negative.update({
		"partial-foreign-origin": programs["partial-identity"].split("w:=")[0] +
			"other:=\\A:@=>\\x:A=>x;w:=G.case0 Bool.false;w::(@other Bool) Bool.false Bool.false;",
		"partial-wrong-fixed-result": programs["partial-value"].split("w:=")[0] +
			"w:=G.case0 Bool.false;w::G Bool.false Bool.false;",
		"partial-redundant-prefix": programs["partial-identity"].split("w:=")[0] +
			"w:=G.case0 Bool Bool.false;",
		"partial-caller-foreign-premise": programs["partial-caller"].split("w:=")[0] +
			"other:=\\A:@=>\\x:A=>x;w:=G.case0 Bool.false Bool.false ((@other Bool).case0 Bool.false);",
		"namespace-nonuniform-wrong-fiber": programs["namespace-nonuniform"].split("w:=")[0] +
			"w:=(G Bool.false).case1;w::G Bool.false Bool.false;",
	})
	negative.update({
		"context-wrong-argument": programs["context-argument"].split("w:=")[0] +
			"w:=G.case0 Bool.false ((@helper).case0 Bool.false);w::G Bool.false Bool.false;",
		"context-wrong-field": programs["context-field"].split("w:=")[0] +
			"w:=G.case0 Bool.false ((@helper).case0 Bool.false);w::G Bool.false (Pair.pair Bool.false Bool.false);",
		"context-missing-prefix": programs["context-call-prefix"].split("w:=")[0] +
			"w:=G.case0 Bool.false Bool.true ((@helper).case0 Bool.true);w::G Bool.false Bool.true;",
		"context-opaque-foreign": programs["context-opaque"].split("w:=")[0] +
			"w:=\\g:Bool->Bool=>\\h:Bool->Bool=>G.case0 g (#EXTRACT(h Bool.true)) ((@h).call Bool.true);",
		"context-callee-foreign": programs["context-callee"].split("w:=")[0] +
			"w:=\\g:Bool->Bool=>\\h:Bool->Bool=>\\y:Bool=>G.case0 g h y (#EXTRACT(h y)) ((@h).call y);",
	})
	for name, program in negative.items():
		source, native = work / (name + ".p"), work / (name + ".a")
		source.write_text(program); native.write_bytes(b"previous output\n")
		run([compiler, source, native], valid=False)
		assert native.read_bytes() == b"previous output\n"

	provider_source, provider = work / "provider.p", work / "provider.a"
	provider_source.write_text("Bool:=@{false:*;true:*;};f:=\\x:Bool=>x;f2:=\\x:Bool=>x;G:=@f;")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer, consumer_native = work / "consumer.p", work / "consumer.a"
	consumer.write_text("#import Bool;#import f;#import G;w:=\\x:Bool=>G.case0 x;w::(x:Bool)->(@f) x x;")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink()
	run([checker, consumer_native, "w"])
	run([reader, "--source", consumer_native, consumer])
	run([compiler, "--imports", provider, consumer, consumer_native])
	consumer.write_text("#import Bool;#import f2;#import G;w:=\\x:Bool=>G.case0 x;w::(x:Bool)->(@f2) x x;")
	consumer_native.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, consumer, consumer_native], valid=False)
	assert consumer_native.read_bytes() == b"previous output\n"
	consumer.write_text("#import Bool;#import f;#import G;B:=Bool;r:=f;R:=G;")
	run([compiler, "--imports", provider, consumer, consumer_native])
	provider.unlink(); consumer.unlink()
	last, last_native = work / "last.p", work / "last.a"
	last.write_text("#import B;#import r;#import R;w:=\\x:B=>R.case0 x;w::(x:B)->(@r) x x;")
	run([compiler, "--imports", consumer_native, last, last_native]); last.unlink()
	run([checker, last_native, "w"])
	# Generalized graph identity also crosses an artifact-only import under
	# additional caller binders; its parameters are indices, not ambient captures.
	provider_source.write_text("f:=\\A:@=>\\x:A=>x;alias:=f;G:=@f;")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer.write_text("#import alias;#import G;w:=\\Z:@=>\\A:@=>\\x:A=>G.case0 A x;"
		"w::(Z:@)->(A:@)->(x:A)->(@alias) A x x;")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink()
	run([checker, consumer_native, "w"])
	run([reader, "--source", consumer_native, consumer])
	run([compiler, "--imports", provider, consumer, last_native])
	run([checker, last_native, "w"])
	provider_source.write_text("Bool:=@{false:*;true:*;};Box:=@{box:(v:Bool)->*;};"
		"f:=\\x:Box=>x @(s=>Bool) @box v=>v;f2:=\\x:Box=>x @(s=>Bool) @box v=>v;G:=@f;")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer.write_text("#import Bool;#import Box;#import f;#import G;w:=\\Z:@=>G.case0 Bool.false;"
		"w::(Z:@)->(@f) (Box.box Bool.false) Bool.false;")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink()
	run([checker, consumer_native, "w"])
	run([reader, "--source", consumer_native, consumer])
	run([compiler, "--imports", provider, consumer, last_native]); run([checker, last_native, "w"])
	consumer.write_text("#import Bool;#import Box;#import f2;#import G;w:=G.case0 Bool.false;"
		"w::(@f2) (Box.box Bool.false) Bool.false;")
	last_native.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, consumer, last_native], valid=False)
	assert last_native.read_bytes() == b"previous output\n"
	provider_source.write_text("Point:=@\\A:@=>@\\x:A=>{point:(B:@)->(y:B)->* B y;};"
		"f:=\\A:@=>\\x:A=>\\p:Point A x=>p @(B y self=>B) @point B y=>y;G:=@f;")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer.write_text("#import Point;#import f;#import G;w:=\\Z:@=>\\A:@=>\\x:A=>G.case0 A x;"
		"w::(Z:@)->(A:@)->(x:A)->(@f) A x (Point.point A x) x;")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink()
	run([checker, consumer_native, "w"])
	run([reader, "--source", consumer_native, consumer])
	run([compiler, "--imports", provider, consumer, last_native]); run([checker, last_native, "w"])

	provider_source.write_text("Bool:=@{false:*;true:*;};f:=\\g:Bool->Bool=>\\x:Bool=>g x;G:=@f;")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer.write_text("#import Bool;#import f;#import G;w:=\\g:Bool->Bool=>\\x:Bool=>"
		"G.case0 g x (#EXTRACT(g x)) ((@g).call x);w::(g:Bool->Bool)->(x:Bool)->G g x (#EXTRACT(f g x));")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink()
	run([checker, consumer_native, "w"])
	run([reader, "--source", consumer_native, consumer])
	run([compiler, "--imports", provider, consumer, last_native]); run([checker, last_native, "w"])

	consumer.write_text("#import Bool;#import G;w:=\\g:Bool->Bool=>\\h:Bool->Bool=>\\x:Bool=>"
		"G.case0 g x (#EXTRACT(h x)) ((@h).call x);")
	last_native.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, consumer, last_native], valid=False)
	assert last_native.read_bytes() == b"previous output\n"
	consumer.write_text("#import Bool;#import f;#import G;B:=Bool;F:=f;R:=G;")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink(); provider.unlink()
	last.write_text("#import B;#import F;#import R;w:=\\g:B->B=>\\x:B=>"
		"R.case0 g x (#EXTRACT(g x)) ((@g).call x);w::(g:B->B)->(x:B)->R g x (#EXTRACT(F g x));")
	run([compiler, "--imports", consumer_native, last, last_native]); last.unlink()
	run([checker, last_native, "w"])

	provider_source.write_text("Bool:=@{false:*;true:*;};helper:=\\x:Bool=>x;other:=\\x:Bool=>x;")
	run([compiler, provider_source, provider]); provider_source.unlink()
	consumer.write_text("#import Bool;#import helper;f:=\\x:Bool=>helper x;G:=@f;"
		"w:=\\x:Bool=>G.case0 x x ((@helper).case0 x);w::(x:Bool)->G x (#EXTRACT(f x));")
	run([compiler, "--imports", provider, consumer, consumer_native]); consumer.unlink()
	run([checker, consumer_native, "G"]); run([checker, consumer_native, "w"])
	run([reader, "--source", consumer_native, consumer])
	run([compiler, "--imports", provider, consumer, last_native]); run([checker, last_native, "w"])
	consumer.write_text("#import Bool;#import helper;#import other;f:=\\x:Bool=>helper x;G:=@f;"
		"w:=\\x:Bool=>G.case0 x x ((@other).case0 x);")
	last_native.write_bytes(b"previous output\n")
	run([compiler, "--imports", provider, consumer, last_native], valid=False)
	assert last_native.read_bytes() == b"previous output\n"

	# The ordinary source compiler's existing checkpoint/freshness mechanism
	# owns graph generation as well; compare actual binary output, not a dump.
	for checkpoint_name in ["case-field", "indexed-dependent-result", "opaque-direct-call", "named-helper-branch", "named-duplicate-calls", "sequential-calls", "call-result-branch-call", "partial-caller", "partial-local", "context-fields", "context-call-prefix"]:
		checkpoint_stages = [b"#elaboration_graph_case_context_v1", b"#elaboration_graph_resume_context_v1"] if checkpoint_name.startswith("context-") else [b"#elaboration_graph_partial_v1", b"#elaboration_graph_partial_ready_v1"] if checkpoint_name in ["partial-caller", "partial-local"] else [b"#elaboration_graph_trace_join_v1"] if checkpoint_name == "call-result-branch-call" else [b"#elaboration_graph_helper_v1"] if checkpoint_name == "named-helper-branch" else [b"#elaboration_graph_formed_v3"] if checkpoint_name in ["opaque-direct-call", "named-duplicate-calls", "sequential-calls"] else \
			[b"#elaboration_graph_split_v4", b"#elaboration_graph_join_v1"]
		source, whole, pending, resumed = [work / name for name in ["replay.p", "whole.a", "pending.a", "resumed.a"]]
		program = programs[checkpoint_name]
		source.write_text(program)
		result = run([compiler, "--fuel", 1000000, 1000000, source, whole])
		total = int(re.search(rb"compiled: validation=\d+ work=(\d+);", result.stdout)[1])
		graph_cut = False
		for cut in sorted({0, 1, total // 3, total // 2, 2 * total // 3, total - 1}):
			source.write_text(program)
			run([compiler, "--fuel", 1000000, cut, source, pending]); source.unlink()
			graph_cut |= any(stage in artifact_bytes(pending) for stage in checkpoint_stages)
			run([compiler, "--fuel", 0, 0, pending, resumed])
			assert resumed.read_bytes() == pending.read_bytes()
			run([compiler, "--fuel", 1000000, total - cut, pending, resumed])
			assert resumed.read_bytes() == whole.read_bytes(), cut
			run([checker, resumed, "w"])
		if not graph_cut:
			# Discover a real graph-stage suspension through the same resumable
			# compiler, rather than assume a fraction of total work lands there.
			source.write_text(program)
			run([compiler, "--fuel", 1000000, 0, source, pending]); source.unlink()
			count = 0; fine = False
			while count < total:
				step = min(1 if fine else 16, total - count)
				before = pending.read_bytes(); previous_count = count
				run([compiler, "--fuel", 1000000, step, pending, resumed]); count += step
				view = artifact_bytes(resumed)
				if any(stage in view for stage in checkpoint_stages):
					run([compiler, "--fuel", 1000000, total - count, resumed, pending])
					assert pending.read_bytes() == whole.read_bytes()
					run([checker, pending, "w"]); graph_cut = True
					print(f"function-graph-cli: actual {checkpoint_name} plan at cut {count}/{total} resumed exactly")
					break
				if not fine and b"#elaboration_graph_" in view:
					# Refine the last bounded interval from its valid checkpoint;
					# a short split can otherwise lie between two 16-step samples.
					pending.write_bytes(before); count = previous_count; fine = True
					continue
				pending.write_bytes(resumed.read_bytes())
		assert graph_cut

	# Legacy source presentation remains usable without fabricating origins.
	legacy_source, legacy = work / "legacy.p", work / "legacy.a"
	legacy_source.write_text("T:=@{zero:*;one:*;};f:=\\x:T=>x;")
	run([compiler, legacy_source, legacy]); legacy_source.unlink()
	legacy.write_bytes(legacy_source_view(legacy.read_bytes()))
	run([checker, legacy, "f"])
	run([reader, "--source", legacy, legacy_source])
	source.write_text("#import T;#import f;G:=@f;")
	result = run([compiler, "--imports", legacy, source, pending], valid=False)
	assert b"recompile its provider" in result.stderr
	run([compiler, legacy_source, legacy])
	run([compiler, "--imports", legacy, source, pending])
	print("function-graph-cli: public dependent/indexed/nested graphs, graph soundness, CBPV output boundaries, separate origins, native branch imports/re-exports, three compiled source cycles, exact field/indexed-branch replay, legacy-origin recovery and semantic negatives passed")
