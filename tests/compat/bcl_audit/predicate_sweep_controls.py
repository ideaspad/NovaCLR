"""Check all mask rows against the preceding experiment and challenge the grouped runner."""
import argparse
from pathlib import Path
import struct
import subprocess

from decimal_cases import digest
from migration import require
from predicate_bits import ORACLE
from scalar_cases import framework

PREVIOUS = "1bdb1ec7b218afd6801d79341f77de827f1ff5c45b4888e8ef65c700153aea96"
HITS = {
    "Half": (63488, 2, 2046, 32768, 1, 61440, 1, 2046, 32768, 63490, 40),
    "NFloat": (196560, 2, 94, 98304, 1, 196416, 1, 142, 98352, 196562, 2099),
}


def compare_masks(previous, current):
    require(digest(previous) == PREVIOUS and digest(current) == ORACLE, "wrong .NET oracle")
    before, after = [struct.unpack("<262192I", path.read_bytes()) for path in (previous, current)]
    for kind, begin, end, old_width in (("Half", 0, 65536, 9), ("NFloat", 65536, 262192, 11)):
        mask = (1 << old_width) - 1
        require(all(before[i] == (after[i] & mask) and after[i] < 2048 for i in range(begin, end)),
                "old mask changed for " + kind)
        values = after[begin:end]
        totals = tuple(sum((n >> bit) & 1 for n in values) for bit in range(11))
        require(totals == HITS[kind] and len(set(values)) == 12, "changed mask distribution")
        print("PASS", kind, len(values), "unchanged prior masks, per-predicate hits", *totals, flush=True)


def verify(baseline, work, runtime, out):
    out.mkdir(parents=True)
    previous, current = baseline / "PredicateBits.out", work / "PredicateBits.out"
    compare_masks(previous, current)
    fx = framework(runtime)
    old = work / "old/predicate_grouped_audit.exe"
    new = work / "removed/predicate_grouped_audit.exe"
    plain = work / "removed/predicate_grouped.exe"
    dll, oracle = work / "GroupedBits.dll", work / "GroupedBits.out"
    hashes = {p: digest(p) for p in (old, new, plain, dll, oracle, current, previous, *fx)}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    valid = oracle.read_bytes()
    require(valid == bytes(2049 * 4), "wrong grouped reference")
    one = struct.pack("<i", 1)
    half = b"PASS HalfFlags rows=65536"
    native = b"PASS NativeFlags rows=196656"
    for label, exe, stage, data, expect, forbidden in (
            ("first", plain, "new", one + valid[4:], b"HalfFlags input=0 expected=1 actual=0 status=0", half),
            ("last", plain, "new", valid[:-4] + one, b"NativeFlags input=1536 expected=1 actual=0 status=0", native),
            ("short", plain, "new", valid[:-1], half, native),
            ("extra", plain, "new", valid + bytes(4), native, b"status="),
            ("old-labelled-new", old, "new", valid, b"AUDIT HalfFlags roots=0 enter=0 return=0", half),
            ("new-labelled-old", new, "old", valid, b"AUDIT HalfFlags roots=720896 enter=720896 return=720896", half)):
        test = out / (label + ".bin")
        test.write_bytes(data)
        cmd = [exe, "grouped", stage, dll, test, *fx]
        result = subprocess.run(cmd, capture_output=True, timeout=240)
        log = result.stdout + result.stderr
        (out / (label + ".log")).write_bytes(log)
        require(result.returncode == 1 and expect in log and forbidden not in log, "bad rejection " + label)
        print("PASS rejected", label, "exit", result.returncode, flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for key in ("baseline", "work", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(**vars(parser.parse_args()))
