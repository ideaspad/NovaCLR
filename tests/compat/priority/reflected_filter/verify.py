"""Compare caller filter ordering and first-chance delivery across reflected invocations."""

import argparse
import json
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import FX, INPUTS, SDK, run
from priority_joint import check


# Single and Across deliberately share a method and runtime context.
# Peer has the same MethodDef RID in a different registered assembly.
# Each pair holds the XOR masks for the first input and subsequent inputs.
MASKS = {
    "Single": (23, 7),
    "Across": (7, 7),
    "Peer": (23, 7),
    "Pair": (23, 7),
    "Conversion": (7, 7),
    "Notification": (40, 24),
}


def verify(work, host, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    for name in ("Left", "Right"):
        run(work, *csc, "-target:library", f"-out:{name}.dll",
            cases / "ColdTargets.cs")
    run(work, *csc, "-target:exe", "-out:ColdApp.dll", "-r:Left=Left.dll", "-r:Right=Right.dll",
        cases / "ColdApp.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "ColdApp.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "ColdApp.dll")
    expected = []
    for name, (first, later) in MASKS.items():
        values = [str(x ^ (later if index else first)) for index, x in enumerate(INPUTS)]
        expected.append("\t".join(("ColdApp", name, *values)))
    check(rows == expected, "unexpected .NET filter, cleanup or first-chance behavior")
    (work / "trace.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    command = [host, "--load", fx / "System.Private.CoreLib.dll", "--load", fx / "System.Runtime.dll"]
    totals = f"methods={len(MASKS)} rows={len(INPUTS) * len(MASKS)}"
    for left, right in (("Left", "Right"), ("Right", "Left")):
        actual = run(work, *command, "--load", f"{left}.dll", "--load", f"{right}.dll",
                     "ColdApp.dll", "trace.tsv")
        check(actual == [f"PASS ColdApp::{name} {len(INPUTS)}" for name in MASKS] +
              [f"NovaCLR priority {totals} exceptions=0"], "unexpected reflected invocation outcomes")
        print(f"{left} first, {totals}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reflected-filter-") as root:
        verify(Path(root), args.native.resolve(strict=True), args.cases.resolve(strict=True))
