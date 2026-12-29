"""Compare cross-assembly interface property virtual/explicit/default dispatch to pinned .NET 10.0.14."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
LIBRARIES = ("Contracts.dll", "Twin.dll", "Receivers.dll")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
ENTRIES = (
    "Implicit", "Explicit", "ReadOnly", "Indexers", "Reference",
    "Override", "HiddenSlot", "Remap", "AbstractImpl", "LocalContract",
    "Forward", "CallerBody", "CallerOverride",
    "DefaultHierarchy", "CrossAssemblyDefault", "ClassBeatsDefault",
    "AmbiguityReject", "ReabstractionReject",
    "TwinIdentity", "Null", "Control",
)


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def run(work, label, command, failure=False):
    env = dict(os.environ, DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    proc = subprocess.run([str(c) for c in command], cwd=work, env=env, capture_output=True, timeout=180)
    (work / (label + ".out")).write_bytes(proc.stdout)
    (work / (label + ".err")).write_bytes(proc.stderr)
    require(proc.returncode == int(failure) and (failure or not proc.stderr),
            f"{label} exit {proc.returncode}, inspect {work}/{label}.out and .err")
    return proc.stdout.decode("utf-8").splitlines(), proc.stderr.decode("utf-8").splitlines()


def loads(libraries):
    return [arg for lib in libraries for arg in ("--load", lib)]


def prepare(work):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    common = [
        dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-parallel-",
        "-warnaserror+", "-deterministic+", "-optimize+", "-r:" + str(ref / "System.Runtime.dll"),
    ]
    # Build compile-time Contracts.dll and Twin.dll (no conflict/reabstraction yet),
    # then compile Receivers.dll and Cases.dll against them, and finally rebuild runtime
    # Contracts.dll + Twin.dll with RUNTIME_CONFLICT to produce real cross-assembly
    # diamond ambiguity and explicit reabstraction.
    run(work, "contracts-build", common + ["-target:library", "-out:Contracts.dll", HERE / "Contracts.cs"])
    run(work, "twin-build", common + ["-target:library", "-out:Twin.dll", HERE / "Contracts.cs"])
    refs = ["-r:Contracts.dll", "-r:Twin=Twin.dll"]
    run(work, "receivers", common + refs + ["-target:library", "-out:Receivers.dll", HERE / "Receivers.cs"])
    run(work, "cases", common + refs + [
        "-r:Receivers.dll", "-r:" + str(ref / "System.Console.dll"),
        "-target:exe", "-out:Cases.dll", HERE / "Cases.cs",
    ])
    run(work, "contracts", common + [
        "-target:library", "-define:RUNTIME_CONFLICT", "-out:Contracts.dll", HERE / "Contracts.cs",
    ])
    run(work, "twin", common + [
        "-target:library", "-define:RUNTIME_CONFLICT", "-out:Twin.dll", HERE / "Contracts.cs",
    ])
    options = {
        "tfm": "net10.0",
        "framework": {"name": "Microsoft.NETCore.App", "version": RUNTIME},
        "rollForward": "Disable",
    }
    (work / "Cases.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="ascii")
    rows, _ = run(work, "reference", [dotnet, "--fx-version", RUNTIME, "Cases.dll"])
    require(len(rows) == len(ENTRIES), f"Expected {len(ENTRIES)} rows, got {len(rows)}")
    for name, row in zip(ENTRIES, rows, strict=True):
        owner, method, *values = row.split("\t")
        require(
            (owner, method) == ("PropertyCases", name)
            and len(values) == len(INPUTS)
            and all(-(2**31) <= int(n) < 2**31 for n in values),
            row,
        )
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    (work / "recover.tsv").write_text(rows[0] + "\n" + rows[-1] + "\n", encoding="ascii")
    twin_row = next(r for r in rows if r.startswith("PropertyCases\tTwinIdentity\t"))
    (work / "twin-recover.tsv").write_text(twin_row + "\n" + rows[-1] + "\n", encoding="ascii")
    (work / "wrong").mkdir()
    run(work, "mismatch", common + [
        "-target:library", "-define:MISMATCH", "-define:RUNTIME_CONFLICT",
        "-out:wrong/Contracts.dll", HERE / "Contracts.cs",
    ])
    return rows


def check_refusal(work, label, host, libraries, reference_row, tsv="recover.tsv",
                  entry_name="Implicit", status=5, reason=None):
    out, err = run(work, label, [host, *loads(libraries), "Cases.dll", tsv], failure=True)
    require(out == ["PASS PropertyCases::Control 5", "NovaCLR priority methods=2 rows=10 exceptions=0"],
            f"{label}: unexpected recovery stdout {out}")
    require(len(err) == 10, f"{label}: expected 10 error lines, got {len(err)}")
    values = reference_row.split("\t")[2:]
    for i, (x, wanted) in enumerate(zip(INPUTS, values, strict=True)):
        sentinel = 2**31 - 1 if int(wanted) == -(2**31) else -(2**31)
        expected = f"PropertyCases::{entry_name} input={x} expected={wanted} actual={sentinel} status={status}"
        require(err[2 * i] == expected, f"{label}: mismatch at input {x}: {err[2 * i]} != {expected}")
        require(f"[Cases.dll!PropertyCases.{entry_name}]" in err[2 * i + 1],
                f"{label}: missing caller site in {err[2 * i + 1]}")
        if reason:
            require(reason in err[2 * i + 1], f"{label}: missing reason {reason!r} in {err[2 * i + 1]}")


def check_managed(work, trace):
    images = {hashlib.sha256(path.read_bytes()).hexdigest(): path.name for path in work.glob("*.dll")}
    calls = Counter()
    throws = Counter()
    unwinds = Counter()
    stack = []
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, source, caller, site, operand, target, token, method, action = line.split("\t")
        src_name = images[source]
        dst_name = images[target]
        require(src_name in ("Cases.dll", "Receivers.dll", "Contracts.dll", "Twin.dll"),
                f"Unexpected source image {src_name} in {line}")
        require(dst_name in ("Cases.dll", "Receivers.dll", "Contracts.dll", "Twin.dll"),
                f"Unexpected target image {dst_name} in {line}")
        edge = (entry, source, caller, site, operand, target, token, method)
        if action == "enter":
            stack.append(edge)
            if not method.endswith("::.ctor"):
                calls[(dst_name, method)] += 1
        elif action == "throw":
            require(stack and stack[-1][0] == entry and stack[-1][5] == target and stack[-1][6] == token,
                    f"Unexpected throw outside active frame in {line}")
            throws[(entry, dst_name, method)] += 1
        elif action in ("return", "unwind"):
            require(stack and stack.pop() == edge, f"Mismatched {action} in {line}")
            if action == "unwind":
                unwinds[(entry, dst_name, method)] += 1
        else:
            raise ValueError(f"Unexpected action {action} in {line}")
    require(not stack, f"Unbalanced managed call stack: {stack}")
    # Verify real cross-image execution across Contracts.dll, Twin.dll, Receivers.dll, and Cases.dll.
    expected_present = [
        ("Contracts.dll", "PropertyContracts.IDefault::get_Value"),
        ("Contracts.dll", "PropertyContracts.IDefault::set_Value"),
        ("Contracts.dll", "PropertyContracts.IDefault::get_Computed"),
        ("Contracts.dll", "PropertyContracts.ILeft::PropertyContracts.IDefault.get_Value"),
        ("Contracts.dll", "PropertyContracts.IJoin::PropertyContracts.IDefault.get_Value"),
        ("Contracts.dll", "PropertyContracts.IRestore::PropertyContracts.IDefault.get_Value"),
        ("Contracts.dll", "PropertyContracts.IFilled::PropertyContracts.IAbstractSlot.get_Tag"),
        ("Receivers.dll", "PropertyReceivers.IRemoteSub::PropertyContracts.IDefault.get_Value"),
        ("Receivers.dll", "PropertyReceivers.IRemoteHidden::PropertyContracts.IDefault.get_Value"),
        ("Receivers.dll", "PropertyReceivers.Split::PropertyContracts.ICell.get_Value"),
        ("Receivers.dll", "PropertyReceivers.Child::get_Value"),
        ("Twin.dll", "PropertyContracts.IRight::PropertyContracts.IDefault.get_Value"),
        ("Cases.dll", "CallerDefault::get_Base"),
        ("Cases.dll", "CallerSubImpl::get_Base"),
    ]
    for key in expected_present:
        require(calls[key] > 0, f"Missing expected cross-image call {key} in managed trace")
    # Default Computed -> Value throws and unwinds cleanly on both Ambiguous and Reabstracted receivers.
    for entry_name in ("PropertyCases::AmbiguityReject", "PropertyCases::ReabstractionReject"):
        key = (entry_name, "Contracts.dll", "PropertyContracts.IDefault::get_Computed")
        require(throws[key] == 5, f"Expected 5 throws for {key}, got {throws}")
        require(unwinds[key] == 5, f"Expected 5 unwinds for {key}, got {unwinds}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    work.mkdir(parents=True)
    rows = prepare(work)
    expected = [f"PASS PropertyCases::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * 5} exceptions=0")

    for mode, host in [("plain", args.plain), ("trace", args.native), ("audit", args.audit)]:
        if not host:
            continue
        events = None
        for order, libraries in enumerate([LIBRARIES, LIBRARIES[::-1]]):
            prefix = f"{mode}-{order}"
            output = [] if mode == "plain" else [prefix + "-trace.tsv"]
            if mode == "audit":
                output.append(prefix + "-managed.tsv")
            out, _ = run(work, prefix, [host.resolve(strict=True), *loads(libraries), "Cases.dll", "cases.tsv", *output])
            require(out == expected, f"{prefix}: unexpected output {out}")
            current = [(work / file).read_bytes() for file in output]
            require(all(current) and (events is None or events == current),
                    f"{prefix}: missing or load-order-dependent trace output")
            events = current
            if mode == "audit":
                check_managed(work, work / output[-1])
        print(mode, len(rows) * 5, "comparisons per load order, both orders passed")

    if args.baseline:
        out, err = run(work, "baseline", [args.baseline.resolve(strict=True), *loads(LIBRARIES), "Cases.dll", "cases.tsv"], failure=True)
        require(out == ["PASS PropertyCases::Control 5", f"NovaCLR priority methods={len(rows)} rows={len(rows) * 5} exceptions=0"],
                f"baseline: unexpected output {out}")
        require(len(err) == (len(rows) - 1) * 10, f"baseline: expected {(len(rows) - 1) * 10} error lines, got {len(err)}")
        print("baseline rejected", len(rows) - 1, "entries and recovered Control")

    plain = args.plain.resolve(strict=True)
    twin_row = next(r for r in rows if r.startswith("PropertyCases\tTwinIdentity\t"))
    check_refusal(work, "absent", plain, LIBRARIES[1:], rows[0], status=5, reason="unbound external method")
    check_refusal(work, "noimpl", plain, LIBRARIES[:-1], rows[0], status=5)
    check_refusal(work, "wrong", plain, ("wrong/Contracts.dll", *LIBRARIES[1:]), rows[0],
                  status=4, reason="missing imported interface method")
    check_refusal(work, "notwin", plain, ("Contracts.dll", "Receivers.dll"), twin_row,
                  tsv="twin-recover.tsv", entry_name="TwinIdentity", status=5)
    print("refusal + recovery checks passed (absent, noimpl, wrong, notwin): 20 rejections, 20 recoveries")


if __name__ == "__main__":
    main()
