"""Check reflected static property initialization order, cached failures and accessor IL."""

import argparse
from collections import Counter
from contextlib import closing
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from method_delegate.verify import CORE_SHA, FX, INPUTS, SDK, Image, check, run
from reflected_exception_chain.verify import WRAPPER, fault_site, image


EXPECTED = {
    # ReadFirst retains the write from the preceding invocation.
    "Read": [x ^ (17 if i else 21) for i, x in enumerate(INPUTS)],
    # WriteFirst starts at 23. An invalid value cannot enter this setter.
    "Write": [x ^ (26 + i * 3) for i, x in enumerate(INPUTS)],
    "NoField": [x ^ 31 for x in INPUTS],
    "Relaxed": [x ^ 53 for x in INPUTS],
    "Failure": [x ^ 61 for x in INPUTS],
    "Shared": [x ^ 97 for x in INPUTS],
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:Boot.dll", cases / "Boot.cs")
    run(work, *csc, "-target:exe", "-out:Start.dll", "-r:Boot.dll", cases / "Start.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Start.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "Start.dll")
    expected = ["\t".join(("Start", name, *map(str, values))) for name, values in EXPECTED.items()]
    check(rows == expected, "unexpected .NET static property dispatch, binding or writeback")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "Boot.dll"]


def escapes(work, command):
    inner = fault_site(work / "Boot.dll", "Setup.Broken::.cctor", 0x16, "System.TypeInitializationException")
    with closing(image(work / "Start.dll")) as app:
        ids = (f"06{rid:06X}" for rid in range(1, app.counts[6] + 1))
        token, = [key for key in ids if app.method(key).full_name == "Escapes::Wrapped"]
        raw = int.from_bytes(app.method(token).code[0x20:0x24], "little")
        code, target = app.site(token, "IL_001F", f"{raw:08X}")
        check(raw >> 24 == 10 and code.startswith("6f") and target == ("SetValue", "2002011c1c", ""),
              "wrong wrapper site")
        owner, _, _ = app.row(10, raw & 0xffffff)
        _, name, namespace = app.row(1, owner >> 3)
        check((owner & 7) == 1 and (app.string(namespace), app.string(name)) ==
              ("System.Reflection", "PropertyInfo"), "wrong wrapper owner")
        outer = f"  invoke: 0x{token} IL_001F: {WRAPPER} [Start.dll!Escapes.Wrapped]"
    sites = {"Unwrapped": inner, "Wrapped": outer}
    rows = ["\t".join(("Escapes", name, *("0" for _ in INPUTS))) for name in sites]
    rows.append("\t".join(("Escapes", "Recovery", *(str(x ^ 31) for x in INPUTS))))
    (work / "escapes.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    proc = subprocess.run([*command, "Start.dll", "escapes.tsv"], cwd=work, timeout=180, capture_output=True)
    errors = []
    for name, site in sites.items():
        for x in INPUTS:
            errors += [f"Escapes::{name} input={x} expected=0 actual=-2147483648 status=6", site]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS Escapes::Recovery 5", "NovaCLR priority methods=3 rows=15 exceptions=10",
    ], "wrong failure or recovery count")
    check(proc.stderr.decode().splitlines() == errors, "wrong fault, origin or result sentinel")
    print("Uncaught=10 recovery=5")


TARGETS = {
    "Read": ["Setup.ReadFirst::get_Number", "Setup.ReadFirst::set_Number", "Setup.ReadFirst::get_Number"],
    "Write": ["Setup.WriteFirst::set_Number", "Setup.WriteFirst::get_Number"],
    "NoField": ["Setup.Constant::get_Number"] * 2,
    "Relaxed": ["Setup.Deferred::get_Literal", "Setup.Deferred::get_Value"],
    "Failure": [],
    "Shared": ["Setup.Bridge::get_Number", "Setup.Bridge::set_Number"],
}


def audit_calls(work, core_path):
    counts, active = Counter(), []
    calls = {name: [] for name in EXPECTED}
    pending = None
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "Start.dll")) as app, \
            closing(image(work / "Boot.dll")) as remote:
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
                    # A full overload can call the service without a wrapper.
                    if active:
                        check(not pending, "duplicate pending service")
                        pending = (active[0][:5], name)
                    else:
                        check(source == app.sha and entry == "Start::Failure" and name == "GetValue",
                              "unexpected direct slot")
                        counts["direct"] += 1
                    continue
                check(token in ("06008999", "0600899A", "0600899E", "0600899F") and method.ordinary_il(),
                      "wrong CoreLib wrapper")
                if phase == "enter":
                    counts[token] += 1
                elif pending:
                    check(phase == "unwind" and entry in ("Start::Write", "Start::Failure"),
                          "missing static call")
                    counts[entry] += 1
                    pending = None
            elif target.startswith("Setup.") and "::." not in target:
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
                    calls[entry.removeprefix("Start::")].append(target)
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
    check(counts == {"06008999": 45, "0600899A": 50, "0600899B": 55,
                     "0600899E": 30, "0600899F": 30, "060089A0": 30, "direct": 5,
                     "Start::Write": 10, "Start::Failure": 15}, "unexpected property event totals")
    print("PropertyInfo wrappers=155 slots=85 accessor bodies=55 rejected before body=30")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    application = ["Start.dll", "cases.tsv"]
    rows = run(work, host, *loads, *application)
    total = f"methods={len(EXPECTED)} rows={len(EXPECTED) * len(INPUTS)}"
    check(rows == [f"PASS Start::{name} {len(INPUTS)}" for name in EXPECTED] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete property invocation")
    print("Start", total)
    escapes(work, [host, *loads])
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
    with tempfile.TemporaryDirectory(prefix="property-init-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
