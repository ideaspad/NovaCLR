"""TASK-047. Audit byte text comparisons, copies and JsonReaderState continuation.

python -B tests/compat/bcl_audit/json_escaped.py --hosts NEW --runtime FX --out NEW_DIR
NEW contains priority_plain.exe and bcl_audit_host.exe. FX points to the Windows x64
Microsoft.NETCore.App/10.0.14 folder. Only NovaCLR loads diagnostic image copies.
The two unsupported copy states have reference rows but do not count as matches.
"""
import argparse
from collections import Counter
from pathlib import Path

from json_getters import CORE, IMAGES, JSON, digest, prepare_probe, require, run_probe
from json_integer import READER, rows, variant


ESCAPED = ("Prefix", "PrefixFailure", "InvalidSuffix", "ResumeBeforeRead", "SplitProperty", "SplitValue")
COPIES = ("ManagedCopy", "StackCopy", "WrongToken", "ResumeProperty", "ResumeBeforeRead", "ShortCopy")
UNSUPPORTED = {
    "StaleEscaped": "JSON copy requires a current escaped span",
    "ShortEscaped": "unsupported partial JSON unescape destination",
}
TEXT, COPY = "0600038F", "060003EB"
ESCAPE, SUFFIX, COPY_VALUE = "06000394", "06000356", "060003EC"


def check_sites(owner, source, members, events, copying):
    token, label = (COPY, "CopyString") if copying else (TEXT, "ValueTextEquals")
    expected = Counter()
    for line in members:
        name, caller, offset, member, target, method = line.split("\t")
        if method == ".ctor" or name in UNSUPPORTED:
            continue
        require(caller.startswith("06") and member.startswith("0A") and target == token and method == label, line)
        key = (owner + "::" + name, source, caller, offset, member, IMAGES[JSON], target, READER + method)
        expected[key] += 5
    actual = Counter(tuple(row[:8]) for row in events if row[6] == token and row[8] == "enter")
    require(len(expected) == 6 and expected == actual, "unexpected public method or overload")


def check_graph(native, events, copying):
    counts = Counter((row[5], row[6], row[8]) for row in events)

    def body(image, token, entered, unwound=0):
        for event, expected in (("enter", entered), ("return", entered - unwound),
                                ("unwind", unwound), ("service", 0)):
            require(counts[IMAGES[image], token, event] == expected, (token, event, expected))

    body(JSON, "06000387", 10 if copying else 15)
    if copying:
        body(JSON, COPY, 30, 10)
        body(JSON, "06000181", 5, 5)
        body(JSON, "06000187", 5)
        body(JSON, "0600017B", 5)
        require(counts[IMAGES[JSON], "06000181", "throw"] == 5, "wrong copy diagnostic")
        caller, il, leaf, operation, count = COPY, "IL_0025", COPY_VALUE, "00000018", 25
        caller_name, leaf_name = READER + "CopyString", READER + "CopyValue"
    else:
        for token in (TEXT, "06000391", ESCAPE):
            body(JSON, token, 30, 7)
        body(CORE, "060019A6", 25)
        body(CORE, "060019CC", 23)
        body(CORE, "06001CEA", 25, 2)
        body(CORE, "06001CE9", 40)
        for offset, operand, token, count in (
                ("002E", "2B000029", "060019A6", 25), ("0039", "0A00009A", "06001CEA", 25),
                ("003E", "2B00002A", "060019CC", 23), ("004A", "0A00009B", "06001CE9", 20),
                ("0052", "0A00009B", "06001CE9", 20)):
            key = [IMAGES[JSON], ESCAPE, "IL_" + offset, operand, IMAGES[CORE], token]
            require(sum(row[1:7] == key and row[8] == "enter" for row in events) == count, key)
        caller, il, leaf, operation, count = ESCAPE, "IL_0057", SUFFIX, "00000016", 20
        caller_name = READER + "UnescapeAndCompare"
        leaf_name = "System.Text.Json.JsonReaderHelper::UnescapeAndCompare"
    require(not any(row[6] == "06000393" for row in events), "unexpected sequence comparison")
    service = [row for row in events if row[6] in (SUFFIX, COPY_VALUE)]
    expected = [IMAGES[JSON], caller, il, leaf, IMAGES[JSON], leaf, leaf_name, "service"]
    require(len(service) == count and all(row[1:] == expected for row in service), "wrong indexed leaf")
    old = [row for row in native if row[2] == "1011F" and row[3] != "00000007"]
    require(old == [[caller_name, il, "1011F", operation, row[0], caller] for row in service],
            "native reader site escaped its leaf")
    rejected = ("PrefixFailure", "ResumeBeforeRead")
    if not copying:
        require(not any(row[0].split("::")[-1] in rejected for row in service), "decoded rejected token")


def inspect(hosts, runtime, out, copying):
    names = COPIES if copying else ESCAPED
    owner = "JsonCopyCases" if copying else "JsonEscapedCases"
    source = Path(__file__).resolve().parents[1] / "coverage/cases" / (owner + ".cs")
    images = tuple(runtime / file for file in IMAGES)
    out.mkdir(parents=True)
    inventory = names + tuple(UNSUPPORTED) if copying else names
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", inventory, owner=owner, sources=(source,))

    def run(label, files, selected=names, *, answers=None, changed="", status=0, error="", boundary=False):
        raw, calls = run_probe(hosts, dll, files, label, selected, values, answers, status, error, owner=owner)
        native, events = rows(raw, 6), rows(calls, 9)
        if boundary:
            require(sum(row[6] == COPY and row[8] == "enter" for row in events) == 5, label)
            require(sum(row[2:7] == [COPY, "IL_0025", COPY_VALUE, IMAGES[JSON], COPY_VALUE] and
                        row[8] == "service" for row in events) == 5, label)
            require(not any(row[2:4] == ["1011F", "00000018"] for row in native), label)
        elif status:
            require(not native and not events, label)
        elif changed:
            actual = [row[5] for row in events if row[6] == changed and row[8] == "enter"]
            require(actual == [digest(files[-1])] * 5, label)
        else:
            check_sites(owner, digest(dll), members, events, copying)
            check_graph(native, events, copying)
        print(f"PASS {owner} {label} rows/host={5 * len(selected)} expected_status={status}", flush=True)

    run("complete", images)
    if copying:
        for name, diagnostic in UNSUPPORTED.items():
            run(name, images, (name,), status=5, error="0x060003EB IL_0025: " + diagnostic, boundary=True)
        # Change only the enum value boxed by the diagnostic factory.
        factory = "2834000006038c3300000202280f000006287b0100062a"
        changed = variant(out, "number", images, JSON, factory, 5, 0x1e)
        run("number", changed, ("WrongToken",), answers=[values["WrongToken"][3]] * 5, changed="06000187")
        entry = "027bb20000040a061b2e04061d3304170b2b02160b072d0b027bb20000042881010006020328ec0300062a"
        for label, index, value, offset, reason in (
                ("char-copy", 0x26, 0xee, "0025", "unsupported external method signature"),
                ("wrong-error", 0x1f, 0x80, "001E", "unsupported JSON reader call")):
            files = variant(out, label, images, JSON, entry, index, value)
            run(label, files, ("ManagedCopy",), status=5, error=f"0x{COPY} IL_{offset}: {reason}")
    else:
        helper = ("0228770300060a1200280100000a0f01280100000a32121200280100000a1c5b0f01280100000a3102162a"
                  "061f5c282900002b0b0312001607289a00000a282a00002b2d02162a120007289b00000a0f0107289b00000a28560300062a")
        # Change one false return at a time. No invalid surrogate should be decoded.
        for label, index, expected in (("length", 0x29, [3, 3, 4, 4, 4]), ("prefix", 0x45, [4, 4, 3, 3, 3])):
            files = variant(out, label, images, JSON, helper, index, 0x17)
            run(label, files, ("PrefixFailure",), answers=expected, changed=ESCAPE)
        for label, index, value, offset, status, reason in (
                ("index", 0x2f, 0x18, "002E", 5, "invalid JSON span comparison"),
                ("starts-with", 0x3f, 0x18, "003E", 5, "invalid JSON span comparison"),
                ("suffix", 0x58, 0x57, "0057", 5, "unsupported external method signature"),
                ("slice", 0x3a, 0x9b, "0039", 3, "operand type mismatch"),
                ("origin", 0x34, 0x06, "003E", 3, "invalid JSON comparison span origin")):
            files = variant(out, label, images, JSON, helper, index, value)
            run(label, files, ("Prefix",), status=status, error=f"0x{ESCAPE} IL_{offset}: {reason}")
    require(digest(images[-1]) == IMAGES[JSON], "framework input changed")
    run("restored", images)


def main():
    parser = argparse.ArgumentParser()
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    for copying, folder in ((False, "compare"), (True, "copy")):
        inspect(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve() / folder, copying)


if __name__ == "__main__":
    main()
