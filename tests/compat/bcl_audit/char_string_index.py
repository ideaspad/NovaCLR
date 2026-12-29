"""Audit Char.IsWhiteSpace(String,Int32) and actual ThrowHelper exception arguments.

python -B tests/compat/bcl_audit/char_string_index.py --hosts HOSTS --runtime FX --out NEW
Use --before OLD_HOSTS to reproduce the previous five ParamName mismatches.
Requires both Windows x64 priority hosts, SDK 10.0.403 and runtime 10.0.14.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

import string_char_edges as edges
from char_whitespace import INPUTS, accessor_events, indexed_events, whitespace_events
from external_cases import build
from migration import require
from scale_meta import CORE_SHA, MVID

UNIT, INDEX = "06000E3A", "06000E6B"
WHITE = "System.Char::IsWhiteSpace"
EXPECTED = {
    "First": (0, 1, 1, 1, 0),
    "Last": (0, 1, 1, 0, 0),
    "Unit": (0, 1, 1, 1, 0),
    "Bounds": (-10, -11, -10, -11, -11),
    "Names": (10115, 50105, 10115, 50105, 50105),
}
UNITS = (0x61, 0x20, 0x85, 0x3000, 0xD800, 0x200B, 0x2028, 0x2029, 0, 0xDFFF)
ERRORS = ("null", "range", "null", "range", "range")
ROOTS = {"First": 0x0B, "Last": 0x0D, "Unit": 0x10, "Bounds": 0x0C, "Names": 0x0C}


def prepare(out):
    fixture = Path(__file__).with_name("CharStringIndex.cs.in").read_text(encoding="utf-8")
    caller = build(out / "caller", "CharStringIndex", fixture,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         cwd=out, check=True, capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "metadata.txt").write_bytes(run.stderr)
    return caller


def inputs(out, core):
    location, mvid, *rows = (out / "metadata.txt").read_text(encoding="utf-8").splitlines()
    require(edges.digest(core) == edges.digest(Path(location)) == CORE_SHA and mvid == MVID, "CoreLib drift")
    require(len(rows) == 15 and rows[2] == rows[6], "unexpected method graph")
    prefix, raw = rows[2].rsplit(" ", 1)
    require(prefix == "System.ThrowHelper::GetArgumentName 060024BD 00010E118790 145 0 -"
            and hashlib.sha256(bytes.fromhex(raw)).hexdigest() ==
            "1a4ef66b5849e8c382b2e4dd1ac65361e84793da967902a41775bb563bea55c2",
            "GetArgumentName method or IL drift")
    expected = [
        "System.Char::IsWhiteSpace 06000E6B 0002020E08 150 0 - "
        "022D071F11287324000603026FE209000637071F15287524000602036FE1090006283A0E00062A",
        "System.ThrowHelper::ThrowArgumentNullException 06002473 000101118790 147 0 - 0228BD24000673950C00067A",
        rows[2],
        "System.ArgumentNullException::.ctor 06000C95 2001010E 6278 0 - 02283221000603288A0C000602200340008028BC0500062A",
        "System.String::get_Length 060009E2 200008 2182 0 - 027B820300042A",
        "System.ThrowHelper::ThrowArgumentOutOfRangeException 06002475 000101118790 147 0 - 0228BD240006739F0C00067A",
        rows[2],
        "System.ArgumentOutOfRangeException::.ctor 06000C9F 2001010E 6278 0 - "
        "0228751F000603288A0C000602200215138028BC0500062A",
        f"System.String::get_Chars 060009E1 20010308 2182 0 - {edges.CHARS_IL}",
        "System.Char::IsWhiteSpace 06000E3A 00010203 150 0 - 0228180E00062C070228390E00062A02287F3300062A",
    ]
    require(rows[:10] == expected, "CoreLib declaration, signature, locals or IL drift")
    owners = {}
    for name, row in zip(EXPECTED, rows[10:], strict=True):
        entry, token, sig, flags, impl, local, il = row.split()
        require(entry == "Entry::" + name and (sig, flags, impl) == ("00010808", "150", "0"),
                "unexpected root " + name)
        require(local == {"Names": "0702080E", "Bounds": "070108"}.get(name, "-"), "wrong locals")
        owners[name] = token, bytes.fromhex(il)
    oracle = (out / "oracle.tsv").read_text(encoding="ascii").splitlines()
    require(oracle == ["Entry\t" + name + "\t" + "\t".join(map(str, values))
                       for name, values in EXPECTED.items()], "reference values changed")
    return owners, rows[:10]


def trace(paths, caller, owners, *, before=False, image=CORE_SHA, names=EXPECTED):
    client = edges.digest(caller)
    dispatch, managed = [], []
    for name in names:
        entry, (method, body) = "Entry::" + name, owners[name]

        def call(offset, raw, op="28"):
            require(body[offset:offset + 5] == bytes([int(op, 16)]) + int(raw, 16).to_bytes(4, "little"),
                    f"wrong raw operand at {entry} IL_{offset:04X}")
            dispatch.append([entry, f"IL_{offset:04X}", op, raw, entry, method])

        def action(offset, target, op, token):
            dispatch.append([target, f"IL_{offset:04X}", op, token, entry, method])

        def read(offset, raw, token, op):
            call(offset, raw, op)
            action(offset, edges.NAMES[token], "20000", token)
            managed.extend(accessor_events(entry, method, f"IL_{offset:04X}", raw, client, token))

        for i in range(len(INPUTS)):
            error = None
            if name in ("Bounds", "Names"):
                call(1, "06000002")
                call(7, "06000003")
                error = ERRORS[i]
            else:
                call(7 if name == "Last" else 6, "06000001")
            unit = None if error else UNITS[i + (5 if name == "Last" else 0)]
            pc = ROOTS[name]
            site = f"IL_{pc:04X}"
            if name == "Unit":
                read(0x0B, "0A00000F", edges.CHARS, "28")
                call(pc, "0A000010")
                action(pc, WHITE, "20000", UNIT)
                managed.extend(whitespace_events(entry, method, site, "0A000010", client, unit))
                continue
            call(pc, "0A00000E")
            if before:
                action(pc, entry, "1005E", "00000019")
            else:
                action(pc, WHITE, "20001" if error else "20000", INDEX)
                managed.extend(indexed_events(entry, method, site, "0A00000E", client, unit, error))
            if name == "Names":
                call(0x17, "0A000011", "6F")
                action(0x17, entry, "10089", "0000000A")
                if not before:
                    read(0x21, "0A000012", edges.LENGTH, "6F")
                    read(0x2E, "0A00000F", edges.CHARS, "6F")
    for row in managed:
        if row[1] == CORE_SHA:
            row[1] = image
        row[5] = image
    for path, expected in zip(paths, (dispatch, managed), strict=True):
        actual = [line.split("\t") for line in path.read_text(encoding="ascii").splitlines()]
        require(actual == expected, path.name + " wrong event, operand, order or identity")
    return len(dispatch), len(managed)


def compare(hosts, out, caller, owners, images, label, before=False):
    rc, stdout, stderr, paths = edges.invoke(hosts, out, caller, images, label, out / "oracle.tsv")
    expected = [f"PASS Entry::{name} 5" for name in EXPECTED if not before or name != "Names"]
    expected.append("NovaCLR priority methods=5 rows=25 exceptions=0")
    errors = []
    if before:
        errors = [f"Entry::Names input={x} expected={value} actual=-9 status=0"
                  for x, value in zip(INPUTS, EXPECTED["Names"], strict=True)]
    require(rc == int(before) and stdout.decode().splitlines() == expected
            and stderr.decode().splitlines() == errors, label + " results or ParamName changed")
    counts = trace(paths, caller, owners, before=before)
    print(label, "both hosts, 25 inputs,", counts, "dispatch and managed events",
          "five prior mismatches reproduced" if before else "matched", flush=True)


def missing(hosts, out, caller, owners, images, label):
    rc, stdout, stderr, paths = edges.invoke(hosts, out, caller, images, label, out / "oracle.tsv")
    lines = stderr.decode().splitlines()
    require(rc == 1 and stdout.decode().splitlines() == ["NovaCLR priority methods=5 rows=25 exceptions=0"]
            and len(lines) == 50 and not any(p.stat().st_size for p in paths), label + " unexpected execution")
    for name, values in EXPECTED.items():
        offset = 0x0B if label == "no-core" and name == "Unit" else ROOTS[name]
        for x, value in zip(INPUTS, values, strict=True):
            require(lines.pop(0) == f"Entry::{name} input={x} expected={value} actual=-2147483648 status=5" and
                    lines.pop(0).startswith(f"  invoke: 0x{owners[name][0]} IL_{offset:04X}: "),
                    label + " wrong status or call site")
    print(label, "25 pre-execution refusals per host", flush=True)


def damage_cases(rows):
    indexed = bytes.fromhex(rows[0].split()[-1])
    helper = bytes.fromhex(rows[1].split()[-1])
    names = bytes.fromhex(rows[2].split()[-1])
    length = bytes.fromhex(rows[4].split()[-1])
    return [
        ("enum-name", b"ExceptionArgument\0", 0, b"X"),
        ("enum-slot", bytes.fromhex("0600010E118790"), 6, b"\x8c"),
        ("helper-name", b"GetArgumentName\0", 0, b"X"),
        ("helper-ctor", helper, 7, b"\x94"),
        ("getter", indexed, 13, b"\x99"),
        ("wrong-direct", indexed, 12, b"\x28"),
        ("switch-arm", names, 6, b"\x06"),
        ("string-field", length, 2, b"\x83"),
        ("literal", names, 502, b"\xff\xff\xff"),
    ]


def changed_image(out, core, label, original, offset, value):
    image = core.read_bytes()
    require(image.count(original) == 1 and 0 <= offset <= len(original) - len(value), "mutation site changed")
    changed = bytearray(original)
    changed[offset:offset + len(value)] = value
    require(changed != original, "ineffective mutation")
    target = out / label / core.name
    target.parent.mkdir()
    target.write_bytes(image.replace(original, changed))
    return target


def reversed_literals(raw):
    # The real switch offsets select the "s" and "index" user strings.
    require(raw[:6] == bytes.fromhex("024561000000"), "GetArgumentName switch")
    def position(k):
        offset = 6 + 4 * k
        return 394 + int.from_bytes(raw[offset:offset + 4], "little", signed=True)

    a, b = position(17), position(21)
    require((a, b) == (501, 525) and raw[a:a + 6] == bytes.fromhex("72C50B00702A")
            and raw[b:b + 6] == bytes.fromhex("72B63C01702A"), "GetArgumentName literals")
    return raw[:a] + raw[b:b + 6] + raw[a + 6:b] + raw[a:a + 6] + raw[b + 6:]


def negatives(hosts, out, caller, owners, facade, core, rows):
    for label, original, pos, value in damage_cases(rows):
        status, site = {
            "wrong-direct": (3, "0x06000E6B IL_000C"),
            "switch-arm": (3, "0x060024BD IL_0001"),
            "literal": (3, "0x06000004 IL_000B"),
        }.get(label, (5, "0x06000004 IL_000B"))
        with tempfile.TemporaryDirectory(dir=out) as root:
            damaged = changed_image(Path(root), core, label, original, pos, value)
            edges.reject(hosts, out, caller, [facade, damaged], label, "First", status, site)
    # A controlled change to the managed lookup must change the value seen by the catch.
    raw = bytes.fromhex(rows[2].split()[-1])
    with tempfile.TemporaryDirectory(dir=out) as root:
        changed = changed_image(Path(root), core, "reverse", raw, 0, reversed_literals(raw))
        oracle = out / "reversed-literals.tsv"
        oracle.write_text("Entry\tNames\t50105\t10115\t50105\t10115\t10115\n", encoding="ascii")
        rc, stdout, stderr, paths = edges.invoke(hosts, out, caller, [facade, changed], "literals", oracle)
        require(rc == 0 and not stderr and stdout.decode().splitlines() ==
                ["PASS Entry::Names 5", "NovaCLR priority methods=1 rows=5 exceptions=0"], "constant lookup")
        trace(paths, caller, owners, image=edges.digest(changed), names=["Names"])
        print("PASS swapped GetArgumentName literals, both hosts", flush=True)


def verify(hosts, runtime, out, before=None):
    out.mkdir(parents=True)
    facade, core = edges.framework(runtime)
    caller = prepare(out)
    owners, rows = inputs(out, core)
    paths = [caller, facade, core, out / "oracle.tsv", out / "metadata.txt", Path(__file__)]
    for root in [hosts, before]:
        if root:
            paths.extend(root / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    hashes = {p: edges.digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    if before:
        compare(before, out, caller, owners, [facade, core], "baseline", True)
    compare(hosts, out, caller, owners, [facade, core], "full")
    for images, label in (([facade], "no-core"), ([core], "no-facade"), ([], "absent")):
        missing(hosts, out, caller, owners, images, label)
    negatives(hosts, out, caller, owners, facade, core, rows)
    compare(hosts, out, caller, owners, [core, facade], "restored")
    require(all(edges.digest(p) == h for p, h in hashes.items()), "input changed during verification")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.before.resolve() if args.before else None)
