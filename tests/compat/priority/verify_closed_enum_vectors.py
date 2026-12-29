"""TASK-025/028/031. Verify enum vector MethodSpecs and typed element borrows.

Use an optimized Priority.dll, its unmodified .NET 10.0.14 oracle cases.tsv,
priority_plain.exe and a new output directory. Only NovaCLR runs Invalid.dll.
"""

import argparse
from pathlib import Path
import re
import subprocess


OWNER = "ClosedEnumVectorCases"
REFUSALS = {
    "EchoTwice": ("EchoTwice", "IL_0006: operand type mismatch"),
    "SignedAndUnsigned": ("SignedAndUnsigned", "IL_0010: operand type mismatch"),
    "DistinctByteAddresses": ("Mixed", "IL_0017: incorrect closed enum element identity"),
}
CONTROLS = ("ExchangeByte", "ExchangeUInt", "AddressOwner", "AddressBounds", "VectorArgument")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def replace_token(image, pattern, name):
    matches = list(re.finditer(pattern, image, re.DOTALL))
    require(len(matches) == 1, f"review optimized IL for {name}")
    site = matches[0]
    require(site["old"] != site["peer"], f"expected distinct tokens for {name}")
    image[site.start("old"):site.end("old")] = site["peer"]


def invalid_image(original):
    image = bytearray(original)
    # Switch just one call target to a different specialization of the same
    # MethodDef. Capture the current build's MethodSpecs rather than fixed RIDs.
    array = rb"\x18\x8d...\x02"
    call = rb"\x28...\x2b"
    old, peer = rb"\x28(?P<old>...\x2b)", rb"\x28(?P<peer>...\x2b)"
    replace_token(image, array + old + array + peer + rb"\x0a\x25\x16\x02\xd2\x9c", "EchoTwice")
    replace_token(image, rb"\x18" + call + rb"\x0a\x18" + call + rb"\x0b\x06\x02" +
                  old + rb"\x07\x02\x66" + peer + rb"\x06\x02\x17\x5f", "SignedAndUnsigned")
    # Keep ldelema !!0 and ldobj !!0. Change only stobj to !!1, another
    # enum with the same underlying byte. The write must be rejected.
    replace_token(image, rb"\x02\x16\x8f(?P<t>...\x1b)\x03\x16\x05\xa4(?P<peer>...\x1b)"
                  rb"\x25\x71(?P=t)\x0a\x04\x81(?P<old>...\x1b)\x06\x2a", "Mixed")
    return image


def verify(args):
    runtime, out = args.runtime.resolve(), args.out.resolve()
    require(runtime.name == "10.0.14", "wrong runtime patch")
    out.mkdir(parents=True)
    names = [*REFUSALS, *CONTROLS]
    rows = {}
    for line in args.cases.read_text(encoding="utf-8-sig").splitlines():
        owner, name, *values = line.split("\t")
        if owner == OWNER and name in names:
            require(name not in rows and len(values) == 5, "invalid oracle row")
            rows[name] = line
    require(set(rows) == set(names), "missing enum vector oracle rows")
    cases = out / "cases.tsv"
    cases.write_text("".join(rows[name] + "\n" for name in names), encoding="utf-8")
    bad = out / "Invalid.dll"
    bad.write_bytes(invalid_image(args.dll.read_bytes()))
    cmd = [args.native.resolve(), "--load", runtime / "System.Runtime.dll",
           "--load", runtime / "System.Private.CoreLib.dll"]
    for dll, refused in [(args.dll.resolve(), {}), (bad, REFUSALS)]:
        run = subprocess.run([*cmd, dll, cases], cwd=out, capture_output=True, timeout=180)
        (out / (dll.stem + ".log")).write_bytes(run.stderr + run.stdout)
        passes = [f"PASS {OWNER}::{name} 5" for name in names if name not in refused]
        passes.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
        require(run.returncode == int(bool(refused)) and run.stdout.decode("ascii").splitlines() == passes,
                f"unexpected results in {dll.stem}.log")
        errors = run.stderr.decode("utf-8")
        require(errors.count("status=3") == len(refused) * 5 and "sentinel overwritten" not in errors,
                "wrong refusal status or output changed")
        for name, (method, reason) in refused.items():
            require(errors.count(f"{OWNER}::{name} input=") == 5 and
                    errors.count(f"{reason} [Priority.dll!{OWNER}.{method}]") == 5,
                    f"wrong diagnostic for {name}")
    print(f"PASS {len(names) * 5} matches, {len(REFUSALS) * 5} refusals, {len(CONTROLS) * 5} recovery rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("native", "runtime", "dll", "cases", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(parser.parse_args())
