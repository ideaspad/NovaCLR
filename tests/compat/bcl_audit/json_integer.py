"""TASK-047. Cross-check the managed JSON Int32 and independent UTF-8 parser graphs.

python -B tests/compat/bcl_audit/json_integer.py --hosts NEW --runtime FX --out NEW_DIR
NEW contains priority_plain.exe and bcl_audit_host.exe. FX is the Windows x64
Microsoft.NETCore.App/10.0.14 directory. Only NovaCLR loads diagnostic copies.
"""
import argparse
from collections import Counter
from pathlib import Path

from json_getters import CORE, IMAGES, JSON, MEMORY, digest, prepare_probe, require, run_probe


JSON_CASES = ("IntegerValue", "TryInteger", "TryPartial", "IntegerFormat", "WrongInteger")
PARSER_CASES = ("Prefix", "DecimalFormats", "Number", "Hexadecimal", "BadFormat", "Alias",
                "Empty", "StackSource", "Slice")
READER = "System.Text.Json.Utf8JsonReader::"
PARSER = "System.Buffers.Text.Utf8Parser::"
GET = "060003F9"
TRY = "06000418"
PARSE = "06003D45"


def rows(path, width):
    result = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == width for row in result), path)
    return result


def check_sites(owner, source, members, events):
    expected = Counter()
    for line in members:
        case, caller, offset, member, token, label = line.split("\t")
        if label == ".ctor":
            continue
        parser = owner == "Utf8IntegerCases"
        require(token == (PARSE if parser else GET if label == "GetInt32" else TRY), line)
        require(member.startswith("0A") and caller.startswith("06"), line)
        destination = IMAGES[CORE if parser else JSON]
        edge = (owner + "::" + case, source, caller, offset, member, destination,
                token, (PARSER if parser else READER) + label)
        expected[edge] += (2 if token == GET else 3) if case == "WrongInteger" else 5
    actual = Counter(tuple(r[:8]) for r in events if r[1] == source and r[6] in (GET, TRY, PARSE)
                     and r[8] == "enter")
    require(expected and expected == actual, f"{owner} missing or incorrect public call sites")


def check_graph(native, events, direct):
    require(all(r[3] == "00000007" for r in native if r[2] == "1011F"), "legacy JSON binding")
    require(not any(r[2].startswith("1") and r[3] == "0000080E" for r in native), "legacy UTF-8 binding")
    counts = Counter((r[5], r[6], r[8]) for r in events)

    def count(image, token, event, expected):
        actual = counts[(IMAGES[image], token, event)]
        require(actual == expected, (token, event, expected, actual))

    def body(image, token, entered, returned, unwound=0):
        for event, expected in (("enter", entered), ("return", returned),
                                ("unwind", unwound), ("service", 0)):
            count(image, token, event, expected)

    body(CORE, PARSE, 45 if direct else 20, 40 if direct else 20, 5 if direct else 0)
    body(CORE, "06003D49", 27 if direct else 20, 27 if direct else 20)
    body(CORE, "06003D4D", 5 if direct else 0, 5 if direct else 0)
    body(CORE, "06003D5D", 8 if direct else 0, 8 if direct else 0)
    digits = counts[(IMAGES[CORE], "06003D2C", "enter")]
    require(digits > 0, "ParserHelpers.IsDigit")
    body(CORE, "06003D2C", digits, digits)
    count(CORE, "06001310", "service", 5)
    if direct:
        # Two empty X inputs return before the lookup table is read.
        body(CORE, "06002B4E", 6, 6)
        body(CORE, "06003D2F", 5, 0, 5)
        body(CORE, "0600249D", 5, 0, 5)
        body(CORE, "06002052", 5, 5)
        count(CORE, "0600249D", "throw", 5)
        count(CORE, "06008384", "service", 18)
        count(CORE, "06008362", "service", 8)
        return

    body(JSON, GET, 12, 5, 7)
    body(JSON, TRY, 25, 20, 5)
    body(JSON, "06000419", 20, 20)
    body(JSON, "0600019E", 5, 0, 5)
    body(JSON, "0600017F", 5, 0, 5)
    body(JSON, "06000049", 5, 5)
    count(JSON, "0600019E", "throw", 5)
    count(JSON, "0600017F", "throw", 5)
    bridges = [r for r in events if r[8] == "enter" and r[6] == PARSE]
    require(all(r[1:8] == [IMAGES[JSON], "06000419", "IL_0006", "0A0000B4", IMAGES[CORE], PARSE,
                           PARSER + "TryParse"] for r in bridges), "wrong forwarded parser")
    require(sum(r[2] == "06000419" and r[6] == "06001CDA" and r[8] == "enter"
                for r in events) == 16, "GetInt32 full-consumption check")
    setters = Counter((r[1], r[5]) for r in native if r[2:4] == ["10089", "00000020"])
    require(setters == {("IL_00C0", "0600019E"): 5, ("IL_000C", "0600017B"): 5}, "Exception.Source")


def variant(out, label, images, base, pattern, index, value):
    source = next(path for path in images if path.name == base)
    original = source.read_bytes()
    needle = bytes.fromhex(pattern)
    require(original.count(needle) == 1 and needle[index] != value, label)
    replacement = bytearray(needle)
    replacement[index] = value
    path = out / label / base
    path.parent.mkdir()
    path.write_bytes(original.replace(needle, replacement))
    return tuple(path if image == source else image for image in images)


def inspect(hosts, runtime, out, direct):
    names = PARSER_CASES if direct else JSON_CASES
    owner = "Utf8IntegerCases" if direct else "JsonIntegerCases"
    case = Path(__file__).resolve().parents[1] / "coverage/cases" / (owner + ".cs")
    images = tuple(runtime / file for file in IMAGES)
    if direct:
        images = images[:3]
    out.mkdir(parents=True)
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", names, owner=owner, sources=(case,))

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
            check_sites(owner, digest(dll), members, events)
            check_graph(native, events, direct)
        print(f"PASS {owner} {label} rows/host={5 * len(selected)} rejected={bool(error)}", flush=True)

    run("complete", images)
    run("missing-facade", images[:-1], error="unbound external method")
    run("missing-core", images[1:], error="assembly: missing identity")
    if direct:
        # A changed read of the digit accumulator returns the sign only.
        success = "287502000a47282c3d00062c08041654031654162a0407540309065a54172a"
        modified = variant(out, "sign-only", images, CORE, success, -6, 0x17)
        run("sign-only", modified, ("Prefix",), answers=[100, 12341, 12266, 12274, 12348], changed="06003D49")
        wrong = variant(out, "wrong-parser", images, CORE, "052d0902030428493d00062a", 7, 0x55)
        run("wrong-parser", wrong, ("Prefix",), error="invalid parser dependency")
    else:
        run("missing-memory", tuple(f for f in images if f.name != MEMORY), error="assembly: missing identity")
        get = "02120028180400062d0619289e010006062a"
        core = "03120012011628b400000a2c0f0f01280100000a073305020654172a021654162a"
        attempt = "28840300060b1201281600002b288d00000a0a030628190400062a"
        run("getter-result", variant(out, "getter-result", images, JSON, get, -2, 0x1d),
            ("IntegerValue",), answers=[7] * 5, changed=GET)
        run("core-result", variant(out, "core-result", images, JSON, core, 24, 0x19),
            ("IntegerValue",), answers=[3] * 5, changed="06000419")
        for label, pattern, offset, replacement, token, il in (
                ("parser-ref", core, 7, 0xb5, "06000419", "0006"),
                ("wrong-core", attempt, -5, 0x1b, TRY, "003A"),
                ("wrong-sequence", attempt, 9, 0x17, TRY, "0025")):
            files = variant(out, label, images, JSON, pattern, offset, replacement)
            run(label, files, ("TryInteger",), error=f"0x{token} IL_{il}: unsupported JSON reader call")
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
