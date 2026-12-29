"""TASK-032. Differential and managed call provenance for String copying to writable Span<char>.

python -B tests/compat/bcl_audit/string_span_copy.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, PROJECT, digest
from external_cases import build
from migration import require
from scalar_cases import framework
from string_char_edges import patch
from string_span_transfer import invoke, read

COPY = "060009B8"
TRY = "060009B9"
NAMES = {COPY: "System.String::CopyTo", TRY: "System.String::TryCopyTo"}
# Number of writes for the five independently selected UTF-16 lengths 0..4.
WRITES = {
    ("Copy", COPY): 5, ("Try", TRY): 3, ("Short", COPY): 2,
    ("Empty", COPY): 1, ("Empty", TRY): 1, ("Edges", COPY): 5,
    ("Large", TRY): 5, ("Recover", COPY): 1, ("Recover", TRY): 5,
}
CASES = ("Copy", "Try", "Short", "Empty", "Null", "Edges", "Large", "Recover")


def evidence(caller, dispatch, events):
    client = digest(caller)
    require(all(row[2] != "1009A" for row in dispatch), "legacy StringOp entry")
    stack, roots, calls = [], [], []
    counts = Counter()
    for row in events:
        entry, source, parent, site, operand, image, token, name, event = row
        if not stack and token not in NAMES:
            continue
        require(image == CORE and entry.startswith("StringSpanCopy::"), "unexpected module or entry")
        case = entry.split("::")[1]
        if event == "enter":
            if not stack:
                require(source == client and name == NAMES[token] and operand.startswith("0A"),
                        "wrong copy receiver or overload")
            else:
                require(source == CORE and parent == stack[-1][6], "unexpected nested caller")
            stack.append(row)
            counts[case, stack[0][6], token, event] += 1
        elif event in ("unwind", "return"):
            require(stack and stack[-1][:-1] == row[:-1], "unmatched method exit")
            counts[case, stack[0][6], token, event] += 1
            stack.pop()
            if not stack:
                roots.append((entry, parent, site, operand, token, "20001" if event == "unwind" else "20000"))
        else:
            require(stack and source == CORE and parent == stack[-1][6] and event in ("throw", "service"),
                    "unexpected nested event")
            counts[case, stack[0][6], token, event] += 1
    require(not stack, "unclosed copy invocation")
    for i, (name, site, code, token, entry, parent) in enumerate(dispatch):
        if name not in NAMES.values():
            continue
        require(i and name == NAMES[token], "wrong string copy dispatcher")
        source, offset, op, operand, owner, method = dispatch[i - 1]
        require(op == "6F" and (source, offset, owner, method) == (entry, site, entry, parent),
                "copy does not follow its application callvirt")
        calls.append((entry, parent, site, operand, token, code))
    require(roots == calls and len(roots) == len(WRITES) * 5, "missing IL or unexpected null entry")
    for (case, root), writes in WRITES.items():
        throws = 5 - writes if root == COPY else 0
        expected = {
            (root, "enter"): 5, (root, "return"): 5 - throws, (root, "unwind"): throws,
            ("060009E2", "enter"): 5 + writes,  # String.get_Length
            ("06001E7A", "enter"): 5,           # Span<char>.get_Length
            ("0600036B", "enter"): writes,      # Buffer.Memmove<char>
            ("06001EAB", "enter"): writes,      # SpanHelpers.Memmove
            ("0600244B", "throw"): throws,      # ThrowArgumentException_DestinationTooShort
            ("0600244B", "unwind"): throws,
        }
        for (token, event), count in expected.items():
            require(counts[case, root, token, event] == count, f"{case} {root} {token} {event}")


def verify(hosts, runtime, out):
    facade, core = framework(runtime)
    out.mkdir(parents=True)
    source = Path(__file__).with_name("StringSpanCopy.cs.in").read_text(encoding="utf-8")
    caller = build(out / "client", "StringSpanCopy", source, "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=90)
    (out / "oracle.tsv").write_bytes(oracle)
    rows = read(out / "oracle.tsv")
    require(tuple(row[1] for row in rows) == CASES and
            all(len(row) == 7 and row[0] == "StringSpanCopy" for row in rows), "incomplete oracle")
    full = invoke(hosts, [facade, core], caller, out, "linked", rows)
    evidence(caller, *full)
    probes = rows[:2]
    for label, images in (("no-core", [facade]), ("no-facade", [core]),
                          ("duplicate-core", [facade, core, core])):
        invoke(hosts, images, caller, out, label, probes, rejected=True)
    wrong = patch(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
    invoke(hosts, [facade, core], wrong, out, "wrong-key", probes, rejected=True)
    # The two MemberRefs in this caller differ in return type, and the
    # writable span must retain Char even for same-width substitutions.
    for label, sig, offset, value, row in (
        ("wrong-width", "0820010115113D0103", 8, 7, rows[0]),
        ("wrong-result", "0820010215113D0103", 3, 8, rows[1]),
    ):
        altered = patch(out, label, caller, sig, offset, value)
        invoke(hosts, [facade, core], altered, out, label, [row], rejected=True)
    reverse = invoke(hosts, [core, facade], caller, out, "restored", rows)
    require(reverse == full, "restored trace or load order changed")
    print("PASS StringSpanCopy 40 rows per host, 45 original calls, 28 moves, 11 throws and six rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out"):
        parser.add_argument("--" + field, type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
