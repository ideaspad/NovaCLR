"""Verify catchable literal load failures and bytecode rejections on both priority hosts."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = [0, 1, -1, -2147483648, 2147483647]
VALID = ["Exact", "Underlying", "DifferentEnum", "DifferentWidth", "Float",
         "Double", "Signedness", "DeclaredI4", "EnumAsBoolean", "EnumAsString",
         "NullAsBoolean", "DoubleAsString", "CharAsBoolean", "CharAsString", "Recovery"]
TYPE_ERRORS = ["DeclaredR4", "DeclaredI8", "StringAsInt"]
DENIED = TYPE_ERRORS + ["StringAddress", "BooleanStore", "StringTrailing", "BooleanTrailing",
          "UnknownString", "ClassAsValue", "UnknownEnum", "WrongOwner", "WrongCase",
          "WrongVersion", "Address", "Store", "Trailing", "MissingType", "VoidType",
          "Noncanonical", "NullTypeRef", "WrongTable", "Truncated"]


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def emit(work):
    for name in ("Probe.csproj", "Program.cs"):
        shutil.copyfile(HERE / name, work / name)
    (work / "global.json").write_text(
        '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    subprocess.run(["dotnet", "build", "Probe.csproj", "-c", "Release", "--nologo",
                    "-m:1", "-o", "gen", "--configfile", "NuGet.Config"],
                   cwd=work, timeout=240, check=True)
    subprocess.run(["dotnet", "--fx-version", "10.0.14", "gen/Probe.dll"],
                   cwd=work, timeout=60, check=True)
    valid = (work / "valid.tsv").read_text().splitlines()
    denied = (work / "denied.tsv").read_text().splitlines()
    check(valid == ["LoadNames\t" + name + "".join(f"\t{x ^ 197}" for x in INPUTS)
                    for name in VALID], "unexpected reference execution")
    check(denied == ["LoadNames\t" + name + "\t0" * 5 for name in DENIED], "rejection matrix")
    (work / "recovery.tsv").write_text(valid[-1] + "\n", encoding="utf-8")


def emit_inventory(work):
    inventory = HERE.parent / "literal_access" / "fields.tsv"
    data = inventory.read_bytes().replace(b"\r\n", b"\n")
    check(hashlib.sha256(data).hexdigest() == "36736e578c960cf6bcfe69c6f13673b98ce168baf35dd46044fb7de6ea76fb1c",
          "unexpected priority fields")
    entries = [f"{kind}{i:02d}" for i in range(46) for kind in "BS"]
    sweep = work / "inventory"
    sweep.mkdir()
    subprocess.run(["dotnet", "--fx-version", "10.0.14", work / "gen/Probe.dll", inventory],
                   cwd=sweep, timeout=60, check=True)
    rows = (sweep / "valid.tsv").read_text().splitlines()
    check(rows == ["LoadNames\t" + name + "".join(f"\t{x ^ 197}" for x in INPUTS)
                   for name in entries], "inventory reference execution")
    return sweep, entries


def verify(work, host, trace, inventory=None):
    valid = VALID if inventory is None else inventory
    for label in (("valid", "denied", "recovery") if inventory is None else ("valid",)):
        command = [host, "LoadNames.dll", label + ".tsv"]
        log = work / (label + ".trace.tsv")
        if trace:
            command.append(log.name)
        output = subprocess.run(command, cwd=work, timeout=120, capture_output=True, text=True)
        (work / (host.stem + "." + label + ".log")).write_text(
            output.stdout + output.stderr, encoding="utf-8")
        count = {"valid": len(valid), "denied": len(DENIED), "recovery": 1}[label]
        summary = f"NovaCLR priority methods={count} rows={count * 5} exceptions=0"
        check(summary in output.stdout.splitlines(), f"{host.name}: invalid total for {label}")
        if label == "denied":
            rows = re.findall(r"^LoadNames::(\w+) input=(-?\d+) expected=0 actual=-2147483648 status=(\d+)$",
                              output.stderr, re.MULTILINE)
            expected = [(name, str(x), "3" if name in TYPE_ERRORS else "5") for name in DENIED for x in INPUTS]
            check(output.returncode == 1 and rows == expected, f"{host.name}: wrong rejections")
            if trace:
                check(log.read_bytes() == b"", "rejected access executed")
            continue
        names = valid if label == "valid" else ["Recovery"]
        check(output.returncode == 0 and not output.stderr, f"{host.name}: {label} execution")
        check(output.stdout.splitlines() == [f"PASS LoadNames::{n} 5" for n in names] + [summary],
              f"{host.name}: missing cases")
        if trace:
            expected = []
            for name in names:
                # Recovery follows the deliberately invalid bodies.
                rid = len(VALID) + len(DENIED) if name == "Recovery" else valid.index(name) + 1
                entry = f"LoadNames::{name}"
                target = 0x06000000 + 2 * rid - 1
                expected += [f"{entry}\tIL_0001\t28\t{target:08X}\t{entry}\t{target + 1:08X}",
                             f"LoadNames::_{name}\tIL_0000\t7E\t{0x0A000000 + rid:08X}\t{entry}\t{target:08X}"] * 5
            check(log.read_text().splitlines() == expected, f"trace mismatch for {label}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hosts", type=Path, help="directory with priority_plain.exe and compat_priority.exe")
    parser.add_argument("--identity", type=Path, help="C++ binding identity verifier")
    parser.add_argument("--output", type=Path, help="preserve results in a new directory")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="missing-literal-") as temporary:
        folder = Path(temporary) if args.output is None else args.output.resolve()
        if args.output is not None:
            folder.mkdir(parents=True)
        emit(folder)
        if args.identity:
            subprocess.run([args.identity.resolve(strict=True), "LoadNames.dll"],
                           cwd=folder, timeout=120, check=True)
        verify(folder, args.hosts.resolve() / "priority_plain.exe", False)
        verify(folder, args.hosts.resolve() / "compat_priority.exe", True)
        print("Both hosts: 75 caught, 110 rejected before execution, 5 recovery, 160 exact trace rows.")
        sweep, entries = emit_inventory(folder)
        verify(sweep, args.hosts.resolve() / "priority_plain.exe", False, entries)
        verify(sweep, args.hosts.resolve() / "compat_priority.exe", True, entries)
        print("Inventory: 46 fields, Boolean and String signatures, 460 caught per host, 920 trace rows.")
