"""Refuse a synchronized CoreLib service on both Windows x64 interpreter hosts.

python -B tests/compat/bcl_audit/service_cases.py --hosts HOSTS --runtime FX --out NEW [--math MATH]
Use .NET 10.0.14 and SDK 10.0.403 or a fresh math_cases.py --group all directory.
Exit 0 requires five clean refusals and identical original-image runs on either side.
"""
import argparse
from pathlib import Path
import subprocess

import math_cases
from math_proof import CALLER, ORACLE, digest
from migration import require
from scalar_cases import args, framework


ENTRY = "Math_Clamp_sbyte_Reversed_Low"
INPUTS = (0, 1, -1, -2147483648, 2147483647)


def verify(hosts, runtime, out, math):
    fx = framework(runtime)
    require(not out.is_relative_to(runtime) and (math is None or not out.is_relative_to(math)),
            "keep output outside the runtime and math inputs")
    out.mkdir(parents=True)
    if math is None:
        caller, oracle, _ = math_cases.prepare(fx, out / "math", math_cases.targets("all"))
    else:
        caller = math / "caller/bin/Release/net10.0/MathCases.dll"
        oracle = math / "cases.tsv"
    require(digest(caller) == CALLER and digest(oracle) == ORACLE, "unexpected math caller or oracle")
    row, = [line for line in oracle.read_text(encoding="utf-8").splitlines()
            if line.startswith(f"Entry\t{ENTRY}\t")]
    cases = out / "cases.tsv"
    cases.write_text(row + "\n", encoding="utf-8")

    # framework() locks the exact 10.0.14 image. MethodDef 0x06001F56 is
    # System.SR.GetResourceString(string). Change only ImplFlags.Synchronized.
    facade, core = fx
    image = bytearray(core.read_bytes())
    offset = 10_668_952
    require(image[offset:offset + 8] == bytes.fromhex("ac cc 88 00 00 00 93 00"), "MethodDef drift")
    image[offset + 4] |= 0x20
    changed = out / "synchronized.dll"
    changed.write_bytes(image)
    plain, audit = (hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe"))
    inputs = {p: digest(p) for p in (plain, audit, facade, core, changed, caller, cases)}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="utf-8")

    def invoke(label, implementation):
        traces = [out / f"{label}.{kind}.tsv" for kind in ("dispatch", "managed")]
        results = []
        for host in (plain, audit):
            extra = traces if host == audit else []
            proc = subprocess.run([host, *args([facade, implementation]), caller, cases, *extra],
                                  capture_output=True, timeout=90)
            log = proc.stdout + proc.stderr
            (out / f"{label}.{host.stem}.log").write_bytes(log)
            results.append((proc.returncode, log.decode("utf-8")))
        require(results[0] == results[1], f"{label}: plain and audit differ, see {out}")
        status, log = results[0]
        require("sentinel overwritten" not in log and "methods=1 rows=5 exceptions=0" in log, log)
        return status, log, traces[0].read_bytes(), traces[1].read_bytes()

    original = invoke("original", core)
    status, log, dispatch, managed = invoke("synchronized", changed)
    restored = invoke("restored", core)
    require(all(digest(p) == sha for p, sha in inputs.items()) and digest(oracle) == ORACLE,
            "inputs changed during the run")
    require(original == restored and original[0] == 0 and f"PASS Entry::{ENTRY} 5" in original[1],
            "original or restored run failed")
    call = f"Entry::{ENTRY}\t{inputs[core]}\t060020DB\tIL_0005\t06001F56\t{inputs[core]}\t"
    service = call + "06001F56\tSystem.SR::GetResourceString\tservice"
    require(original[3].splitlines().count(service.encode()) == 5, "missing original service calls")
    failures = [line for line in log.splitlines() if "status=" in line]
    expected = [f"Entry::{ENTRY} input={x} expected={value} actual=-2147483648 status=5"
                for x, value in zip(INPUTS, row.split("\t")[2:], strict=True)]
    require(status == 1 and failures == expected and not dispatch and not managed,
            f"synchronized service was not cleanly rejected, see {out}\n{log}")
    print("PASS synchronized SR.GetResourceString rejected before execution, "
          "five intact outputs per host, exact recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--math", type=Path, help="reuse a fresh math_cases.py --group all directory")
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.math and opts.math.resolve())
