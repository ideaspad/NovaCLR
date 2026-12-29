"""Exercise imported filters and nested cleanup via delegates and MethodInfo.Invoke."""

import argparse
import json
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import FX, INPUTS, SDK, run
from priority_joint import check


ENTRIES = ("Replace", "Reentry", "RejectedFilter", "Ordinary", "Keep", "Guard", "Swap", "Probe")


def result(name, x):
    if name == "Guard":
        # The accepted filter precedes the inner finally. Its handler then
        # reads stage 6 and the caller sees stage 16 after the outer finally.
        return ((x + 6 + 2**31) % 2**32 - 2**31) ^ 16
    # Replace, Reentry and RejectedFilter append each observed stage
    # in base 100. The last component is a second call on the same target.
    masks = {
        "Replace": 1_02_12, "Reentry": 1_12_02_12, "RejectedFilter": 9_12_09_19,
        "Ordinary": 5_13, "Keep": 14, "Swap": 13, "Probe": 18,
    }
    return x ^ masks[name]


def verify(work, host, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:ChainLibrary.dll", cases / "ChainLibrary.cs")
    run(work, *csc, "-target:exe", "-out:ChainApp.dll", "-r:ChainLibrary.dll", cases / "ChainApp.cs")
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (work / "ChainApp.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "ChainApp.dll")
    expected = ["\t".join(("ChainApp", name, *(str(result(name, x)) for x in INPUTS))) for name in ENTRIES]
    check(rows == expected, "unexpected .NET handler selection or state after unwinding")
    (work / "trace.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    totals = f"methods={len(ENTRIES)} rows={len(INPUTS) * len(ENTRIES)}"
    actual = run(work, host, "--load", fx / "System.Private.CoreLib.dll", "--load", fx / "System.Runtime.dll",
                 "--load", "ChainLibrary.dll", "ChainApp.dll", "trace.tsv")
    check(actual == [f"PASS ChainApp::{name} {len(INPUTS)}" for name in ENTRIES] +
          [f"NovaCLR priority {totals} exceptions=0"], "unexpected imported exception outcomes")
    print(f"Imported filters and cleanup, {totals}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="exception-chain-") as root:
        verify(Path(root), args.native.resolve(strict=True), args.cases.resolve(strict=True))
