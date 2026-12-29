"""Compare CreateDelegate on registered closed classes with same-named peers."""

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


# Store, Recall and Reopen deliberately share one context. The final Store
# invocation binds the last input and the next entry owns no other strong root.
ENTRIES = (
    "Bound", "NonGeneric", "WrongReceiver", "Distinct", "Foreign",
    "ChildTarget", "Inherited", "Declaring", "ChildDirect", "Direct",
    "EmptyParameters", "Rebind", "WrongShape", "Definitions", "Views",
    "Store", "Recall", "Reopen", "NullNoRead", "NullRead", "OwnerMismatch",
)


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    for name in ("East", "West"):
        run(work, *csc, "-target:library", f"-out:{name}.dll", cases / "Replies.cs")
    run(work, *csc, "-target:exe", "-out:BoundApp.dll", "-r:East=East.dll", "-r:West=West.dll",
        cases / "BoundApp.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "BoundApp.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "BoundApp.dll")
    check(len(rows) == len(ENTRIES), "missing reference entries")
    values = {}
    for name, row in zip(ENTRIES, rows, strict=True):
        owner, method, *outputs = row.split("\t")
        check((owner, method) == ("BoundApp", name) and len(outputs) == len(INPUTS), "bad reference shape")
        results = tuple(map(int, outputs))
        check(len(set(results)) > 1 and all(-(1 << 31) <= n < (1 << 31) for n in results),
              f"unexpected constant or overflow in {name}")
        values[name] = row
    (work / "bound.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    (work / "missing.tsv").write_text(values["Foreign"] + "\n" + values["Bound"] + "\n", encoding="ascii")
    return sdk.parent / "shared/Microsoft.NETCore.App" / FX, values


def missing_peer(work, command, reference):
    # A load-order fallback to the matching East RID would incorrectly return
    # a value here. Exercise a valid binding in the same context immediately.
    cmd = [*command, "--load", "East.dll", "BoundApp.dll", "missing.tsv"]
    proc = subprocess.run(cmd, cwd=work, capture_output=True, timeout=180)
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS BoundApp::Bound 5", "NovaCLR priority methods=2 rows=10 exceptions=0",
    ], "missing West not rejected or Bound failed to recover")
    errors = proc.stderr.decode().splitlines()
    check(len(errors) == 2 * len(INPUTS), "incorrect missing image diagnostic count")
    expected = reference["Foreign"].split("\t")[2:]
    for i, (x, value) in enumerate(zip(INPUTS, expected, strict=True)):
        check(errors[2 * i] == f"BoundApp::Foreign input={x} expected={value} actual=-2147483648 status=5"
              and errors[2 * i + 1].startswith("  invoke: 0x06000006 IL_0000:")
              and errors[2 * i + 1].endswith("[BoundApp.dll!BoundApp.Foreign]"),
              "wrong missing image failure, modified sentinel or wrong source")
    print("Missing West rejected before execution, rows=5 recovery=5")


def verify(work, host, cases):
    fx, reference = prepare(work, cases)
    command = [host, "--load", fx / "System.Private.CoreLib.dll", "--load", fx / "System.Runtime.dll"]
    missing_peer(work, command, reference)
    for left, right in (("East", "West"), ("West", "East")):
        rows = run(work, *command, "--load", left + ".dll", "--load", right + ".dll",
                   "BoundApp.dll", "bound.tsv")
        check(rows == [f"PASS BoundApp::{name} 5" for name in ENTRIES] +
              ["NovaCLR priority methods=21 rows=105 exceptions=0"], "unexpected delegated calls")
        print(f"{left} first, methods=21 rows=105")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="closed-delegate-") as root:
        verify(Path(root), args.native.resolve(strict=True), args.cases.resolve(strict=True))
