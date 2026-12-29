"""Compare open constructors, virtual rebinding and multicast dispatch to .NET 10."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run

ENTRY = "OpenSlots::Exercise"
SUMMARY = "NovaCLR priority methods=1 rows=5 exceptions=0"
METHODS = ("Construct", "Custom", "CallSaved", "DirectBaseCall", "Rebind", "CloseShadow",
           "BindFromOverride", "NullBinding", "RebindDirectBase")


def check_dispatch(path, mode, offsets):
    # A stsfld in each callback updates the accumulator exactly once. Distinct
    # declaring types separate a hidden slot from an override of the base slot.
    names = {f"VirtualSlots+{owner}::Apply": owner for owner in ("Root", "Branch", "Tip", "Shadow", "Hidden")}
    names.update({f"VirtualSlots::{name}": name for name in ("Template", "Between")})
    actual = {name: [] for name in METHODS}
    constructed = {name: 0 for name in offsets}
    for line in path.read_text(encoding="ascii").splitlines():
        caller, offset, opcode, _, entry, _ = line.split("\t")
        method = entry.removeprefix("VirtualSlots::")
        if caller == entry and opcode == "73" and offsets.get(method) == offset:
            constructed[method] += 1
        if caller in names and opcode == "80":
            actual[method].append(names[caller])
    if set(constructed.values()) != {5}:
        raise ValueError(f"Missing raw delegate construction: {constructed}")
    virtual = mode == "Virtual"
    tip, hidden = ("Tip", "Branch") if virtual else ("Template", "Template")
    expected = {
        "Construct": (["Root"] if virtual else ["Template"]) +
                     [tip, "Between", tip, hidden, "Between", hidden] + ([] if virtual else ["Template"]),
        "Custom": [tip, "Between", tip],
        "CallSaved": [hidden, "Between", hidden],
        "DirectBaseCall": ["Branch", "Tip"],
        "Rebind": ["Tip", "Tip"],
        "CloseShadow": ["Branch", "Hidden"],
        "BindFromOverride": ["Tip"],
        "NullBinding": ["Root"],
        "RebindDirectBase": ["Tip"],
    }
    for name in METHODS:
        if actual[name] != expected[name] * 5:
            raise ValueError(f"Unexpected callback order in {mode} {name}: {actual[name]}")


def check_virtual(work, native, plain):
    offsets = {name: (work / f"{name}-ctor.txt").read_text(encoding="ascii") for name in METHODS[:2]}
    expected = [f"PASS VirtualSlots::{name} 5" for name in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0")
    controls = {}
    for mode in ("Static", "Virtual"):
        dll, cases, trace = f"{mode}.dll", f"{mode}.tsv", f"{mode}-raw.tsv"
        rows = (work / cases).read_text(encoding="ascii").splitlines()
        if len(rows) != len(METHODS):
            raise ValueError(f"Incomplete {mode} oracle")
        for name, row in zip(METHODS, rows):
            fields = row.split("\t")
            if fields[:2] != ["VirtualSlots", name] or len(fields) != 7:
                raise ValueError(f"Malformed {mode} reference: {row}")
        controls[mode] = rows
        for host, args in ((plain, []), (native, [trace])):
            result = run(work, host, dll, cases, *args)
            if result != (expected, ""):
                raise ValueError(f"Incomplete {mode} results: {result}")
        check_dispatch(work / trace, mode, offsets)
    for name, left, right in zip(METHODS, controls["Static"], controls["Virtual"]):
        if (left != right) != (name in ("Construct", "Custom", "CallSaved")):
            raise ValueError(f"Unexpected effect of changing the raw method pointer in {name}")

    (work / "invalid.tsv").write_text("\n".join(controls["Virtual"][:2]) + "\n", encoding="ascii")
    for mode in ("WrongReceiver", "WrongInput", "WrongReturn", "WrongPrimitive"):
        trace = f"{mode}-raw.tsv"
        for host, args in ((native, [trace]), (plain, [])):
            output, errors = run(work, host, f"{mode}.dll", "invalid.tsv", *args, code=1)
            if output != ["NovaCLR priority methods=2 rows=10 exceptions=0"]:
                raise ValueError(f"Unexpected {mode} summary: {output}")
            for name, site in offsets.items():
                failures = [s for s in errors.splitlines() if s.startswith(f"VirtualSlots::{name} input=")]
                reason = ("generic delegate requires exact return type"
                          if mode == "WrongReturn" and name == "Construct" else "invalid open instance delegate")
                if (len(failures) != 5 or
                        any(not line.endswith(" actual=-2147483648 status=3") for line in failures) or
                        errors.count(f" {site}: {reason} [OpenSlots.dll!VirtualSlots.{name}]") != 5):
                    raise ValueError(f"Unexpected {mode} rejection in {name}: {errors}")
        if (work / trace).read_bytes():
            raise ValueError(f"{mode} reached execution")
    print(f"Both hosts passed {10 * len(METHODS)} virtual and static comparisons and 40 signature rejections")


INTERFACE_CALLBACKS = {
    "RawDefault": ["Explicit", "Middle", "Explicit", "Child", "Middle", "Child", "Default"],
    "RawGeneric": ["Explicit", "Derived"],
    "RawAction": ["Explicit", "Explicit", "Derived"],
    "RawRequired": ["Required", "Parent"],
    "Bound": ["Explicit", "Public"],
    "OpenAgain": ["Explicit", "Middle", "Explicit"],
    "InvokeSaved": ["Child", "Middle", "Child"],
    "NarrowAgain": ["Explicit"],
    "DerivedAgain": ["Derived"],
    "ExplicitAgain": ["Explicit"],
    "ExplicitClosed": ["Explicit", "Public"],
    "CloseAgain": ["Explicit", "Explicit"],
    "RejectOther": [],
    "StopAndRecover": ["Middle", "Throw", "Middle", "Throw", "Explicit"],
}


def check_interface_trace(path, mode, offsets, entries):
    # Explicit and Public are distinct methods on the same receiver class.
    callbacks = {
        "InterfaceSlots+Explicit::InterfaceSlots.IDefault.Step": "Explicit",
        "InterfaceSlots+Explicit::Step": "Public",
        "InterfaceSlots+Explicit::InterfaceSlots.IRequired.Run": "Required",
        "InterfaceSlots+Parent::Run": "Parent",
        "InterfaceSlots+Child::Step": "Child",
        "InterfaceSlots+IDefault::Step": "Default",
        "InterfaceSlots+IDerived::InterfaceSlots.IDefault.Step": "Derived",
        "InterfaceSlots+Throwing::Step": "Throw",
        "InterfaceSlots::Middle": "Middle",
    }
    actual = {name: [] for name in entries}
    constructed, forwarded = Counter(), Counter()
    for row in path.read_text(encoding="ascii").splitlines():
        caller, offset, opcode, _, entry, _ = row.split("\t")
        name = entry.removeprefix("InterfaceSlots::")
        if caller == entry and opcode == "73" and offsets.get(name) == offset:
            constructed[name] += 1
        if caller in callbacks and opcode == "80":
            actual[name].append(callbacks[caller])
        if caller in ("InterfaceSlots::ViaDefault", "InterfaceSlots::ViaSignal") and opcode == "6F":
            forwarded[name] += 1
    if constructed != {name: 5 for name in offsets}:
        raise ValueError(f"Missing {mode} constructor: {constructed}")
    for name, sequence in entries.items():
        if actual[name] != sequence * 5:
            raise ValueError(f"Unexpected callback order in {mode} {name}: {actual[name]}")
    expected = {"RawDefault": 30, "RawGeneric": 10, "RawAction": 15} if mode == "Forward" else {}
    if forwarded != expected:
        raise ValueError(f"Unexpected forwarding calls in {mode}: {forwarded}")


def check_interface_image(work, native, plain, mode, offsets, entries):
    count = len(entries)
    expected = [f"PASS InterfaceSlots::{name} 5" for name in entries]
    expected.append(f"NovaCLR priority methods={count} rows={count * 5} exceptions=0")
    trace = f"{mode}-raw.tsv"
    for host, args in ((plain, []), (native, [trace])):
        result = run(work, host, mode + ".dll", mode + ".tsv", *args)
        if result != (expected, ""):
            raise ValueError(f"Incomplete {mode} results: {result}")
    check_interface_trace(work / trace, mode, offsets, entries)


def check_interfaces(work, native, plain):
    offsets = {name: (work / f"{name}-ctor.txt").read_text(encoding="ascii")
               for name in ("RawDefault", "RawGeneric", "RawAction", "RawRequired")}
    if (work / "Forward.tsv").read_bytes() != (work / "Interface.tsv").read_bytes():
        raise ValueError("Interface dispatch diverged from a forwarding call in the oracle")
    for mode in ("Forward", "Interface"):
        check_interface_image(work, native, plain, mode, offsets, INTERFACE_CALLBACKS)

    rows = (work / "Interface.tsv").read_text(encoding="ascii").splitlines()
    for mode, cases, reason in (("OtherContract", rows[:3], "invalid open instance delegate"),
                                ("AbstractContract", rows[3:4], "direct call to abstract method")):
        trace = mode + "-raw.tsv"
        (work / (mode + ".tsv")).write_text("\n".join(cases) + "\n", encoding="ascii")
        for host, args in ((native, [trace]), (plain, [])):
            summary, errors = run(work, host, mode + ".dll", mode + ".tsv", *args, code=1)
            if summary != [f"NovaCLR priority methods={len(cases)} rows={len(cases) * 5} exceptions=0"]:
                raise ValueError(f"Unexpected {mode} summary: {summary}")
            for row in cases:
                name = row.split("\t")[1]
                # The abstract target fails at ldftn, six bytes before newobj.
                offset = int(offsets[name][3:], 16) - (6 if mode == "AbstractContract" else 0)
                failures = [line for line in errors.splitlines() if line.startswith(f"InterfaceSlots::{name} input=")]
                if (len(failures) != 5 or
                        any(not line.endswith(" actual=-2147483648 status=3") for line in failures) or
                        errors.count(f" IL_{offset:04X}: {reason} [OpenSlots.dll!InterfaceSlots.{name}]") != 5):
                    raise ValueError(f"Unexpected {mode} refusal: {errors}")
        if (work / trace).read_bytes():
            raise ValueError(f"{mode} reached execution")
    print(f"Both hosts passed {len(INTERFACE_CALLBACKS) * 10} interface comparisons and 20 rejections")

    fault_site = {"FaultingSlot": (work / "FaultingSlot-ctor.txt").read_text(encoding="ascii")}
    references = []
    for mode in ("IMarker", "IRival", "IReabstract"):
        succeeds = mode == "IMarker"
        calls = {
            "FaultingSlot": ["Explicit", "Middle"] + (["Derived", "Middle"] if succeeds else []),
            "AfterFault": ["Middle", "Child", "Middle"],
            "CloseFault": ["Derived"] if succeeds else [],
        }
        check_interface_image(work, native, plain, mode, fault_site, calls)
        references.append((work / (mode + ".tsv")).read_text(encoding="ascii").splitlines())
    # Only the receiver with the replaced InterfaceImpl may fault. The saved
    # delegate must remain usable in the next entry with another receiver.
    if [len(set(values)) for values in zip(*references)] != [3, 1, 3]:
        raise ValueError("Unexpected effect of changing the interface contract")
    print("Both hosts passed 45 default interface slot and recovery comparisons")


def verify(work, native, plain):
    run(work, "dotnet", "build", HERE / "open/Oracle.csproj", "--artifacts-path", work,
        "--nologo", "-m:1", "-c", "Release", "-p:NuGetAudit=false")
    lines, _ = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if lines != ["10.0.14"]:
        raise ValueError(f"unexpected reference runtime: {lines}")
    if (work / "Add.tsv").read_bytes() == (work / "Proxy.tsv").read_bytes():
        raise ValueError("static and instance calls did not differ")
    offset = (work / "ctor.txt").read_text(encoding="ascii")
    expected = [f"PASS {ENTRY} 5", SUMMARY]
    for mode in ("Proxy", "Add"):
        dll, cases, trace = f"{mode}.dll", f"{mode}.tsv", f"{mode}-raw.tsv"
        if (run(work, native, dll, cases, trace) != (expected, "") or
                run(work, plain, dll, cases) != (expected, "")):
            raise ValueError(f"incomplete open delegate results for {mode}")
        rows = (work / trace).read_text(encoding="ascii").splitlines()
        if sum(row.startswith(f"{ENTRY}\t{offset}\t73\t") for row in rows) != 5:
            raise ValueError(f"missing generic delegate construction for {mode}")
    for exe, args in ((native, ["wrong-raw.tsv"]), (plain, [])):
        out, errors = run(work, exe, "Wrong.dll", "Add.tsv", *args, code=1)
        rejected = [s for s in errors.splitlines() if s.startswith(ENTRY + " input=")]
        if (out != [SUMMARY] or len(rejected) != 5 or
                any(not s.endswith(" actual=-2147483648 status=3") for s in rejected) or
                errors.count(f" {offset}: invalid open instance delegate") != 5):
            raise ValueError(f"wrong operand signature was not rejected cleanly: {errors}")
    if (work / "wrong-raw.tsv").read_bytes():
        raise ValueError("invalid signature reached execution")
    print(f"Open delegates passed for both hosts, 10 results and 5 signature rejections at {offset}")
    check_virtual(work, native, plain)
    check_interfaces(work, native, plain)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="New directory for retained inputs and traces")
    options = parser.parse_args()
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-open-delegate-"))
    try:
        verify(folder, options.native.resolve(strict=True), options.plain.resolve(strict=True))
    except BaseException:
        print("Retained inputs:", folder)
        raise
    if not options.output:
        shutil.rmtree(folder)
