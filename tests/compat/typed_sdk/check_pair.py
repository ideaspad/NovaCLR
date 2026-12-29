"""Check a locally produced pair of Wasm32 and Windows interpreter runs, without executing binaries."""

import argparse
import hashlib
import json
from pathlib import Path
import re

from wasm import COMPAT, digest, source_digest


# Keep an independent list of required project inputs. Directory contents may
# include other compiler products which are never treated as reference inputs.
SUITES = {
    "ref_struct_exec": ("RefStruct.dll", "cases.txt"),
    "wide_struct": ("WideStruct.dll", "cases.txt"),
    "generic_static_exec": ("StaticExec.dll", "statics.txt", "readonly.dll", "mismatch.dll"),
    "generic_owner_exec": ("OwnerExec.dll", "owners.txt"),
    "fnptr_local": ("PointerLocals.dll", "reference.tsv", "Rejected.dll"),
    "struct_array_exec": ("StructArray.dll", "expected.txt"),
    "linq_exec": ("LinqExec.dll", "rows.txt"),
    "array_ops": ("ArrayProbe.dll", "expected.txt"),
    "dynamic_strings": ("DynamicStrings.dll", "rows.txt"),
    "typed_handlers": ("Handlers.dll", "fault.dll"),
    "virtual_delegates": ("Fixture.dll", "cases.txt"),
}


def require(condition, field):
    if not condition:
        raise ValueError(f"paired run mismatch: {field}")


def check(output, install, summary):
    raw = (output / "summary.json").read_bytes()
    require(hashlib.sha256(raw).hexdigest() == summary, "summary digest")
    report = json.loads(raw)
    require(report["source_sha256"] == source_digest(), "runtime sources")
    require(report["interpreter"] is True and report["optimization"] == "-O1", "execution mode")
    require(report["backend"] == "Windows x64 and Node Wasm32", "backend")
    require(report["library"] == digest(output / "lib/libnovaclr.a"), "Wasm32 library")
    require(report["windows_library"] == digest(install / "lib/novaclr.lib"), "Windows library")
    require(report["header"] == digest(install / "include/novaclr.h") ==
            digest(output / "include/novaclr.h") == digest(COMPAT.parents[1] / "docs/contracts/novaclr.h"),
            "ABI header")
    require(set(report["suites"]) == set(SUITES), "suite names")
    if "reused_inputs" in report:
        record = report["reused_inputs"]
        expected = sorted(set(SUITES) - {"typed_handlers", "linq_exec"})
        require(record["suites"] == expected and
                re.fullmatch(r"[0-9a-f]{64}", record["summary_sha256"]), "prior fixture metadata")
    for name, files in SUITES.items():
        row = report["suites"][name]
        folder = output / name
        suffix = ".cpp" if name == "virtual_delegates" else ".c"
        require(row["client"] == digest(folder / ("client" + suffix)) ==
                digest(COMPAT / name / ("consumer" + suffix)), name + " client")
        require(row["inputs"] == {f: digest(folder / f) for f in files}, name + " input files")
        if name == "dynamic_strings":
            from priority_framework import PINNED

            pins = {target + "/" + file: PINNED[target][file]
                    for target in ("win-x64", "win-x86")
                    for file in ("System.Runtime.dll", "System.Private.CoreLib.dll")}
            require(row["framework_sha256"] == pins == {f: digest(folder / f) for f in pins},
                    "dynamic string framework images")
        for ext in ("wasm", "js", "exe"):
            require(row[ext] == digest(folder / ("client." + ext)), name + " " + ext)
        for target in ("windows", "wasm"):
            lines = (folder / (target + ".txt")).read_bytes().decode("utf-8").splitlines()
            require(lines and len(lines) == row["lines"], name + " line count")
            normalized = "\n".join(lines).encode("utf-8")
            require(hashlib.sha256(normalized).hexdigest() == row["normalized_output"], name + " " + target)
    print(f"Verified {len(SUITES)} pairs of recorded runs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="independently retained summary.json SHA-256")
    args = parser.parse_args()
    check(args.out, args.install, args.sha256.lower())
