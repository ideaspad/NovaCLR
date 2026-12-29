"""TASK-047. Check the ReadOnlySpan<byte> ValueTextEquals path on single-segment readers.

python -B tests/compat/bcl_audit/json_text.py --hosts NEW --runtime FX --out NEW_DIR
NEW contains priority_plain.exe and bcl_audit_host.exe. FX points to the Windows x64
Microsoft.NETCore.App/10.0.14 directory. Only NovaCLR loads the local diagnostic copies.
"""
import argparse
from collections import Counter
from pathlib import Path

from json_getters import CORE, IMAGES, JSON, MEMORY, digest, prepare_probe, require, run_probe
from json_integer import READER, rows, variant


OWNER = "JsonTextCases"
NAMES = ("Equality", "Mismatch", "Property", "Escaped", "TokenError", "StackSlice", "Aliased", "EscapedStack")
ROOT = "0600038F"
HELPER = "06000391"
CORE_EQUAL = "060019C6"
NATIVE = "1011F"


def check_graph(source, members, native, events):
    expected = Counter()
    for line in members:
        name, caller, offset, member, token, label = line.split("\t")
        if label == ".ctor":
            continue
        require(member.startswith("0A") and caller.startswith("06") and token == ROOT and label == "ValueTextEquals", line)
        edge = (OWNER + "::" + name, source, caller, offset, member, IMAGES[JSON], token, READER + label)
        expected[edge + ("enter",)] += 5
        expected[edge + ("unwind" if name == "TokenError" else "return",)] += 5
    actual = Counter(tuple(row) for row in events if row[6] == ROOT)
    require(len(expected) == 2 * len(NAMES) and expected == actual, "wrong public member or result")
    counts = Counter((row[5], row[6], row[8]) for row in events)

    def body(image, token, entered, unwound=0):
        for event, expected in (("enter", entered), ("return", entered - unwound),
                                ("unwind", unwound), ("service", 0)):
            require(counts[IMAGES[image], token, event] == expected, (token, event))

    body(JSON, "06000396", 40)
    body(JSON, HELPER, 35)
    body(JSON, "06000183", 5, 5)
    for token in ("06000188", "06000057", "0600017B"):
        body(JSON, token, 5)
    require(counts[IMAGES[JSON], "06000183", "throw"] == 5 and
            counts[IMAGES[JSON], "0600000E", "service"] == 5, "comparison diagnostic")
    writes = [row for row in native if row[2:4] == ["10089", "00000020"]]
    require(len(writes) == 5 and all(row[1] == "IL_000C" and row[5] == "0600017B" for row in writes),
            "Rethrowable source")
    body(CORE, CORE_EQUAL, 25)
    # 23 equal-length pairs and 10 escaped prefixes reach SpanHelpers.
    body(CORE, "06001E9E", 33)
    body(CORE, "060019A6", 10)
    body(CORE, "060019CC", 10)
    body(JSON, "06000394", 10)
    bridges = [row for row in events if row[6] == CORE_EQUAL and row[8] == "enter"]
    require(all(row[1:8] == [IMAGES[JSON], HELPER, "IL_0027", "2B000018", IMAGES[CORE],
                             CORE_EQUAL, "System.MemoryExtensions::SequenceEqual"] for row in bridges),
            "wrong byte comparison edge")
    require(not any(row[6] == "06000393" for row in events), "unexpected sequence access")
    # The reader now runs the prefix comparison. Only the two suffixes
    # reach the retained indexed service.
    roots = [OWNER + "::" + name for name in ("Escaped", "EscapedStack") for _ in range(5)]
    escaped = [row for row in events if row[6] == "06000356"]
    require(escaped == [[root, IMAGES[JSON], "06000394", "IL_0057", "06000356", IMAGES[JSON],
                         "06000356", "System.Text.Json.JsonReaderHelper::UnescapeAndCompare", "service"]
                        for root in roots],
            "incorrect escaped comparison attribution")
    legacy = [row for row in native if row[2] == NATIVE and row[3] != "00000007"]
    require(legacy == [[READER + "UnescapeAndCompare", "IL_0057", NATIVE, "00000016", root, "06000394"]
                       for root in roots], "unexpected native reader binding")


def inspect(hosts, runtime, out):
    source = Path(__file__).resolve().parents[1] / "coverage/cases" / (OWNER + ".cs")
    images = tuple(runtime / file for file in IMAGES)
    out.mkdir(parents=True)
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", NAMES, owner=OWNER, sources=(source,))

    def run(label, files, names=("Equality",), *, answers=None, error="", status=5):
        raw, calls = run_probe(hosts, dll, files, label, names, values, answers,
                               status if error else 0, error, owner=OWNER)
        native, events = rows(raw, 6), rows(calls, 9)
        if error:
            require(not native and not events, label)
        elif answers is not None:
            entered = [row[5] for row in events if row[6] == "06000396" and row[8] == "enter"]
            require(entered == [digest(files[-1])] * 5, label)
        else:
            check_graph(digest(dll), members, native, events)
        print(f"PASS {OWNER} {label} rows/host={5 * len(names)} rejected={bool(error)}", flush=True)

    run("complete", images, NAMES)
    run("missing-memory", tuple(path for path in images if path.name != MEMORY), error="assembly: missing identity")
    run("missing-core", images[1:], error="assembly: missing identity")
    # Replace the String enum constant with Number in IsTokenTypeString.
    # A numeric token now reaches the byte comparison and fails to equal "name".
    changed = variant(out, "classification", images, JSON, "021b2e05021dfe012a172a", 5, 0x1e)
    answers = values["TokenError"].copy()
    answers[3] = 2
    run("classification", changed, ("TokenError",), answers=answers)
    public = "02287e03000628960300062d0b02287e0300062883010006020328910300062a"
    helper = "02287f0300062c08020328930300062a0228810300062c08020328940300062a03022877030006281800002b2a"
    factory = "2857000006028c33000002280e000006287b0100062a"
    for label, pattern, index, byte, token, offset in (
            ("classification-target", public, 7, 0x95, ROOT, "0006"),
            ("error-target", public, 20, 0x80, ROOT, "0013"),
            ("sequence", helper, 2, 0x81, HELPER, "000A"),
            ("escaped", helper, 18, 0x7f, HELPER, "001A"),
            ("factory", factory, 12, 0x0f, "06000188", "000B")):
        files = variant(out, label, images, JSON, pattern, index, byte)
        run(label, files, error=f"0x{token} IL_{offset}: unsupported JSON reader call")
    changed = variant(out, "comparison", images, JSON, helper, -5, 0x2a)
    run("comparison", changed, error="0x06000391 IL_0027: invalid JSON span comparison")
    # Preserve both parameter types but replace get_ValueSpan with a second
    # copy of the argument. The verifier must enforce the source of each span.
    original, needle = images[-1].read_bytes(), bytes.fromhex(helper)
    require(original.count(needle) == 1, "ambiguous comparison body")
    patch = needle[:33] + bytes.fromhex("030000000000") + needle[39:]
    path = out / "wrong-origin.dll"
    path.write_bytes(original.replace(needle, patch))
    run("wrong-origin", (*images[:-1], path), status=3,
        error="0x06000391 IL_0027: invalid JSON comparison span origin")
    require(digest(images[-1]) == IMAGES[JSON], "framework input changed")
    run("restored", images, NAMES)


def main():
    parser = argparse.ArgumentParser()
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    inspect(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())


if __name__ == "__main__":
    main()
