"""TASK-047. Validate UInt32, Int64 and UInt64 reader and parser IL on .NET 10.0.14.

python -B tests/compat/bcl_audit/json_integral.py --hosts NEW --runtime FX --out NEW_DIR
NEW contains priority_plain.exe and bcl_audit_host.exe. FX points to the Windows x64
Microsoft.NETCore.App/10.0.14 directory. Diagnostic copies are local to NEW_DIR.
"""
import argparse
from collections import Counter
from pathlib import Path

from json_getters import CORE, IMAGES, JSON, MEMORY, digest, prepare_probe, require, run_probe
from json_integer import PARSER, READER, rows, variant


# Get, TryGet, TryGetCore, JSON MemberRef, parser, decimal, number and hex.
METHODS = {
    "UInt32": ("060003FF", "0600041E", "0600041F", "0A00010D", "06003D51", "06003D55", "06003D59", "06003D5D"),
    "Int64": ("060003FB", "0600041A", "0600041B", "0A00010E", "06003D46", "06003D4A", "06003D4E", "06003D5E"),
    "UInt64": ("06000401", "06000420", "06000421", "0A00010F", "06003D52", "06003D56", "06003D5A", "06003D5E"),
}


def check_sites(owner, source, members, events, direct):
    expected = Counter()
    for line in members:
        case, caller, offset, member, token, label = line.split("\t")
        if label == ".ctor":
            continue
        key = max((name for name in METHODS if case.endswith(name)), key=len)
        getter, attempt, _, _, parser, *_ = METHODS[key]
        target = parser if direct else getter if label == "Get" + key else attempt
        require(token == target and member.startswith("0A") and caller.startswith("06"), line)
        destination = IMAGES[CORE if direct else JSON]
        edge = (owner + "::" + case, source, caller, offset, member, destination,
                token, (PARSER if direct else READER) + label)
        expected[edge] += (2 if token == getter else 3) if case.startswith("Token") else 5
    targets = {row[index] for row in METHODS.values() for index in (0, 1, 4)}
    actual = Counter(tuple(r[:8]) for r in events if r[1] == source and r[6] in targets and r[8] == "enter")
    require(expected and expected == actual, f"{owner} incorrect public call sites")


def check_graph(native, events, direct):
    require(all(r[3] == "00000007" for r in native if r[2] == "1011F"), "legacy JSON binding")
    require(not any(r[2] == "10126" and r[3] in ("0000090E", "00000A0E", "00000B0E")
                    for r in native), "legacy UTF-8 binding")
    counts = Counter((r[5], r[6], r[8]) for r in events)

    def count(image, token, event, expected):
        actual = counts[(IMAGES[image], token, event)]
        require(actual == expected, (token, event, expected, actual))

    def body(image, token, entered, unwound=0):
        for event, expected in (("enter", entered), ("return", entered - unwound),
                                ("unwind", unwound), ("service", 0)):
            count(image, token, event, expected)

    for getter, attempt, core, member, parser, decimal, number, _ in METHODS.values():
        body(CORE, parser, 25 if direct else 15, 5 if direct else 0)
        body(CORE, decimal, 10 if direct else 15)
        body(CORE, number, 5 if direct else 0)
        if direct:
            continue
        body(JSON, getter, 12, 7)
        body(JSON, attempt, 20, 5)
        body(JSON, core, 15)
        bridges = [r for r in events if r[8] == "enter" and r[6] == parser]
        require(all(r[1:8] == [IMAGES[JSON], core, "IL_0006", member, IMAGES[CORE], parser,
                               PARSER + "TryParse"] for r in bridges), "wrong parser forwarding")
        require(sum(r[2] == core and r[6] == "06001CDA" and r[8] == "enter"
                    for r in events) == 11, (core, "full consumption"))

    for token, paths in Counter(row[7] for row in METHODS.values()).items():
        body(CORE, token, paths * 5 if direct else 0)
    body(CORE, "06001CDB", 10 if direct else 15)  # ReadOnlySpan<byte>.IsEmpty in UInt64D
    digits = counts[(IMAGES[CORE], "06003D2C", "enter")]
    require(digits > 0, "ParserHelpers.IsDigit")
    body(CORE, "06003D2C", digits)
    count(CORE, "06001310", "service", 15)
    if direct:
        body(CORE, "06002B4E", 12)
        body(CORE, "06003D2F", 15, 15)
        body(CORE, "0600249D", 15, 15)
        body(CORE, "06002052", 15)
        count(CORE, "0600249D", "throw", 15)
        count(CORE, "06008384", "service", 35)
        count(CORE, "06008362", "service", 5)
    else:
        for token in ("0600004C", "0600004A", "0600004D"):
            body(JSON, token, 5)
        for token in ("0600019E", "0600017F"):
            body(JSON, token, 15, 15)
            count(JSON, token, "throw", 15)
        setters = Counter((r[1], r[5]) for r in native if r[2:4] == ["10089", "00000020"])
        require(setters == {("IL_00C0", "0600019E"): 15, ("IL_000C", "0600017B"): 15}, "Exception.Source")


def inspect(hosts, runtime, out, direct):
    owner = "Utf8IntegralCases" if direct else "JsonIntegralCases"
    groups = ("Decimal", "Formats", "Number", "Hex", "Bad") if direct else ("Read", "Try", "Format", "Token")
    names = tuple(group + key for key in METHODS for group in groups)
    source = Path(__file__).resolve().parents[1] / "coverage/cases" / (owner + ".cs")
    images = tuple(runtime / file for file in IMAGES)
    if direct:
        images = images[:3]
    out.mkdir(parents=True)
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", names, owner=owner, sources=(source,))

    def run(label, files, selected=names, *, answers=None, error="", changed=""):
        raw, calls = run_probe(hosts, dll, files, label, selected, values, answers,
                               5 if error else 0, error, owner=owner)
        native, events = rows(raw, 6), rows(calls, 9)
        if error:
            require(not native and not events, label)
        elif changed:
            variant_file = next(path for path in files if path.parent.name == label)
            locations = [row[5] for row in events if row[6] == changed and row[8] == "enter"]
            require(locations == [digest(variant_file)] * 5, label)
        else:
            check_sites(owner, digest(dll), members, events, direct)
            check_graph(native, events, direct)
        print(f"PASS {owner} {label} rows/host={5 * len(selected)} rejected={bool(error)}", flush=True)

    run("complete", images)
    selected = tuple(groups[0] + key for key in METHODS)
    missing = tuple(f for f in images if f.name != MEMORY)
    run("missing-memory", missing, selected,
        error="unbound external method" if direct else "assembly: missing identity")
    run("missing-core", images[1:], selected, error="assembly: missing identity")
    if direct:
        # Return one consumed byte for successful Int64 prefixes.
        success = "04075403090661065955172a04165403166a55162a"
        changed = variant(out, "consumed", images, CORE, success, 1, 0x17)
        run("consumed", changed, ("DecimalInt64",), changed="06003D4A",
            answers=[913, 2767, 913, -2147483210, -2147483348])
        for label, pattern, index, byte in (
                ("signedness", "052d09020304284a3d00062a", 7, 0x56),
                ("closure", "04285e3d00062a020304281a0a002b2a", 11, 0x1e),
                ("reinterpret", "0328180a002b020328190a002b04285e3d00062a", 9, 0x16)):
            files = variant(out, label, images, CORE, pattern, index, byte)
            run(label, files, ("HexInt64",), error="invalid parser dependency")
    else:
        # Select the UInt64 resource in the Int64 format error path.
        get = "021200281a0400062d061a289e010006062a"
        changed = variant(out, "message", images, JSON, get, 10, 0x1e)
        run("message", changed, ("FormatInt64",), answers=values["FormatUInt64"], changed="060003FB")
        # Negate only successful returns. The out destination must still carry the parsed value.
        core = "031200120116280f01000a2c0f0f01280100000a073305020655172a02166a55162a"
        changed = variant(out, "return", images, JSON, core, 26, 0x16)
        run("return", changed, ("TryUInt64",), answers=[171, 33, 171, -2147483477, 171], changed="06000421")
        attempt = "28840300060b1201281600002b288d00000a0a0306281b0400062a"
        for label, pattern, index, byte, token, il in (
                ("attempt", get, 4, 0x20, "060003FB", "0003"),
                ("core", attempt, -5, 0x21, "0600041A", "003A"),
                ("forward", core, 7, 0x0e, "06000421", "0006")):
            files = variant(out, label, images, JSON, pattern, index, byte)
            method = "ReadUInt64" if label == "forward" else "ReadInt64"
            run(label, files, (method,), error=f"0x{token} IL_{il}: unsupported JSON reader call")
    run("restored", images)


def main():
    parser = argparse.ArgumentParser()
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    for direct, folder in ((False, "reader"), (True, "parser")):
        inspect(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve() / folder, direct)


if __name__ == "__main__":
    main()
