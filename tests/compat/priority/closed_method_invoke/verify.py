"""Compare MethodInfo.Invoke with registered receivers and versioned peers."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import FX, INPUTS, SDK, run
from priority_joint import check


ENTRIES = (
    "Read", "Direct", "Echo", "Peek", "Mutate", "Distinct", "Images", "WrongTarget",
    "Arguments", "Inherited", "Factory", "Wrapped", "Checked", "Two", "Filter",
    "Mixed", "Select", "Mark",
)


def expected(name, x):
    def signed32(value):
        return ((value + 2**31) % 2**32) - 2**31

    if name == "Images":
        # Read on East, Read on West, and the version-specific West Stamp.
        return signed32((x ^ 47) * 31 + 2 * (x ^ 29))
    if name in ("Mixed", "Two"):
        return signed32(x + (3 if name == "Mixed" else 17))
    masks = {
        "Read": 5, "Direct": 5, "Echo": 0, "Peek": 7, "Mutate": 0, "Distinct": 83,
        "WrongTarget": 3, "Arguments": 15, "Inherited": 0, "Factory": 27, "Wrapped": 3,
        "Checked": 7 ^ 3, "Filter": 7, "Select": 0, "Mark": 0,
    }
    return x ^ masks[name]


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    for name in ("East", "West"):
        run(work, *csc, "-target:library", f"-define:{name.upper()}", f"-out:{name}.dll",
            cases / "InvokeTargets.cs")
    # Same simple name and MethodDef RIDs as West, different AssemblyVersion
    # and Stamp implementation. Verify that either registration order maps to the correct body.
    (work / "wrong").mkdir()
    run(work, *csc, "-target:library", "-define:EAST", "-out:wrong/West.dll", cases / "InvokeTargets.cs")
    run(work, *csc, "-target:exe", "-out:InvokeApp.dll", "-r:East=East.dll", "-r:West=West.dll",
        cases / "InvokeApp.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "InvokeApp.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "InvokeApp.dll")
    check(len(rows) == len(ENTRIES), "missing reference entries")
    values = {}
    for name, row in zip(ENTRIES, rows, strict=True):
        owner, method, *outputs = row.split("\t")
        check((owner, method) == ("InvokeApp", name) and len(outputs) == len(INPUTS), "bad reference shape")
        results = tuple(map(int, outputs))
        check(results == tuple(expected(name, x) for x in INPUTS), f"unexpected .NET result for {name}")
        values[name] = row
    (work / "invoke.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    (work / "missing.tsv").write_text(values["Images"] + "\n" + values["Read"] + "\n", encoding="ascii")
    return sdk.parent / "shared/Microsoft.NETCore.App" / FX, values


def missing_peer(work, command, reference, wrong):
    # A load-order fallback to the matching East RID would incorrectly return
    # a value here. Exercise a valid binding in the same context immediately.
    cmd = [*command, "--load", "East.dll", *wrong, "InvokeApp.dll", "missing.tsv"]
    proc = subprocess.run(cmd, cwd=work, capture_output=True, timeout=180)
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS InvokeApp::Read 5", "NovaCLR priority methods=2 rows=10 exceptions=0",
    ], "missing West not rejected or Read failed to recover")
    errors = proc.stderr.decode().splitlines()
    check(len(errors) == 2 * len(INPUTS), "incorrect missing image diagnostic count")
    wanted = reference["Images"].split("\t")[2:]
    for i, (x, value) in enumerate(zip(INPUTS, wanted, strict=True)):
        check(errors[2 * i] == f"InvokeApp::Images input={x} expected={value} actual=-2147483648 status=5"
              and errors[2 * i + 1].startswith("  invoke: 0x06000008 IL_0000:")
              and errors[2 * i + 1].endswith("[InvokeApp.dll!InvokeApp.Images]"),
              "wrong missing image failure, modified sentinel or wrong source")
    print(f"Missing West 2.4.0.0, wrong version present={bool(wrong)}, rejected=5 recovery=5")


def verify(work, host, cases):
    fx, reference = prepare(work, cases)
    command = [host, "--load", fx / "System.Private.CoreLib.dll", "--load", fx / "System.Runtime.dll"]
    missing_peer(work, command, reference, ())
    missing_peer(work, command, reference, ("--load", "wrong/West.dll"))
    orders = (
        ("East", "West"), ("West", "East"),
        ("East", "wrong/West", "West"), ("East", "West", "wrong/West"),
    )
    for order in orders:
        images = [arg for name in order for arg in ("--load", f"{name}.dll")]
        rows = run(work, *command, *images, "InvokeApp.dll", "invoke.tsv")
        totals = f"methods={len(ENTRIES)} rows={len(ENTRIES) * len(INPUTS)}"
        check(rows == [f"PASS InvokeApp::{name} {len(INPUTS)}" for name in ENTRIES] +
              [f"NovaCLR priority {totals} exceptions=0"], "unexpected reflected calls")
        print(f"{order} {totals}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="closed-invoke-") as root:
        verify(Path(root), args.native.resolve(strict=True), args.cases.resolve(strict=True))
