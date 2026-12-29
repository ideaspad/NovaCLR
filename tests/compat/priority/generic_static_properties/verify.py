"""Verify cross-image static property dispatch, storage and .cctor state per closed type."""

import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
import json
import subprocess
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import CORE_SHA, FX, INPUTS, SDK, Image, check, run
from reflected_exception_chain.verify import image


EXPECTED = {
    # Read Cell<string> first (10), then Cell<int> (20). Later calls
    # observe the values written by the previous setters (26 and 8).
    "Order": [x ^ (268 if i else 120) for i, x in enumerate(INPUTS)],
    "Typed": [x ^ 41 for x in INPUTS],
    "Mixed": [x ^ 44 for x in INPUTS],
    "Plain": [x ^ 51 for x in INPUTS],
    "Failure": [x ^ 61 for x in INPUTS],
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:Cells.dll", cases / "Cells.cs")
    run(work, *csc, "-target:exe", "-out:Closed.dll", "-r:Cells.dll", cases / "Closed.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Closed.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "Closed.dll")
    expected = ["\t".join(("Closed", name, *map(str, values))) for name, values in EXPECTED.items()]
    check(rows == expected, "unexpected .NET static property dispatch, binding or writeback")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "Cells.dll"]


TARGETS = {
    "Order": ["Remote.Cell`1::get_Number"] * 2 + ["Remote.Cell`1::set_Number"] * 2 +
             ["Remote.Cell`1::get_Number"] * 2,
    "Typed": (["Remote.Cell`1::set_Payload"] * 2 + ["Remote.Cell`1::get_Payload"] * 2) * 2,
    "Mixed": ["Remote.Cell`1::get_Stamp"] * 2,
    "Plain": ["Remote.Slot`1::set_Value"] * 2 + ["Remote.Slot`1::get_Value"] * 2,
    "Failure": ["Remote.Retry`1::get_Number"],
}


def audit_calls(work, core_path):
    counts, active = Counter(), []
    calls = {name: [] for name in EXPECTED}
    pending = None
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "Closed.dll")) as app, \
            closing(image(work / "Cells.dll")) as remote:
        for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
            row = line.split("\t")
            entry, source, caller, site, operand, dest, token, target, phase = row
            if phase in ("suspend", "resume"):
                continue
            if target.startswith("System.Reflection.PropertyInfo::"):
                method = core.method(token)
                check(dest == CORE_SHA and method.full_name == target, "wrong PropertyInfo target")
                check(source in (CORE_SHA, app.sha), "wrong wrapper image")
                source_image = core if source == CORE_SHA else app
                code, (name, sig, _) = source_image.site(caller, site, operand)
                check(code.startswith("6f") and name == method.name and sig[:4] == method.signature.hex()[:4],
                      "wrong property call site")
                if source == CORE_SHA:
                    if phase in ("enter", "service"):
                        check(operand == token and active and active[-1][6] == caller, "wrong wrapper parent")
                else:
                    check(app.method(caller).full_name == entry, "wrong application caller")
                if phase == "service":
                    check(token in ("0600899B", "060089A0") and not method.ordinary_il(), "wrong abstract slot")
                    counts[token] += 1
                    check(active and not pending, "missing wrapper or duplicate pending service")
                    pending = (active[0][:5], name)
                    continue
                check(token in ("06008999", "0600899A", "0600899E", "0600899F") and method.ordinary_il(),
                      "wrong CoreLib wrapper")
                if phase == "enter":
                    counts[token] += 1
                elif pending:
                    check(phase == "unwind" and (entry, pending[1]) in {
                        ("Closed::Plain", "SetValue"), ("Closed::Failure", "GetValue"),
                    }, "missing static call")
                    counts[entry] += 1
                    pending = None
            elif target.startswith("Remote.") and "::." not in target:
                body = remote.method(token)
                check(dest == remote.sha and body.full_name == target and body.ordinary_il() and
                      (body.flags & 0x17) == 0x16 and body.signature[0] == 0, "wrong static accessor")
                check(phase in ("enter", "return"), "unexpected accessor fault")
                operation = "GetValue" if "::get_" in target else "SetValue"
                check(source == app.sha and app.method(caller).full_name == entry and
                      app.site(caller, site, operand)[1][0] == operation, "wrong accessor source")
                if phase == "enter":
                    check(pending == (row[:5], operation), "wrong accessor service")
                    pending = None
                    calls[entry.removeprefix("Closed::")].append(target)
            else:
                continue
            if phase == "enter":
                active.append(row)
            else:
                check(phase in ("return", "unwind") and active and active.pop()[:8] == row[:8],
                      "unmatched static property exit")
    check(not active and not pending, "missing static property exit")
    for name, events in calls.items():
        check(events == TARGETS[name] * len(INPUTS), f"wrong static dispatch in {name}")
    check(counts == {"06008999": 75, "0600899A": 75, "0600899B": 75,
                     "0600899E": 50, "0600899F": 50, "060089A0": 50,
                     "Closed::Plain": 10, "Closed::Failure": 10}, "unexpected property event totals")
    print("PropertyInfo wrappers=250 slots=125 accessor bodies=105 binding failures=10 initializer failures=10")


def invalid_variable(work, command):
    # Roslyn shares the property blob between Cell<T> and Slot<T>. Mutate
    # only VAR 0 in that blob, preserving the original getter and setter.
    library = work / "Cells.dll"
    with closing(image(library)) as remote:
        _, name, index = remote.row(23, 1)
        check(remote.string(name) == "Payload" and remote.blob(index) == bytes.fromhex("08001300"),
              "unexpected generic property")
        check(remote.method("06000002").full_name == "Remote.Cell`1::set_Payload", "wrong setter")
        offset = remote.streams["#Blob"][0] + index
    raw = bytearray(library.read_bytes())
    check(raw[offset:offset + 5] == bytes.fromhex("0408001300"), "wrong VAR offset")
    raw[offset + 4] = 1
    library.write_bytes(raw)
    row = "\t".join(("Closed", "Typed", *map(str, EXPECTED["Typed"])))
    (work / "invalid.tsv").write_text(row + "\n", encoding="ascii")
    proc = subprocess.run([*command, "Closed.dll", "invalid.tsv"], cwd=work, capture_output=True, timeout=180)
    errors = []
    for x, expected in zip(INPUTS, EXPECTED["Typed"]):
        errors += [
            f"Closed::Typed input={x} expected={expected} actual=-2147483648 status=3",
            "  invoke: 0x06000002 IL_0000: invalid closed static property signature "
            "[Cells.dll!Remote.Cell`1.set_Payload]",
        ]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() ==
          ["NovaCLR priority methods=1 rows=5 exceptions=0"], "unexpected invalid property output")
    check(proc.stderr.decode().splitlines() == errors, "wrong VAR rejection, site or result sentinel")
    print("Invalid property VAR rejected=5")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    application = ["Closed.dll", "cases.tsv"]
    rows = run(work, host, *loads, *application)
    total = f"methods={len(EXPECTED)} rows={len(EXPECTED) * len(INPUTS)}"
    check(rows == [f"PASS Closed::{name} {len(INPUTS)}" for name in EXPECTED] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete property invocation")
    print("Closed", total)
    if audit:
        other = run(work, audit, *loads, *application, "dispatch.tsv", "managed.tsv")
        check(other == rows, "ordinary and audit host results differ")
        audit_calls(work, loads[1])
    invalid_variable(work, [host, *loads])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="generic-static-property-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
