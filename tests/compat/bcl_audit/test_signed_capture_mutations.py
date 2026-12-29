"""Check that signed replay rejects altered copies. Supply a fresh --work directory."""
import argparse
from pathlib import Path
import shutil

from migration import require
from test_signed_capture import verify


def swap(start, width=1):
    def convert(data):
        lines = data.splitlines(keepends=True)
        a, b, c = start, start + width, start + 2 * width
        return b"".join(lines[:a] + lines[b:c] + lines[a:b] + lines[c:])
    return convert


def change(old, new):
    return lambda data: data.replace(old, new, 1)


def duplicate(index):
    return lambda data: data + data.splitlines(keepends=True)[index]


def mutations(root):
    hosts = ("priority_plain", "bcl_audit_host")
    both = ["direct." + name + ".log" for name in hosts]
    absent = ["absent." + name + ".log" for name in hosts]
    yield "extra-summary", both, lambda b: b + b"NovaCLR priority methods=25 rows=125 exceptions=49\r\n"
    yield "invalid-status", both, lambda b: b + b"Entry::Direct_NegativeS_0_0 input=0 expected=0 actual=1 status=-1\r\n"
    yield "wrong-counts", both, change(b"exceptions=0", b"exceptions=01")
    yield "wrong-pass", both, change(b" 5\r\n", b" 50\r\n")
    yield "extra-failure", both, lambda b: b + b"FAIL Entry::Direct_NegativeS_0_0 5\r\n"
    yield "reordered-reject", absent, swap(1, 2)
    yield "wrong-diagnostic", absent, change(b"IL_0031", b"IL_0032")
    yield "one-host", both[:1], lambda b: b + b"FAIL\r\n"
    yield "cross-group", both[1:], lambda _: (root / "repeat.bcl_audit_host.log").read_bytes()
    yield "input", ["direct.tsv"], change(b"_0_0\t0", b"_0_0\t9")
    yield "input-order", ["direct.tsv"], swap(0)
    yield "summary-order", ["summary.tsv"], swap(1)
    yield "summary-duplicate", ["summary.tsv"], duplicate(2)
    results = ["direct.results.tsv"]
    yield "results-order", results, swap(1)
    yield "results-duplicate", results, duplicate(1)
    yield "extra-key", results, lambda b: b + b"Bogus\t0\t0\t1\t0\n"
    yield "result-header", results, change(b"abi_status", b"abi_value")
    yield "conflicting-result", results, lambda b: b + b"Direct_NegativeS_0_0\t0\t0\t1\t0\n"
    yield "result-expected", results, change(b"_0_0\t0\t0", b"_0_0\t0\t9")
    yield "result-actual", results, change(b"_0_0\t0\t0\t0", b"_0_0\t0\t0\t9")
    yield "sentinel", ["absent.results.tsv"], change(b"-2147483648", b"-2147483647")
    yield "dispatch-order", ["direct.dispatch.tsv"], swap(0)
    yield "managed-order", ["direct.managed.tsv"], swap(0)
    yield "extra-managed", ["direct.managed.tsv"], duplicate(-1)
    yield "missing-service", ["direct.managed.tsv"], change(b"service", b"enter")
    yield "missing-return", ["direct.managed.tsv"], change(b"return", b"unwind")
    yield "extra-dispatch", ["absent.dispatch.tsv"], lambda b: b + b"empty\n"
    yield "oracle-change", ["oracle.tsv"], swap(0)
    yield "site-change", ["sites.tsv"], swap(0)
    yield "manifest-host", ["inputs.sha256"], swap(0)
    bridge = "bin/Release/net10.0/SignedBridge.dll"
    yield "mismatch-dll", ["mismatch/" + bridge], lambda _: (root / "bridge" / bridge).read_bytes()


def check(signed, pin, work):
    verify(signed, pin)
    work.mkdir(parents=True)
    source = [*signed.glob("*.tsv"), *signed.glob("*.log"), signed / "inputs.sha256",
              *signed.glob("*/bin/Release/net10.0/*.dll")]
    for path in source:
        target = work / path.relative_to(signed)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
    verify(work, pin)
    count = 0
    for label, names, edit in mutations(work):
        originals = {work / name: (work / name).read_bytes() for name in names}
        try:
            for path, old in originals.items():
                new = edit(old)
                require(new != old, label + " did not change input")
                path.write_bytes(new)
            try:
                verify(work, pin)
            except ValueError as error:
                print("REJECT", label, error)
                count += 1
            else:
                raise AssertionError(label + " unexpectedly accepted")
        finally:
            for path, old in originals.items():
                path.write_bytes(old)
    verify(work, pin)
    require(all(path.read_bytes() == (work / path.relative_to(signed)).read_bytes()
                for path in source), "restoration failed")
    print("PASS", count, "negative controls, restored original", len(source), "files")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("signed", type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    check(args.signed, args.sha256, args.work)
