"""Run typed Type.GetProperty searches against .NET, NovaCLR and the managed IL trace."""

import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import CORE_SHA, FX, INPUTS, SDK, Image, check, run
from reflected_exception_chain.verify import image


MASKS = {
    "Local": 148, "Imported": 240, "ResultType": 37, "Miss": 71,
    "Ambiguous": 83, "Nulls": 97, "BinderConflict": 111, "Widen": 24,
    "NullEntry": 127, "Dynamic": 29, "Write": 46, "Zero": 103,
}
EXPECTED = {name: [x ^ mask for x in INPUTS] for name, mask in MASKS.items()}
EXPECTED["Dynamic"] = [x ^ (20 if x < 0 else 29) for x in INPUTS]


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:RemoteDesk.dll", cases / "RemoteDesk.cs")
    run(work, *csc, "-target:exe", "-out:Selectors.dll", "-r:RemoteDesk.dll", cases / "Selectors.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Selectors.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "Selectors.dll")
    expected = ["\t".join(("Selectors", name, *map(str, values))) for name, values in EXPECTED.items()]
    check(rows == expected, "unexpected .NET property lookup, invocation or exception")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "RemoteDesk.dll"]


# MethodDefs in the pinned x64 CoreLib. The two abstract slots resolve to
# RuntimeType.GetPropertyImpl and DefaultBinder.SelectProperty respectively.
BODIES = {
    "06000B05": 90, "06000B06": 115, "06000B07": 115, "06000B08": 115,
    "06000867": 105, "06000856": 105, "06000916": 105,
    "060087C1": 405, "060087C2": 405, "060011EA": 85,
    "060011F3": 10, "060087A6": 10, "060087E0": 10,
    "060002BC": 10, "06000878": 10, "0600076D": 5,
}
SLOTS = {
    "06000867": ("06000B08", "IL_0021", "06000B09"),
    "060011EA": ("06000867", "IL_0093", "0600881C"),
}
ACCESSORS = {
    ("Desk::get_Item", "06000001"): 5, ("Desk::get_Item", "06000002"): 12,
    ("Desk::get_Item", "06000003"): 5,
    ("Other.Remote::get_Item", "06000001"): 8, ("Other.Remote::get_Item", "06000002"): 10,
    ("Other.Remote::get_Item", "06000003"): 5,
    ("Other.Measures::get_Item", "06000008"): 5, ("Other.Measures::set_Item", "06000009"): 5,
    ("Other.Measures::get_Total", "0600000B"): 5,
}


def audit_calls(work, core_path):
    calls, hits, accessors, faults = Counter(), Counter(), Counter(), Counter()
    stack = []
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "Selectors.dll")) as app, \
            closing(image(work / "RemoteDesk.dll")) as remote:
        for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
            row = line.split("\t")
            entry, source, caller, site, operand, dest, token, target, phase = row
            if phase in ("suspend", "resume"):
                continue
            if phase == "throw":
                check(source == dest == CORE_SHA and caller == token and operand == "00000000" and
                      core.method(token).code[int(site[3:], 16)] == 0x7a, "wrong managed throw site")
                faults[entry, target] += 1
                continue
            if dest == CORE_SHA and token in BODIES:
                body = core.method(token)
                check(body.ordinary_il() and body.full_name == target, "wrong CoreLib search body")
                if phase == "enter":
                    hits[token] += 1
                    if source == app.sha:
                        code, (name, signature, _) = app.site(caller, site, operand)
                        check(app.method(caller).full_name == entry and name == "GetProperty" and
                              token in ("06000B05", "06000B06") and signature[:4] == body.signature.hex()[:4],
                              "wrong Type.GetProperty overload")
                        check(code.startswith("6f" if entry == "Selectors::Dynamic" else "28"), "wrong receiver")
                        calls[entry] += 1
                    else:
                        check(source == CORE_SHA, "unexpected binder source")
                    if token in SLOTS:
                        check((caller, site, operand) == SLOTS[token], "wrong binder call site")
                        code, (name, signature, _) = core.site(caller, site, operand)
                        check(code.startswith("6f") and name == body.name and signature == body.signature.hex() and
                              not core.method(operand).ordinary_il(), "wrong abstract slot")
            elif target.startswith(("Desk::", "Other.")) and "::." not in target:
                check(source == app.sha and app.method(caller).full_name == entry, "wrong accessor caller")
                origin = app if target.startswith("Desk::") else remote
                body = origin.method(token)
                operation = "SetValue" if "::set_" in target else "GetValue"
                check(dest == origin.sha and body.full_name == target and body.ordinary_il() and
                      app.site(caller, site, operand)[1][0] == operation, "wrong indexer source")
                if phase == "enter":
                    accessors[target, token] += 1
            else:
                continue
            if phase == "enter":
                stack.append(row[:8])
            else:
                check(phase in ("return", "unwind") and stack and stack.pop() == row[:8],
                      "unmatched managed exit or substituted service")
    check(not stack and hits == BODIES and accessors == ACCESSORS, "wrong method or accessor totals")
    expected = {"Local": 3, "Imported": 3, "ResultType": 2, "Miss": 3, "Nulls": 2, "BinderConflict": 2,
                "Widen": 2, "NullEntry": 1, "Dynamic": 1, "Write": 2, "Zero": 2}
    check(calls == {"Selectors::" + key: n * len(INPUTS) for key, n in expected.items()}, "wrong search totals")
    check(faults == {
        ("Selectors::Nulls", "System.ArgumentNullException::Throw"): 10,
        ("Selectors::NullEntry", "System.ArgumentNullException::Throw"): 5,
        ("Selectors::BinderConflict", "System.DefaultBinder::SelectProperty"): 10,
    }, "wrong property exception provenance")
    print("Type.GetProperty=115 RuntimeType.GetPropertyImpl=105 SelectProperty=85 accessors=60 throws=25")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    application = ["Selectors.dll", "cases.tsv"]
    rows = run(work, host, *loads, *application)
    total = f"methods={len(EXPECTED)} rows={len(EXPECTED) * len(INPUTS)}"
    check(rows == [f"PASS Selectors::{name} {len(INPUTS)}" for name in EXPECTED] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete property invocation")
    print("Selectors", total)
    if audit:
        other = run(work, audit, *loads, *application, "dispatch.tsv", "managed.tsv")
        check(other == rows, "ordinary and audit host results differ")
        audit_calls(work, loads[1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="indexer-overloads-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
