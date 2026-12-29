"""TASK-032. Verify sliced character transfers, aliasing and snapshots against .NET 10."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, digest
from external_cases import build
from migration import require
from scalar_cases import framework
from string_char_edges import invoke as raw_invoke, patch
from string_span_transfer import MEMORY, invoke, read

CASES = ("Slice", "Try", "Short", "Forward", "Backward", "Alias", "Empty", "WritableShort",
         "Recover", "ReadArray", "NullArray", "ReadSnapshot", "WriteSnapshot")
READ = "System.ReadOnlySpan`1::"
WRITE = "System.Span`1::"
SPAN = "System.MemoryExtensions::AsSpan"
# Exact direct MethodDefs, expected entries and exceptional exits for the five inputs.
ROOTS = {
    "0600194D": (SPAN, 20, 0), "06001951": (SPAN, 10, 0),
    "060019D6": (SPAN, 18, 0), "0600194A": (SPAN, 15, 4), "060019D7": (SPAN, 12, 0),
    "06001CDF": (READ + "op_Implicit", 6, 0), "06001E7F": (WRITE + "op_Implicit", 10, 0),
    "06001E89": (WRITE + "op_Implicit", 5, 0),
    "06001CDA": (READ + "get_Length", 14, 0), "06001E7A": (WRITE + "get_Length", 15, 0),
    "06001CDB": (READ + "get_IsEmpty", 5, 0),
    "06001CD9": (READ + "get_Item", 18, 0), "06001E79": (WRITE + "get_Item", 9, 0),
    "06001CEA": (READ + "Slice", 15, 3), "06001E8B": (WRITE + "Slice", 20, 0),
    "06001E8C": (WRITE + "Slice", 20, 0),
    "06001CE5": (READ + "CopyTo", 22, 3), "06001CE6": (READ + "TryCopyTo", 11, 0),
    "06001E86": (WRITE + "CopyTo", 10, 5), "06001E87": (WRITE + "TryCopyTo", 10, 0),
    "06001CEB": (READ + "ToArray", 5, 0), "06001E8D": (WRITE + "ToArray", 5, 0),
}
# A short destination must never reach Memmove, even for a partial write.
MOVES = {"06001CE5": 19, "06001CE6": 9, "06001E86": 5, "06001E87": 5, "06001CEB": 4, "06001E8D": 4}


def evidence(caller, dispatch, events):
    client = digest(caller)
    stack, edges, targets = [], [], []
    counts = Counter()
    for row in events:
        entry, source, parent, site, operand, image, token, name, event = row
        if not stack and (source != client or token not in ROOTS):
            continue
        require(entry.startswith("CharSpanTransfers::") and image == CORE, "wrong caller or CoreLib")
        if event == "enter":
            if stack:
                require(source == CORE and parent == stack[-1][6], "wrong nested caller")
            else:
                generic = token in ("0600194A", "060019D6", "060019D7")
                require(name == ROOTS[token][0] and operand.startswith("2B" if generic else "0A"),
                        "unexpected receiver or overload")
            stack.append(row)
        elif event in ("return", "unwind"):
            require(stack and stack[-1][:-1] == row[:-1], "unmatched frame exit")
        else:
            require(stack and event in ("service", "throw") and source == CORE and parent == stack[-1][6],
                    "wrong service or throw")
        counts[stack[0][6], token, event] += 1
        if event in ("return", "unwind"):
            stack.pop()
            if not stack:
                edges.append((entry, parent, site, operand, token, "20001" if event == "unwind" else "20000"))
    require(not stack, "unclosed transfer")
    for i, (name, site, code, token, entry, parent) in enumerate(dispatch):
        require(code != "10094", "legacy character span dispatch")
        if name != SPAN and not name.startswith((READ, WRITE)):
            continue
        require(i and token in ROOTS and name == ROOTS[token][0], "wrong transfer target")
        source, offset, op, operand, owner, method = dispatch[i - 1]
        require((source, offset, op, owner, method) == (entry, site, "28", entry, parent),
                "unpaired application call")
        targets.append((entry, parent, site, operand, token, code))
    require(edges == targets, "dispatch and managed events differ")
    for root, (_, entries, faults) in ROOTS.items():
        require(counts[root, root, "enter"] == entries and counts[root, root, "unwind"] == faults,
                root + " calls or unwinds")
    for root, moves in MOVES.items():
        throws = ROOTS[root][2]
        require(counts[root, "0600036B", "enter"] == counts[root, "06001EAB", "enter"] == moves,
                root + " Buffer/SpanHelpers.Memmove")
        require(counts[root, "0600244B", "throw"] == counts[root, "0600244B", "unwind"] == throws,
                root + " destination exceptions")
        if root in ("06001CEB", "06001E8D"):
            require(counts[root, "060002BC", "enter"] == 1, root + " empty array identity")
    for root, target, total in (("0600194D", "060009BF", 18), ("06001951", "060009BF", 10),
                                ("06001CDF", "06001CD4", 6), ("06001E7F", "06001E74", 10),
                                ("06001E89", "06001CD8", 5)):
        require(counts[root, target, "enter"] == total, root + " data projection")
    return len(edges)


def verify(hosts, runtime, out):
    facade, core = framework(runtime)
    memory = runtime / "System.Memory.dll"
    require(digest(memory) == MEMORY, "unexpected System.Memory")
    full = [facade, core, memory]
    out.mkdir(parents=True)
    source = Path(__file__).with_name("CharSpanTransfers.cs.in").read_text(encoding="utf-8")
    caller = build(out / "client", "CharSpanTransfers", source, "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=90)
    (out / "oracle.tsv").write_bytes(oracle)
    rows = read(out / "oracle.tsv")
    require(tuple(row[1] for row in rows) == CASES and
            all(len(row) == 7 and row[0] == "CharSpanTransfers" for row in rows), "incomplete oracle")
    traces = invoke(hosts, full, caller, out, "linked", rows)
    count = evidence(caller, *traces)
    # The Runtime facade forwards Span<T> itself. Only the AsSpan extension
    # requires System.Memory, even when the operand is a char array.
    partial, events = invoke(hosts, [facade, core], caller, out, "no-memory", rows)
    require(not any(row[7] == SPAN for row in events), "AsSpan without its facade")
    require([row for row in partial if row[0].startswith((READ, WRITE))] ==
            [row for row in traces[0] if row[0].startswith((READ, WRITE))], "lost Runtime span bindings")
    # Reject a partial or ambiguous dependency set and a wrong Runtime key.
    probes = [rows[0], rows[3], rows[9], rows[11]]
    for label, images in (("no-core", [memory, facade]), ("no-facade", [memory, core]),
                          ("duplicate-core", [memory, facade, core, core])):
        invoke(hosts, images, caller, out, label, probes, rejected=True)
    wrong = patch(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
    invoke(hosts, full, wrong, out, "wrong-key", probes, rejected=True)
    # Char and UInt16 have the same size. The MethodSpec must keep the declared Char.
    altered = patch(out, "wrong-type", caller, "030A0103", 3, 7)
    one = out / "wrong-type.tsv"
    one.write_text("\t".join(rows[0]) + "\n", encoding="ascii")
    status, stdout, stderr, logs = raw_invoke(hosts, out, altered, full, "wrong-type", one)
    require(status == 1 and b"PASS " not in stdout and
            stderr.count(b"actual=-2147483648 status=3") == 5 and
            stderr.count(b"0x06000003 IL_0034: operand type mismatch") == 5 and
            all(path.stat().st_size == 0 for path in logs), "wrong-type reached execution or misdiagnosed")
    restored = invoke(hosts, full[::-1], caller, out, "restored", rows)
    require(restored == traces, "changed load order or stale binding")
    print(f"PASS CharSpanTransfers 65 rows per host, {count} linked calls, 46 moves and five rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
