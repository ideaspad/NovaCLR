"""Require real Decimal.Clamp execution in one complete decimal_scale.py capture.

python -B scale_proof.py --out CAPTURE --runtime FX [--root SOURCE] [--hosts HOSTS] [--report NEW.json]
Windows x64, Python 3.11+, .NET 10 SDK. Uses the project's linked event parser.
No captured executable or DLL is executed. Exit 0 means full verified path and result evidence.
"""
import argparse
from collections import Counter
from dataclasses import dataclass
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
DEFAULT_ROOT = HERE.parents[2]
INPUTS = (0, 1, -1, -2147483648, 2147483647)
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
FACADE = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
CLIENT = "50f917f1694ecaa46b51b8d592d78db81ac2b9da769c9b3f324694a874c0c675"
GENERATOR = "8734f7568eb0a30fea64daaaa8793fab074c2b0ef88f7dc8d319b2f87e030cd4"
LINKED_LENGTH_GENERATOR = "be19db3e62c5f2a828792b2cd45b402267961f9c0c7ce4a5b319e7d10a528d0a"
LINKED_CHARS_GENERATOR = "1ab19ce9615cd2a6471464968d020a91ce3fd95e17dc8df9da499df303dba970"
RESULT_HEADER = ("group entry input expected actual_or_sentinel abi_status result caller site MemberRef "
                 "target_MethodDef target dispatch operation")
HEADERS = {
    "results": RESULT_HEADER,
    "mismatches": RESULT_HEADER,
    "summary": "group target_MethodDef dispatch operation result rows_per_host",
    "bits": "case input oracle_lo oracle_mid oracle_hi oracle_flags nova_lo nova_mid nova_hi nova_flags",
    "verified-events": "group entry event MethodDef target count",
    "exceptions": "owner group source HResult ParamName_or_length length message",
}
LOCK = {
    "caller/bin/Release/net10.0/DecimalScale.dll": CLIENT,
    "oracle.tsv": "778c5c4b104adf5818e3b311eb1db9b1f44348a21bdabba4e26546db1877181f",
    "sites.tsv": "8bc6876c8ecdf7bd4a56882bd35448e44509fe18a59daf32b487d639ef653603",
    "plan.tsv": "391d0c70a449538ee95043b4097347028980da9a3e6eb88cbf445b89b92bb788",
    "scale.tsv": "175c817fe89642cc3c59c1da7691e0482ff511fbe77fc7a3e4e59fb319c186a0",
    "reverse.tsv": "527cd9c25c1a6b481827251b2468bd73a301890a5d44698e508be027b8f320d3",
    "control.tsv": "ba41a2e104aecbbf373f29a976c307e8139a37ad3c115cc7ee72ba15538b007c",
}
# The six permitted boundaries are call-site specific. No comparison, lookup,
# BigMul, software fallback, decimal formatting algorithm or throw is accepted as a service.
SERVICES = {
    "0600812F": "10010115118700011E001182C0",  # CreateSpan<uint>(verified FieldRVA)
    "06008364": "100102101E00101E0018",        # Unsafe.Add<uint>
    "060077FE": "000002",                      # Bmi2.X64.IsSupported
    "06001F56": "00010E0E",                   # resource lookup
    "06001F58": "00030E0E1C1C",               # SR.Format
    "06000C87": "2001010E",                   # ArgumentException(string)
}
METHODS = set(SERVICES) | set("""
06000656 06000416 06000653 060003F3 060003F1 06000473 06000474 0600044B 0600044E
0600045C 06001CD9 0600063C 0600063E 06000699 0600063A 06000693 060020DB 060009E1
""".split())
SPECS = {
    "2B0001BF": ("06008364", "0A0103"),      # Add<char> inside String.Chars
    "2B000178": ("06000693", "0A01118204"),  # ThrowMinMaxException<Decimal>
    "2B00017B": ("06000693", "0A0108"),      # independent Int32 control
    "2B0000AF": ("0600812F", "0A0109"),      # CreateSpan<uint>
    "2B0004B3": ("06008364", "0A011300"),    # Add<!0>, receiver ReadOnlySpan<uint>
}


def require(value, why):
    if not value:
        raise ValueError(why)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def rows(path):
    data = path.read_bytes()
    require(not data or data.endswith(b"\n"), f"truncated {path.name}")
    return [line.split("\t") for line in data.decode("utf-8").splitlines()]


def imports(root):
    global build, parse_events, LinkedFrame
    sys.path[:0] = [str(root / "tests/compat/bcl_audit"), str(root / "tools/compat/bcl_audit")]
    from external_cases import build
    from linked_events import LinkedFrame, parse_events


def metadata(caller, core):
    # Decode static data independently from the runtime trace and the oracle summary.
    with tempfile.TemporaryDirectory(prefix="decimal-reader-") as temporary:
        project = ("<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<ImplicitUsings>enable</ImplicitUsings></PropertyGroup>")
        reader = build(Path(temporary) / "source", "DecimalSites",
                       (HERE / "DecimalSites.cs").read_text(encoding="utf-8"), project)
        raw = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", reader,
                                       caller, core, *sorted(METHODS)], timeout=120)
    result = {kind: {} for kind in ("entry", "core", "spec", "data")}
    for line in raw.splitlines():
        row = json.loads(line)
        result[row["kind"]][row["token"]] = row
    methods = result["core"]
    require(len(result["entry"]) == 297 and methods.keys() == METHODS, "wrong MethodDef inventory")
    require({k: (v["method"], v["arguments"]) for k, v in result["spec"].items()} == SPECS,
            "wrong typed MethodSpec")
    data = result["data"]["0A0000FF"]
    require(data["name"] == "get_Item" and data["receiver"] == "151187000109"
            and data["signature"] == methods["06001CD9"]["signature"], "wrong span<uint> getter")
    require(data["fieldRva"] > 0 and data["fieldRva"] % 4 == 0 and
            bytes.fromhex(data["table"]) == b"".join((10 ** i).to_bytes(4, "little") for i in range(10)),
            "power table FieldRVA drift")
    require(methods["0600045C"]["il"].startswith("D0B1250004"), "wrong original powers field")
    require(methods["06000693"]["signature"] == "100102011E001E00" and
            methods["06000693"]["il"].count("8C2B00001B") == 2, "wrong throw helper or boxing")
    indexer = methods["060009E1"]
    require(indexer["signature"] == "20010308" and indexer["name"] == "System.String::get_Chars"
            and indexer["il"] == "03027B8203000437052849240006027C8303000403E028BF01002B492A",
            "wrong String indexer or Unsafe.Add<char> operand")
    for token, signature in SERVICES.items():
        require(methods[token]["signature"] == signature, "service overload drift " + token)
    return result



@dataclass(frozen=True)
class Edge:
    offset: int
    target: str
    children: tuple = ()
    kind: str = "return"


def call(pos, rid, *children):
    token = f"06{rid:06X}"
    if token in SERVICES:
        require(not children, "services cannot be IL frames")
        return Edge(pos, token, (), "service")
    kind = "unwind" if children and children[-1].kind in ("throw", "unwind") else "return"
    return Edge(pos, token, children, kind)


def throwing(pos):
    return call(pos, 0x693, call(0, 0x20DB, call(5, 0x1F56)), call(0x11, 0x1F58),
                call(0x16, 0xC87), Edge(0x1B, "06000693", (), "throw"))


def number(text):
    if text.endswith("m"):
        return Fraction(text[:-1]), len(text[:-1].partition(".")[2])
    m = re.fullmatch(r"new decimal\((-?\d+),(-?\d+),(-?\d+),(true|false),(\d+)\)", text)
    require(m, "invalid operand " + text)
    coefficient = sum((int(m[i+1]) & 0xFFFFFFFF) << (i*32) for i in range(3))
    scale = int(m[5])
    return Fraction(-coefficient if m[4] == "true" else coefficient, 10 ** scale), scale


def reads(offset):
    return [call(offset, 0x44E), call(offset + 6, 0x44B)]


def comparison(pos, left, right, visits):
    # Derive the observable branch calls from the inputs. Only the locked .NET oracle
    # supplies expected return values. Never treat the plan's predicted counts as evidence.
    a, b = left[0], right[0]
    path = reads(1) + reads(0x2F if b else 0x11)
    if not a or not b:
        visits["zero_right" if not b else "zero_left"] += 1
    elif (a < 0) != (b < 0):
        visits["opposite_sign"] += 1
    else:
        sub = [call(0x16, 0x44E), call(0x1D, 0x44B), call(0x24, 0x44E), call(0x2C, 0x44B)]
        gap = abs(left[1] - right[1])
        coarse = min((left, right), key=lambda n: n[1])
        coefficient = abs(coarse[0]) * 10 ** coarse[1]
        require(coefficient.denominator == 1, "bad decimal coefficient")
        visits[f"gap_{gap}"] += 1
        if not gap:
            visits["equal_scales"] += 1
        elif a == b:
            visits["tie_different_scales"] += 1
        if gap:
            visits["coarse_left" if left[1] < right[1] else "coarse_right"] += 1
        iterations = 0
        while gap > 0:
            iterations += 1
            if gap < 9:
                sub.extend([call(0x56, 0x45C, call(5, 0x812F)), call(0x60, 0x1CD9, call(0x16, 0x8364))])
                visits[f"lookup_index_{gap}"] += 1
            else:
                visits["literal_1e9"] += 1
            sub.extend([call(0x74, 0x63C, call(4, 0x63E, call(0, 0x77FE), call(0x1B, 0x699))),
                        call(0x80, 0x63A)])
            coefficient *= 10 ** min(gap, 9)
            gap -= 9
            if coefficient >= 1 << 96:
                visits[f"overflow_round_{iterations}"] += 1
                if gap > 0:
                    visits["overflow_before_final_step"] += 1
                break
        path.append(call(0x66, 0x474, *sub))
    return call(pos, 0x3F1 if pos == 0x12 else 0x3F3, call(4, 0x473, *path))


def operands(group, name, x, plans):
    if group == "scale":
        label = name.split("Word")[0].removeprefix("decimal").removeprefix("Math")
        return plans[label, x]
    if group == "reverse":
        return ("0m", "1.0000000000m", "0.50m") if "Scaled" in name else ("0m", "1.0000m", "-0.50m")
    return ()


def route(group, name, triple, visits):
    if group == "control":
        return call(0, 0x656, throwing(6))
    value, lo, hi = map(number, triple)
    children = [comparison(2, lo, hi, visits)]
    if lo[0] > hi[0]:
        visits["reverse"] += 1
        children.append(throwing(0x0B))
    else:
        children.append(comparison(0x12, value, lo, visits))
        if value[0] < lo[0]:
            visits["return_lower"] += 1
        else:
            children.append(comparison(0x1D, value, hi, visits))
            visits["return_upper" if value[0] > hi[0] else "return_input"] += 1
    math = call(3, 0x653, *children)
    return call(0, 0x416, math) if name.startswith("decimal") else math


def il_edge(meta, expected, caller):
    il = bytes.fromhex(meta["core"][caller]["il"])
    offset = expected.offset
    if expected.kind == "throw":
        require(caller == expected.target and il[offset] == 0x7A, "wrong IL throw location")
        return "00000000"
    opcode = 0x73 if expected.target == "06000C87" else 0x28
    require(il[offset] == opcode, f"{caller} IL_{offset:04X} missing call/newobj")
    raw = il[offset+1:offset+5][::-1].hex().upper()
    token = SPECS[raw][0] if raw in SPECS else ("06001CD9" if raw == "0A0000FF" else raw)
    require(token == expected.target, f"{caller} IL_{offset:04X} expected {expected.target}, got {raw}")
    if token == "06000693":
        require(raw == ("2B000178" if caller == "06000653" else "2B00017B"),
                "incorrect generic throw instantiation")
    return raw


def inspect_node(meta, event, expected, entry, where, hits, root=False):
    site = event.row
    method = meta["core"][expected.target]
    require(site[5:] == (CORE, expected.target, method["name"]), f"{where}: wrong target {site[5:]}")
    if not root:
        require(site[0] == entry and site[1] == CORE, where + ": foreign image or entry")
        raw = il_edge(meta, expected, site[2])
        require(site[3:5] == (f"IL_{expected.offset:04X}", raw),
                f"{where}: expected IL_{expected.offset:04X}/{raw}, got {site[3:5]}")
    if expected.kind in ("throw", "service"):
        require(not isinstance(event, LinkedFrame) and event.event == expected.kind,
                f"{where}: expected {expected.kind} {method['name']}")
    else:
        require(isinstance(event, LinkedFrame), f"{where}: service substituted for {method['name']}")
        require(event.outcome == expected.kind, f"{where}: wrong exit of {method['name']}")
        require(len(event.children) == len(expected.children),
                f"{where}: {method['name']} has {len(event.children)} children, expected {len(expected.children)}")
        for actual, child in zip(event.children, expected.children):
            inspect_node(meta, actual, child, entry, where, hits)
    hits[expected.target, method["name"], expected.kind] += 1


AUX = {
    0x0D: (0x73, "100C7", 4),   # decimal parts constructor
    0x10: (0x28, "100C7", 9),   # GetBits
    0x13: (0x6F, "1004A", 0),   # HResult
    0x14: (0x6F, "10089", 10),  # ParamName
    0x15: (0x6F, "1000D", 0),   # String.Length
    0x16: (0x6F, "10048", 0),   # Message
    0x17: (0x6F, "1000E", 0),   # String.Chars
}
FIELDS = {"0m": 0x0E, "1m": 0x11, "-1m": 0x12}


def operand(opcode, index):
    return bytes([opcode]) + (0x0A000000 | index).to_bytes(4, "little")


def dispatch(meta, group, name, site, x, triple, result, linked_length=False, linked_chars=False):
    # Reconstruct the exact immediate trace of the reviewed Release caller. For the
    # five-way conditional, Roslyn emits alternatives in reverse order before the join.
    caller, target_il, member, token, owner = site
    entry = "Entry::" + name
    body = meta["entry"][caller]
    il = bytes.fromhex(body["il"])
    target = int(target_il[3:], 16)
    require(body["name"] == entry and il[target:target+5] == b"\x28" + int(member, 16).to_bytes(4, "little"),
            "wrong caller, wrapper token or target operand " + entry)
    choices = sorted((m.start(), k) for k in (0x0D, *FIELDS.values())
                     for m in re.finditer(re.escape(operand(0x73 if k == 0x0D else 0x7E, k)), il[:target]))
    stride = 5 if group == "scale" else 1
    require(len(choices) == stride * len(triple), f"{entry}: unexpected decimal expressions")
    for i, text in enumerate(triple):
        pos, k = choices[(i+1)*stride - 1 - (INPUTS.index(x) if stride == 5 else 0)]
        require(k == FIELDS.get(text, 0x0D), f"{entry}: unexpected decimal operand at {pos}")
        yield (entry, f"IL_{pos:04X}", "73" if k == 0x0D else "7E", f"0A{k:06X}", entry, caller)
        if k == 0x0D:
            yield (entry, f"IL_{pos:04X}", "100C7", "00000004", entry, caller)
    yield (entry, target_il, "28", member, entry, caller)
    yield (owner, target_il, "20000" if group == "scale" else "20001", token, entry, caller)
    if group == "scale":
        access = [0x10]
    elif name.endswith("Param"):
        access = [0x14]  # null in every pinned reverse case, no second getter call
    elif name.endswith("HResult") or name == "Control":
        access = [0x13]
    else:
        access = [0x16, 0x15] + ([0x17] if "Char" in name and result >= 0 else [])
    for k in access:
        op, kind, tag = AUX[k]
        pos = il.find(operand(op, k), target + 5)
        require(pos > target, f"{entry}: observation {k:02X} not found")
        yield (entry, f"IL_{pos:04X}", f"{op:02X}", f"0A{k:06X}", entry, caller)
        if k == 0x15 and linked_length:
            yield ("System.String::get_Length", f"IL_{pos:04X}", "20000", "060009E2", entry, caller)
        elif k == 0x17 and linked_chars:
            yield ("System.String::get_Chars", f"IL_{pos:04X}", "20000", "060009E1", entry, caller)
        else:
            yield (entry, f"IL_{pos:04X}", kind, f"{tag:08X}", entry, caller)


def reject_legacy(groups):
    hits = []
    for group in ("scale", "reverse"):
        for r in groups[group]["dispatch"]:
            if r[2:4] == ["100C7", "0000002B"]:
                hits.append((r[0], r[1]))
    if hits:
        name, offset = hits[0]
        raise ValueError(f"{name} {offset}: retired 100C7/0000002B Decimal.Clamp dispatch "
                         f"({len(hits)} total), expected an original managed frame")


def manifest_inputs(lines, hosts):
    """Verify the complete inventory without following paths from the capture."""
    manifest = {}
    for line in lines:
        value, path = line.split("  ", 1)
        name = Path(path.replace("\\", "/")).name
        require(re.fullmatch("[0-9a-f]{64}", value) and name not in manifest, "bad input manifest")
        manifest[name] = value
    expected = {"decimal_scale.py": GENERATOR, "System.Private.CoreLib.dll": CORE, "System.Runtime.dll": FACADE}
    if manifest.get("decimal_scale.py") in (LINKED_LENGTH_GENERATOR, LINKED_CHARS_GENERATOR):
        expected["decimal_scale.py"] = manifest["decimal_scale.py"]
    expected.update({Path(rel).name: sha for rel, sha in LOCK.items()
                     if rel not in ("scale.tsv", "reverse.tsv", "control.tsv")})
    programs = {"priority_plain.exe", "bcl_audit_host.exe"}
    require(set(manifest) == set(expected) | programs, "unexpected input inventory")
    for name, value in expected.items():
        require(manifest[name] == value, "manifest drift " + name)
    if hosts:
        for name in programs:
            require(digest(hosts / name) == manifest[name], "host drift " + name)
    return manifest


def input_files(out, runtime, hosts):
    core = runtime / "System.Private.CoreLib.dll"
    require(digest(core) == CORE and digest(runtime / "System.Runtime.dll") == FACADE, "wrong runtime")
    for relative, expected in LOCK.items():
        require(digest(out / relative) == expected, f"wrong frozen input {relative}")
    manifest = manifest_inputs((out / "inputs.sha256").read_text(encoding="utf-8").splitlines(), hosts)
    sites = {name: fields for name, *fields in rows(out / "sites.tsv")}
    plans = {(label, int(x)): tuple(values[:3]) for label, x, *values in rows(out / "plan.tsv")[1:]}
    groups = {}
    for group in ("scale", "reverse", "control"):
        groups[group] = {
            "linked_length": manifest["decimal_scale.py"] != GENERATOR,
            "linked_chars": manifest["decimal_scale.py"] == LINKED_CHARS_GENERATOR,
            "cases": rows(out / f"{group}.tsv"),
            "dispatch": rows(out / f"{group}.dispatch.tsv"),
            "managed": rows(out / f"{group}.managed.tsv"),
        }
    return core, manifest, sites, plans, groups


WITNESSES = {
    "cmp_sub": "06000474", "powers": "0600045C", "span_item": "06001CD9",
    "create_span": "0600812F", "unsafe_add": "06008364", "bigmul64x32": "0600063C",
    "bigmul32": "0600063A", "software": "06000699", "bmi2_supported": "060077FE",
}


def check_coverage(out, frames, cases, sites):
    """Cross-check the entire per-input coverage table from the actual event trees."""
    plans = {(r[0], r[1]): r[5:] for r in rows(out / "plan.tsv")[1:]}
    table = rows(out / "coverage.tsv")
    header = "entry input compare_il scale_gap coarse_side sign predicted_bigmul_pairs predicted_table_index "
    fields = (header + "overflow_round dispatch operation roots_per_five").split()
    fields += [key + suffix for key in WITNESSES for suffix in ("_enter", "_service")]
    require(len(table) == len(frames) + 1 and table[0] == fields, "wrong coverage table layout")
    for i, tree in enumerate(frames):
        name, x = cases[i // 5][1], str(INPUTS[i % 5])
        case = name.split("Word")[0].removeprefix("decimal").removeprefix("Math")
        tally = Counter((ev.row[6], ev.event) for ev in tree.events())
        counters = [str(tally[t, k]) for t in WITNESSES.values() for k in ("enter", "service")]
        require(table[i+1] == [name, x, *plans[case, x], "20000", sites[name][3], "5", *counters],
                f"wrong coverage row for {name}, x={x}")


def edge_totals(raw):
    counts = Counter((caller, pos, raw_token, token, method, event)
                     for _, source, caller, pos, raw_token, _, token, method, event in raw
                     if source == CORE and event in ("enter", "throw", "service"))
    return [{"caller": caller, "site": site, "operand": operand, "method": token,
             "target": method, "event": event, "count": n}
            for (caller, site, operand, token, method, event), n in sorted(counts.items())]


def evidence_files(out):
    files = [out / "inputs.sha256", *(out / p for p in LOCK)]
    files.extend(out / (name + ".tsv") for name in (
        "results", "bits", "mismatches", "exceptions", "coverage", "observed-edges",
        "checked-edges", "verified-events", "summary"))
    files.extend(out / (group + suffix) for group in ("scale", "reverse", "control")
                 for suffix in (".managed.tsv", ".dispatch.tsv", ".priority_plain.log", ".bcl_audit_host.log"))
    return {p.relative_to(out).as_posix(): digest(p) for p in files}



def check_group(out, group, data, sites, plans, meta):
    cases, raw, events = data["cases"], data["dispatch"], data["managed"]
    count = 5 * len(cases)
    logs = [f"PASS Entry::{name} 5" for _, name, *_ in cases]
    logs.append(f"NovaCLR priority methods={len(cases)} rows={count} exceptions=0")
    for host in ("priority_plain", "bcl_audit_host"):
        path = out / f"{group}.{host}.log"
        require(path.read_text(encoding="utf-8").splitlines() == logs, f"{path.name}: not a full oracle match")
    frames = list(parse_events(events))
    linked = data["linked_length"] and group == "reverse"
    observers = 5 * sum(name.endswith("Length") or "Char" in name for _, name, *_ in cases) if linked else 0
    chars = data["linked_chars"] and group == "reverse"
    if chars:
        observers += sum(int(x) >= 0 for _, name, *values in cases if "Char" in name for x in values)
    require(len(frames) == count + observers,
            f"{group}: {len(frames)} top-level frames instead of {count + observers}")
    visits, hits = Counter(), Counter()
    d, cursor = 0, 0
    for i, (_, name, *values) in enumerate(cases):
        entry = "Entry::" + name
        site = sites[name]
        expected_root = (entry, CLIENT, *site[:3], CORE, *site[3:])
        for j, (x, value) in enumerate(zip(INPUTS, map(int, values))):
            where = f"{entry} x={x}"
            triple = operands(group, name, x, plans)
            observer = indexer = None
            for expected in dispatch(meta, group, name, site, x, triple, value, linked, chars):
                if expected[0] == "System.String::get_Chars":
                    indexer = (entry, CLIENT, site[0], expected[1], "0A000017", CORE, expected[3], expected[0])
                if expected[0] == "System.String::get_Length":
                    observer = (entry, CLIENT, site[0], expected[1], "0A000015", CORE, expected[3], expected[0])
                require(d < len(raw) and tuple(raw[d]) == expected,
                        f"{where}: wrong dispatch row {d+1}, expected {expected}")
                d += 1
            actual = frames[cursor]
            cursor += 1
            require(isinstance(actual, LinkedFrame) and actual.row == expected_root, where + ": wrong root")
            expected = route(group, name, triple, visits)
            inspect_node(meta, actual, expected, entry, where, hits, root=True)
            if observer:
                length = frames[cursor]
                cursor += 1
                require(isinstance(length, LinkedFrame) and length.row == observer
                        and length.outcome == "return" and not length.children, where + ": wrong length observer")
                hits[observer[6], observer[7], "return"] += 1
            if indexer:
                char = frames[cursor]
                cursor += 1
                require(isinstance(char, LinkedFrame) and char.row == indexer
                        and char.outcome == "return" and len(char.children) == 1, where + ": wrong char observer")
                add = char.children[0]
                edge = (entry, CORE, "060009E1", "IL_0016", "2B0001BF", CORE, "06008364",
                        "System.Runtime.CompilerServices.Unsafe::Add")
                require(not isinstance(add, LinkedFrame) and add.event == "service" and add.row == edge,
                        where + ": wrong char service")
                hits[indexer[6], indexer[7], "return"] += 1
                hits[edge[6], edge[7], "service"] += 1
    require(cursor == len(frames), "unexpected observer")
    require(d == len(raw), f"{group}: extra dispatch rows")
    if group == "scale":
        check_coverage(out, frames, cases, sites)
    return {"rows": count, "dispatch_rows": len(raw), "event_rows": len(events), "edges": edge_totals(events),
            "input_profile": dict(sorted(visits.items())),
            "methods": [{"token": k, "name": name, "event": event, "count": n}
                        for (k, name, event), n in sorted(hits.items())]}



def report_rows(out, name):
    table = rows(out / (name + ".tsv"))
    require(table and table[0] == HEADERS[name].split(), "wrong header " + name)
    return table[1:]


def check_reports(out, sites, groups):
    """Do not accept stale summary files from a different or partial capture."""
    expected, totals, bits, edges, events = [], Counter(), {}, {}, Counter()
    for group, data in groups.items():
        kind = "20000" if group == "scale" else "20001"
        for _, name, *values in data["cases"]:
            site = sites[name]
            for x, value in zip(INPUTS, values):
                expected.append([group, name, str(x), value, value, "0", "match", *site, kind, site[3]])
                totals[group, site[3], kind, site[3], "match"] += 1
                if group == "scale":
                    case, part = name.rsplit("Word", 1)
                    words = bits.setdefault((case, str(x)), [])
                    require(len(words) == int(part), "wrong word order")
                    words.append(f"{int(value) & 0xffffffff:08X}")
        for entry, source, caller, il, raw, _, token, name, event in data["managed"]:
            if event in ("enter", "service"):
                events[group, entry[7:], event, token, name] += 1
                edge = ("entry" if source == CLIENT else "core", caller, il, raw, token)
                edges[edge] = (name, {"06000C87": "73", "060009E2": "6F", "060009E1": "6F"}.get(token, "28"))
    require(report_rows(out, "results") == expected, "results.tsv is missing, stale or inconsistent")
    require(not report_rows(out, "mismatches"), "mismatches retained")
    require(report_rows(out, "summary") == [[*k, str(v)] for k, v in sorted(totals.items())],
            "summary is inconsistent")
    require(report_rows(out, "bits") == [[*k, *v, *v] for k, v in bits.items()], "wrong raw decimal words")
    require(report_rows(out, "verified-events") == [[*k, str(v)] for k, v in sorted(events.items())],
            "stale method or service summary")
    require(rows(out / "observed-edges.tsv") == [list(k) for k in sorted(edges)], "wrong observed edges")
    require(rows(out / "checked-edges.tsv") == [[*k, *v] for k, v in sorted(edges.items())],
            "wrong verified edges")
    messages = []
    oracle = {r[1]: list(map(int, r[2:])) for r in groups["reverse"]["cases"]}
    for api in ("decimal", "Math"):
        for group in ("Sign", "Scaled"):
            key = api + group
            length = oracle[key+"Length"][0]
            chars = [c for i in range(0, 65, 5) for c in oracle[key+"Char"+str(i)]]
            require(oracle[key+"Param"] == [-1]*5 and oracle[key+"HResult"] == [-2147024809]*5 and
                    chars[length:] == [-1]*(65-length), "invalid exception reference")
            for source in ("oracle", "NovaCLR"):
                messages.append([api, group, source, "-2147024809", "null", str(length),
                                 "".join(map(chr, chars[:length]))])
    require(report_rows(out, "exceptions") == messages, "full Message, ParamName or HResult differs")



def verify(out, runtime, root, hosts):
    imports(root)
    stamp = evidence_files(out)
    core, manifest, sites, plans, groups = input_files(out, runtime, hosts)
    reject_legacy(groups)
    meta = metadata(out / "caller/bin/Release/net10.0/DecimalScale.dll", core)
    checked = {g: check_group(out, g, data, sites, plans, meta) for g, data in groups.items()}
    check_reports(out, sites, groups)
    require(evidence_files(out) == stamp, "capture files changed during verification")
    checked_tools = [Path(__file__), HERE / "DecimalSites.cs", root / "tools/compat/bcl_audit/linked_events.py"]
    return {"evidence": "DecimalScale 10.0.14 win-x64", "inputs": manifest, "files_sha256": stamp,
            "verification_sha256": {p.name: digest(p) for p in checked_tools},
            "scope": "input_profile is an IL forecast checked against observed call sites and raw results. "
                     "Instruction-only paths with identical observable calls are not distinguished.",
            "host_files_checked": hosts is not None, "groups": checked}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="existing decimal_scale.py capture")
    parser.add_argument("--runtime", type=Path, required=True, help=".NET 10.0.14 implementation directory")
    parser.add_argument("--root", type=Path, default=DEFAULT_ROOT, help="NovaCLR source containing linked_events.py")
    parser.add_argument("--hosts", type=Path, help="also check both host binaries against the input manifest")
    parser.add_argument("--report", type=Path, help="new JSON file, written only on complete success")
    opt = parser.parse_args()
    report = verify(opt.out.resolve(), opt.runtime.resolve(), opt.root.resolve(), opt.hosts)
    if opt.report:
        with opt.report.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, ensure_ascii=False, indent=2)
            stream.write("\n")
    print("PASS", {g: x["rows"] for g, x in report["groups"].items()})
    print("Matched input-specific original IL, verified VM services, software BigMul and original throw sites.")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, IndexError, OSError, subprocess.SubprocessError) as error:
        print("REJECT", error, file=sys.stderr)
        sys.exit(1)

