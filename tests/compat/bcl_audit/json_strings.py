"""TASK-047. Check Utf8JsonReader string, comment and UTF-16 copy calls.

python -B tests/compat/bcl_audit/json_strings.py --hosts NEW --runtime FX --out NEW_DIR
NEW holds priority_plain.exe and bcl_audit_host.exe. FX is the Windows x64
Microsoft.NETCore.App/10.0.14 runtime. Only NovaCLR loads edited diagnostic copies.
Reference results for refused states stay in reference.tsv and do not count as matches.
"""
import argparse
from collections import Counter
from pathlib import Path

from json_getters import IMAGES, JSON, digest, prepare_probe, require, run_probe
from json_integer import READER, rows, variant


STRING, COMMENT, COPY = "060003EA", "060003F0", "060003ED"
CASES = {
    STRING: ("JsonStringCases", "GetString",
             ("Text", "Escapes", "NullOrEmpty", "Property", "WrongToken", "InvalidSurrogate",
              "ResumeBeforeRead", "SplitEscape", "Recovery")),
    COMMENT: ("JsonCommentCases", "GetComment",
              ("Block", "Line", "Empty", "WrongToken", "ResumeBeforeRead", "Recovery")),
    COPY: ("JsonCharCopyCases", "CopyString",
           ("Text", "Escapes", "Property", "WrongToken", "InvalidSurrogate", "ResumeBeforeRead",
            "ShortCopy", "Recovery")),
}
REFUSED = {
    STRING: {"StaleEscaped": ("0056", "JSON string requires a current escaped span")},
    COMMENT: {},
    COPY: {"StaleEscaped": ("0025", "JSON copy requires a current escaped span")},
}
BODIES = {
    STRING: ("02287e0300061f0b3302142a02287e0300061d2e1402287e0300061b2e0b02287e0300062881010006"
             "02287f0300062d080228770300062b130228840300060b1201281600002b288d00000a0a022881030006"
             "2c070628540300062a06285b0300062a"),
    COMMENT: ("02287e0300061c2e0b02287e030006288401000602287f0300062d080228770300062b13"
              "0228840300060a1200281600002b288d00000a285b0300062a"),
    COPY: "027bb20000040a061b2e04061d3304170b2b02160b072d0b027bb20000042881010006020328ee0300062a",
}
# Each change redirects one real call, including the otherwise unused sequence arm.
BAD_CALLS = {
    STRING: (("error", "0024", 0x84), ("sequence", "003A", 0x87),
             ("escaped", "0056", 0x5b), ("plain", "005D", 0x54)),
    COMMENT: (("error", "000F", 0x81), ("sequence", "0025", 0x87), ("plain", "0037", 0x54)),
    COPY: (("error", "001E", 0x84), ("bytes", "0025", 0xec)),
}
HELPER = "System.Text.Json.JsonReaderHelper::"
LEAVES = {
    STRING: (("IL_0056", "06000354", HELPER + "GetUnescapedString", 24),
             ("IL_005D", "0600035B", HELPER + "TranscodeHelper", 19)),
    COMMENT: (("IL_0037", "0600035B", HELPER + "TranscodeHelper", 25),),
    COPY: (("IL_0025", "060003EE", READER + "CopyValue", 45),),
}


def check_sites(token, source, members, events):
    owner, method, names = CASES[token]
    expected = Counter()
    for line in members:
        name, caller, offset, member, target, label = line.split("\t")
        if label == ".ctor" or name in REFUSED[token]:
            continue
        require(caller.startswith("06") and member.startswith("0A") and (target, label) == (token, method), line)
        expected[(owner + "::" + name, source, caller, offset, member, IMAGES[JSON], token, READER + method)] += 5
    actual = Counter(tuple(row[:8]) for row in events if row[6] == token and row[8] == "enter")
    require({k[0] for k in expected} == {owner + "::" + n for n in names} and expected == actual,
            "unexpected public method or overload")


def check_graph(token, native, events):
    image = IMAGES[JSON]
    counts = Counter((row[5], row[6], row[8]) for row in events)

    def body(method, entered, unwound=0):
        for event, expected in (("enter", entered), ("return", entered - unwound),
                                ("unwind", unwound), ("service", 0)):
            require(counts[image, method, event] == expected, (method, event, expected, counts[image, method, event]))

    entered, unwound = {STRING: (55, 20), COMMENT: (35, 10), COPY: (50, 23)}[token]
    body(token, entered, unwound)
    body("06000387", 10 if token == STRING else 5)
    throws = 5 if token == COPY else 10
    body("06000184" if token == COMMENT else "06000181", throws, throws)
    body("06000187", throws)
    body("0600017B", throws)
    if token != COPY:
        n = 43 if token == STRING else 25
        body("0600037F", n)
        body("06000377", n)
        body("0600037E", 148 if token == STRING else 55)
        snapshots = 10 if token == STRING else 5
        direct_escaped = 5 if token == STRING else 0
        body("06000381", snapshots + (n if token == STRING else 0) + direct_escaped)
        require(sum(r[2] == token and r[6] == "06000381" and r[8] == "enter" for r in events)
                == (n if token == STRING else 0), "wrong escape checks")
    require(not any(r[6] in ("06000384", "060003EB", "060003EC") for r in events),
            "unexpected sequence or byte-copy path")
    leaves = [r for r in events if r[6] in ("06000354", "0600035B", "060003EE")]
    expected = Counter({(image, token, il, child, image, child, name, "service"): count
                        for il, child, name, count in LEAVES[token]})
    require(Counter(tuple(row[1:]) for row in leaves) == expected, "incorrect private service calls")
    require(not any(row[0].endswith("::WrongToken") for row in leaves), "decoded a rejected token")
    op = {STRING: "00000013", COMMENT: "00000014", COPY: "00000018"}[token]
    # CommentHandling and Read still have explicit native boundaries.
    actual = [r for r in native if r[2] == "1011F" and r[3] not in ("00000003", "00000007")]
    require(actual == [[READER + CASES[token][1], r[3], "1011F", op, r[0], token] for r in leaves],
            "native operation outside the declared private helper")


def inspect(token, hosts, runtime, out):
    owner, method, names = CASES[token]
    source = Path(__file__).resolve().parents[1] / "coverage/cases" / (owner + ".cs")
    images = tuple(runtime / name for name in IMAGES)
    out.mkdir(parents=True)
    inventory = names + tuple(REFUSED[token])
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", inventory, owner=owner, sources=(source,))

    def run(label, files, selected=names, *, answers=None, changed="", status=0, error=""):
        raw, calls = run_probe(hosts, dll, files, label, selected, values, answers, status, error, owner=owner)
        native, events = rows(raw, 6), rows(calls, 9)
        if label in REFUSED[token]:
            require(sum(r[6] == token and r[8] == "enter" for r in events) == 5, label)
            il, leaf, _, _ = LEAVES[token][0]
            key = [token, il, leaf, IMAGES[JSON], leaf]
            require(sum(r[2:7] == key and r[8] == "service" for r in events) == 5, label)
            require(not any(r[2] == "1011F" and r[3] in ("00000013", "00000014", "00000018")
                            for r in native), label)
        elif status:
            require(not events and not native, label)
        elif changed:
            image = digest(files[-1])
            for target in {token, changed}:
                require([r[5] for r in events if r[6] == target and r[8] == "enter"] == [image] * 5, label)
        else:
            check_sites(token, digest(dll), members, events)
            check_graph(token, native, events)
        print(f"PASS {method} {label} rows/host={5 * len(selected)} expected_status={status}", flush=True)

    run("complete", images)
    for label, (offset, reason) in REFUSED[token].items():
        run(label, images, (label,), status=5, error=f"0x{token} IL_{offset}: {reason}")
    if token == STRING:
        # Redirect the non-null branch to the same ldnull used by the null arm.
        altered = variant(out, "null", images, JSON, BODIES[token], 9, 0)
        run("null", altered, ("NullOrEmpty",), answers=[-1] * 5, changed=token)
    factory = "2834000006038c3300000202280f000006287b0100062a"
    altered = variant(out, "number", images, JSON, factory, 5, 0x1e)
    run("number", altered, ("WrongToken",), answers=[values["WrongToken"][3]] * 5, changed="06000187")
    for label, offset, value in BAD_CALLS[token]:
        files = variant(out, label, images, JSON, BODIES[token], int(offset, 16) + 1, value)
        reason = "unsupported external method signature" if label == "bytes" else "unsupported JSON reader call"
        run(label, files, names[:1], status=5, error=f"0x{token} IL_{offset}: {reason}")
    require(digest(images[-1]) == IMAGES[JSON], "framework input changed")
    run("restored", images)


def inspect_mutable(hosts, runtime, out):
    owner = "JsonMutableCases"
    # Each reader still borrows the same byte array after Read.
    supported = {"String": STRING, "Copy": COPY, "Comment": COMMENT,
                 "InvalidUtf8": STRING, "CopyInvalidUtf8": COPY}
    refused = {"Escaped": STRING, "EscapedCopy": COPY}
    source = Path(__file__).resolve().parents[1] / "coverage/cases" / (owner + ".cs")
    images = tuple(runtime / name for name in IMAGES)
    out.mkdir(parents=True)
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", tuple(supported) + tuple(refused),
                                         owner=owner, sources=(source,))
    raw, calls = run_probe(hosts, dll, images, "complete", supported, values, None, 0, "", owner=owner)
    events = rows(calls, 9)
    sites = set()
    by_case = Counter()
    for line in members:
        name, caller, offset, member, token, method = line.split("\t")
        if method == ".ctor" or name not in supported:
            continue
        require(token == supported[name] and method == CASES[token][1], line)
        sites.add((owner + "::" + name, digest(dll), caller, offset, member,
                   IMAGES[JSON], token, READER + method))
    for row in events:
        if row[8] == "enter" and row[6] in (STRING, COMMENT, COPY):
            key = tuple(row[:8])
            require(key in sites, key)
            by_case[row[0].split("::")[-1]] += 1
    require(by_case == {name: 5 for name in supported}, ("missing mutable input cases", by_case))
    require(not any(r[6] == "06000354" for r in events), "unexpected escaped input")
    require(not any(r[2] == "1011F" and r[3] in ("00000013", "00000014", "00000018") and
                    r[0].startswith(owner) for r in rows(raw, 6)), "unexpected public native path")
    print(f"PASS mutable inputs rows/host={5 * len(supported)}", flush=True)
    for name, token in refused.items():
        il, leaf, _, _ = LEAVES[token][0]
        message = f"0x{token} {il}: JSON escaped text no longer matches its source"
        raw, calls = run_probe(hosts, dll, images, name, (name,), values, None, 5, message, owner=owner)
        native, events = rows(raw, 6), rows(calls, 9)
        require(sum(r[6] == token and r[8] == "enter" for r in events) == 5, name)
        require(sum(r[2:7] == [token, il, leaf, IMAGES[JSON], leaf] and r[8] == "service"
                    for r in events) == 5, name)
        require(not any(r[2] == "1011F" and r[3] in ("00000013", "00000014", "00000018")
                        for r in native), name)
        print(f"PASS {name} rows/host=5 expected_status=5", flush=True)


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    for token in CASES:
        inspect(token, args.hosts.resolve(), args.runtime.resolve(), args.out.resolve() / CASES[token][0])

    inspect_mutable(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve() / "JsonMutableCases")


if __name__ == "__main__":
    main()
