"""TASK-028/031. Replay the WideEnumArrayCases rows of the priority oracle.

Run with --dll Priority.dll --cases cases.tsv --native priority_plain.exe
--runtime Microsoft.NETCore.App/10.0.14 --out NEW. The original and the
altered input share the same expected rows. Never run the latter on .NET.
"""

import argparse
from pathlib import Path
import re
import subprocess


OWNER = "WideEnumArrayCases"
REJECT = {
    "DistinctLong": "IL_001E: operand type mismatch",
    "SignedAndUnsigned": "IL_000F: operand type mismatch",
    "LongBounds": "IL_001E: wrong wide enum element opcode",
    "ULongReturn": "IL_0024: wrong wide enum element opcode",
}
CONTROL = ("IntControl", "IntReturn", "UIntReturn", "LongReturn", "NullOrEmpty", "CopyBits")


def require(valid, message):
    if not valid:
        raise ValueError(message)


def invalid_image(image):
    # Require unique compiler-emitted instruction sequences in this build.
    # Capture both MethodDefs from the caller, independent of row numbering.
    result = bytearray(image)
    call = rb"\x28(...\x06)"
    definition = rb"\x8d...\x02"
    methods = {
        "DistinctLong": rb"\x66\x6a\x1f\x20\x62\x9f" + call + rb"\x19\x5a\x06" + call + rb"\x58\x2a",
        "SignedAndUnsigned": (rb"\x6a\x1f\x20\x62\x02\x66\x6e\x60" + call + rb"\x0a\x17" +
                              definition + rb"\x02\x6e\x1f\x20\x62\x02\x66\x6e\x60" + call + rb"\x0b"),
    }
    for name, pattern in methods.items():
        hits = list(re.finditer(pattern, image, re.DOTALL))
        require(len(hits) == 1 and hits[0][1] != hits[0][2], "review overload IL in " + name)
        site = hits[0]
        result[site.start(1):site.end(1)] = site[2]
    # Replace just one stelem.i8 and one ldelem.i8 with I4-width accesses.
    for name, before, after in [
        ("LongBounds", "9f 06 02 21 00 00 00 00 00 00 00 80 9f 06 16 96 1f 2a",
         "9f 06 02 21 00 00 00 00 00 00 00 80 9e 06 16 96 1f 2a"),
        ("ULongReturn", "25 17 15 6a 9f 16 96 1f 25 64 69", "25 17 15 6a 9f 16 94 1f 25 64 69"),
    ]:
        old, new = bytes.fromhex(before), bytes.fromhex(after)
        require(result.count(old) == 1 and len(old) == len(new), "review width IL in " + name)
        result = result.replace(old, new)
    return result


def replay(native, runtime, out, dll, rejected):
    inputs = [piece for f in ("System.Runtime.dll", "System.Private.CoreLib.dll") for piece in ("--load", runtime / f)]
    run = subprocess.run([native, *inputs, dll, out / "cases.tsv"], cwd=out, capture_output=True, timeout=180)
    (out / (dll.stem + ".log")).write_bytes(run.stderr + run.stdout)
    expected = [f"PASS {OWNER}::{name} 5" for name in (*REJECT, *CONTROL) if name not in rejected]
    count = len(REJECT) + len(CONTROL)
    expected.append(f"NovaCLR priority methods={count} rows={count * 5} exceptions=0")
    require(run.returncode == int(bool(rejected)) and run.stdout.decode("ascii").splitlines() == expected,
            f"unexpected results, inspect {dll.stem}.log")
    errors = run.stderr.decode("utf-8")
    require(errors.count("status=3") == 5 * len(rejected) and "sentinel overwritten" not in errors,
            "unexpected refusal status or changed output")
    for name, reason in rejected.items():
        require(errors.count(f"{OWNER}::{name} input=") == 5 and
                errors.count(f"{reason} [Priority.dll!{OWNER}.{name}]") == 5, "wrong refusal for " + name)


def verify(options):
    runtime, out = options.runtime.resolve(), options.out.resolve()
    require(runtime.name == "10.0.14", "wrong runtime patch")
    out.mkdir(parents=True)
    rows = {}
    for line in options.cases.read_text(encoding="utf-8-sig").splitlines():
        owner, name, *values = line.split("\t")
        if owner == OWNER:
            require(name not in rows and len(values) == 5, "invalid oracle row")
            rows[name] = line
    require(set(rows) == set(REJECT) | set(CONTROL), "wrong wide enum method inventory")
    (out / "cases.tsv").write_text("".join(rows[n] + "\n" for n in (*REJECT, *CONTROL)), encoding="utf-8")
    dll = options.dll.resolve()
    replay(options.native.resolve(), runtime, out, dll, {})
    bad = out / "Invalid.dll"
    bad.write_bytes(invalid_image(dll.read_bytes()))
    replay(options.native.resolve(), runtime, out, bad, REJECT)
    print(f"PASS {len(rows) * 5} matches, {len(REJECT) * 5} refusals and {len(CONTROL) * 5} recovery rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("native", "runtime", "dll", "cases", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
