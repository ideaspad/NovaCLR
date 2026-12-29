"""TASK-054. Verify the migrated Decimal paths, image identity and original helper calls.

Use the installed 10.0.14 implementation for --runtime. Both x64 hosts and the
five C++ checks come from the same CMake configuration. A failed group leaves
its new output and log in place for inspection.
"""
import argparse
import hashlib
from pathlib import Path
import sys

from decimal_cases import IMAGES
from migration import require
from phase3 import HERE, run


def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def verify(hosts, runtime, out):
    core = runtime / "System.Private.CoreLib.dll"
    native = ("core_field_data", "core_signature", "linked_span")
    mutations = {"decimal_mutations": "sign", "scale_mutations": "scale"}
    files = [runtime / name for name in IMAGES]
    files += [hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host")]
    files += [hosts / ("bcl_" + name + ".exe") for name in (*native, *mutations)]
    hashes = {path: digest(path) for path in files}
    require(all(hashes[runtime / name] == sha for name, sha in IMAGES.items()), "unexpected framework")
    out.mkdir(parents=True)
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {path.name}\n" for path, sha in hashes.items()), encoding="ascii", newline="\n")
    for name in native:
        run(out, name, hosts / f"bcl_{name}.exe", core)

    options = ("--hosts", hosts, "--runtime", runtime)
    for name, script, arguments in (
        ("sign", "decimal_cases", ("--phase", "removed")),
        ("identity", "decimal_identity", ("--phase", "removed")),
        ("ordinary", "scalar_identity", ()),
        ("clamp", "decimal_cases", ("--phase", "removed", "--clamp")),
        ("exceptions", "decimal_exceptions", ("--phase", "removed")),
        ("scale", "decimal_scale", ("--strict",)),
    ):
        run(out, name, sys.executable, "-B", HERE / f"{script}.py",
            *options, "--out", out / name, *arguments)
    run(out, "dispatch-mutations", sys.executable, "-B", HERE / "test_value_dispatch.py",
        "--phase", "removed", "--sign", out / "sign", "--identity", out / "identity",
        "--ordinary", out / "ordinary")
    run(out, "exception-mutations", sys.executable, "-B", HERE / "test_exception_mutations.py",
        "--phase", "removed", "--out", out / "exceptions")
    for tool, case in mutations.items():
        run(out, tool, hosts / f"bcl_{tool}.exe", runtime, out / case)
    run(out, "proof", sys.executable, "-B", HERE / "scale_proof.py", *options,
        "--out", out / "scale", "--report", out / "proof.json")
    run(out, "proof-mutations", sys.executable, "-B", HERE / "test_scale_mutations.py",
        *options, "--out", out / "scale")
    require(all(digest(path) == sha for path, sha in hashes.items()), "inputs changed during verification")
    print("PASS original Decimal IL, field data, identity, exceptions and rejection controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
