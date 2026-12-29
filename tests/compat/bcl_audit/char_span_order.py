"""TASK-032. Differential and trace checks for ordinal comparisons on UTF-16 slices."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, digest
from external_cases import build
from migration import require
from scalar_cases import framework
import span_order_cases
from span_order_cases import METHODS, ORACLE
from string_char_edges import invoke as raw_invoke, patch
from string_span_transfer import MEMORY, invoke, read

CASES = ("Compare", "Equal", "Edges", "Mutable", "Alias", "Empty", "Short", "Recover",
         "Search", "Single", "Find", "FindArray", "NegativeLength")
# Direct call counts across the five inputs, including comparisons after a caught range failure.
CALLS = {
    "SequenceCompareTo": 29, "SequenceEqual": 31, "StartsWith": 20, "EndsWith": 20,
    "IndexOf": 5, "LastIndexOf": 5, "Contains": 5, "Count": 5, "IndexOfPair": 10,
    "LastIndexOfPair": 10, "StartsWithOne": 5, "EndsWithOne": 5,
}
EXT = "System.MemoryExtensions::"
SERVICES = {key: "System.Runtime." + name for key, name in span_order_cases.SERVICES.items()}
SERVICES["06002E19"] = "System.Numerics.Vector::get_IsHardwareAccelerated"
SLICES = {"06001CEA": "System.ReadOnlySpan`1::Slice", "06001CE9": "System.ReadOnlySpan`1::Slice",
          "06001E8C": "System.Span`1::Slice"}


def evidence(caller, dispatch, events, sites=None):
    client = digest(caller)
    direct = sites is not None
    roots = {METHODS[key][int(direct)]: (EXT + key.removesuffix("Pair").removesuffix("One"), 5 if direct else count)
             for key, count in CALLS.items() if METHODS[key][int(direct)]}
    slices = {"06001E8C": 50} if direct else {"06001E8C": 25, "06001CEA": 24, "06001CE9": 5}
    roots.update({token: (SLICES[token], count) for token, count in slices.items()})
    stack, edges, targets = [], [], []
    counts = Counter()
    for row in events:
        entry, source, parent, site, operand, image, token, name, action = row
        if not stack and (source != client or token not in roots):
            continue
        require(image == CORE and entry.startswith("Entry::" if direct else "CharSpanOrder::"),
                "wrong module or caller")
        if action == "enter":
            if stack:
                require(source == CORE and parent == stack[-1][6], "wrong nested owner")
            else:
                require(name == roots[token][0] and operand.startswith("0A" if token in slices else "2B"),
                        "wrong span overload")
            stack.append(row)
        elif action in ("return", "unwind"):
            require(stack and stack[-1][:-1] == row[:-1], "unmatched frame exit")
        else:
            require(stack and action in ("throw", "service") and source == CORE and parent == stack[-1][6],
                    "unmatched throw or service")
        if action == "service" and stack[0][6] not in slices:
            require(SERVICES.get(token) == name, "unexpected span service")
        counts[stack[0][6], token, action] += 1
        if action in ("return", "unwind"):
            stack.pop()
            if not stack:
                edges.append((entry, parent, site, operand, token, "20000" if action == "return" else "20001"))
    require(not stack, "unfinished span frame")
    for i, (name, site, code, token, entry, parent) in enumerate(dispatch):
        require(code != "10094", "legacy character span dispatch")
        if name not in SLICES.values() and (not name.startswith(EXT) or name == EXT + "AsSpan"):
            continue
        require(i and token in roots and name == roots[token][0], "wrong target")
        source, offset, op, operand, owner, method = dispatch[i-1]
        require((source, offset, op, owner, method) == (entry, site, "28", entry, parent),
                "dispatch without a matching call")
        targets.append((entry, parent, site, operand, token, code))
    require(edges == targets, "dispatch and managed events differ")
    for root, (_, count) in roots.items():
        errors = 3 if not direct and root in ("06001CEA", "06001E8C") else 0
        require(counts[root, root, "enter"] == count and counts[root, root, "unwind"] == errors and
                counts[root, "0600244A", "throw"] == counts[root, "0600244A", "unwind"] == errors,
                root + " wrong call or boundary behavior")
    if direct:
        emitted = [("Entry::" + name, parent, site, operand, target, "20000")
                   for name, parent, site, operand, target, *_ in sites for _ in range(5)]
        require([edge for edge in edges if edge[4] not in slices] == emitted, "direct writable calls differ")
        for key, (readonly, writable_token) in METHODS.items():
            if writable_token:
                require(counts[writable_token, readonly, "enter"] == 5, key + " missing writable forwarding")
    # Require the selected character helper, its scalar tail and the short-span path.
    for key, token, action, ordinary, writable_count in (
        ("SequenceCompareTo", "06001EB0", "enter", 29, 5),
        ("SequenceCompareTo", "06000E1F", "enter", 15, 2),
        ("SequenceCompareTo", "06008379", "service", 70, 12),
        ("SequenceCompareTo", "06002E19", "service", 13, 3),
        ("SequenceEqual", "06001E9E", "enter", 24, 3),
        ("StartsWith", "06001E9E", "enter", 17, 5),
        ("EndsWith", "06001E9E", "enter", 17, 5),
        ("IndexOfPair", "06001EAE", "enter", 10, 5),
        ("IndexOfPair", "06001ED4", "enter", 3, 1),
        ("IndexOfPair", "06001ED5", "enter", 7, 3),
        ("LastIndexOfPair", "06001EAF", "enter", 10, 5),
    ):
        root = METHODS[key][int(direct)]
        require(counts[root, token, action] == (writable_count if direct else ordinary), key + " " + token)


def writable(out):
    # C# 14 normally binds the read-only overload even for a writable first argument.
    # Reuse the audited caller emitter and resolve the amended image on .NET independently.
    assembly = "CharSpanWritable"
    code = ["using System;", "public static class Entry {"]
    names = {}
    for operation, (_, target) in METHODS.items():
        if not target:
            continue
        name = "Write" + operation
        names[name] = target
        member = operation.removesuffix("Pair")
        second = "value" if operation in ("IndexOf", "LastIndexOf", "Count", "Contains") else "right"
        call = f"MemoryExtensions.{member}<char>(left, {second})"
        if member in ("Contains", "StartsWith", "EndsWith", "SequenceEqual"):
            call += " ? 1 : 0"
        code.append(f"    public static int {name}(int x) {{")
        code.append(r"""
        Span<char> all = "[A\0\ud800\uffff\0Y]".ToCharArray();
        var left = all.Slice(1, 6);
        var right = "XA\0\ud800\uffff\0YZ".AsSpan(1, x == -1 ? 0 : x == 1 ? 1 : 6);
        char value = (char)x;
        if (x < 0) left[2] = value;
        GC.Collect();
""")
        code.append("        return " + call + ";\n    }")
    code.append(ORACLE)
    code.append("        if (args.Length > 0) { OrderFixture.Emitter.Emit(args[0]); return; }")
    code.extend(f'        Row("{name}", {name});' for name in names)
    code.extend(["    }", "}", Path(span_order_cases.__file__).with_name("SpanOrderIL.cs").read_text(encoding="utf-8")])
    original = build(out / "writable", assembly, "\n".join(code), "<OutputType>Exe</OutputType>" + PROJECT)
    caller = out / "DirectSpan.dll"
    dotnet = ["dotnet", "exec", "--fx-version", "10.0.14"]
    subprocess.run([*dotnet, original, caller], check=True, timeout=120)
    oracle = subprocess.run([*dotnet, "--runtimeconfig", original.with_suffix(".runtimeconfig.json"), caller],
                            check=True, capture_output=True, timeout=120)
    (out / "writable.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    rows = [["Entry", *row] for row in read(out / "writable.tsv")]
    sites = read(out / "sites.tsv")
    require([r[1] for r in rows] == list(names) == [s[0] for s in sites] and
            all(len(r) == 7 for r in rows), "incomplete writable caller")
    for name, parent, offset, raw, token, member, elem, body in sites:
        at = int(offset[3:], 16)
        require(token == names[name] and member == name[5:].removesuffix("Pair") and elem == "Char" and
                bytes.fromhex(body)[at:at+5] == b"\x28" + int(raw, 16).to_bytes(4, "little"), "writable site drift")
    return caller, rows, sites


def rejected(hosts, out, images, caller, row):
    facade, core, memory = images
    one = out / "comparison.tsv"
    one.write_text("\t".join(row) + "\n", encoding="ascii")
    for label, chosen, change in (
        ("missing-core", [facade, memory], None),
        ("missing-runtime", [core, memory], None),
        ("missing-memory", [core, facade], None),
        ("duplicate-memory", images + [memory], None),
        ("wrong-memory", images, ("08CC7B13FFCD2DDD51", 8, 0x50)),
        ("wrong-result", images, ("1010010208151139011E00151139011E00", 4, 2)),
        ("wrong-type", images, ("030A0103", 3, 7)),
    ):
        subject = patch(out, label, caller, *change) if change else caller
        status, stdout, stderr, logs = raw_invoke(hosts, out, subject, chosen, label, one)
        expected = 3 if label == "wrong-type" else 5
        require(status == 1 and b"PASS " not in stdout and stderr.count(b"CharSpanOrder::Compare input=") == 5 and
                stderr.count(f"actual=-2147483648 status={expected}".encode()) == 5 and
                all(path.stat().st_size == 0 for path in logs), label + " failed before-execution rejection")
        if label in ("wrong-result", "wrong-type", "missing-memory"):
            require(stderr.count(b"0x06000002 IL_002D:") == 5, label + " wrong failure site")


def verify(hosts, runtime, out):
    facade, core = framework(runtime)
    memory = runtime / "System.Memory.dll"
    require(digest(memory) == MEMORY, "unexpected System.Memory")
    images = [facade, core, memory]
    out.mkdir(parents=True)
    source = Path(__file__).with_name("CharSpanOrder.cs.in").read_text(encoding="utf-8")
    caller = build(out / "client", "CharSpanOrder", source, "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=120)
    (out / "oracle.tsv").write_bytes(oracle)
    rows = read(out / "oracle.tsv")
    require(tuple(r[1] for r in rows) == CASES and
            all(r[0] == "CharSpanOrder" and len(r) == 7 for r in rows), "incomplete C# oracle")
    traces = invoke(hosts, images, caller, out, "linked", rows)
    evidence(caller, *traces)
    direct, direct_rows, sites = writable(out)
    direct_traces = invoke(hosts, images, direct, out, "direct", direct_rows)
    evidence(direct, *direct_traces, sites)
    rejected(hosts, out, images, caller, rows[0])
    require(invoke(hosts, images[::-1], caller, out, "restored", rows) == traces, "stale binding or order change")
    require(invoke(hosts, images[::-1], direct, out, "reverse", direct_rows) == direct_traces,
            "writable binding changed")
    print("PASS CharSpanOrder 65 C# rows and 50 direct writable rows per host, six range faults, seven rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
