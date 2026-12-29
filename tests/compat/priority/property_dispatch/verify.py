"""Exercise local and registered PropertyInfo accessors, indices and exception boundaries."""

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


# Masks encode body side effects and filter observations for the first
# input and subsequent inputs. Each reflected view starts independently.
MASKS = {
    "Title": (18, 18), "Mixed": (453, 453), "Identity": (9, 9), "Reject": (50, 50),
    "GetIndex": (23, 7), "SetIndex": (28, 12), "Get": (21, 5), "Set": (24, 8),
    "Wrapped": (84, 84), "Restricted": (31, 31), "PreparedMethod": (37, 37),
    "FirstView": (22, 6), "SecondView": (22, 6), "Missing": (71, 71), "Defaults": (23, 23),
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:Records.dll", cases / "Records.cs")
    run(work, *csc, "-target:exe", "-out:Access.dll", "-r:Records.dll", cases / "Access.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Access.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "Access.dll")
    expected = []
    for name, (first, later) in MASKS.items():
        values = [str(x ^ (later if i else first)) for i, x in enumerate(INPUTS)]
        expected.append("\t".join(("Access", name, *values)))
    check(rows == expected, "unexpected .NET dispatch, parameter writeback or filter observation")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "Records.dll"]


def property_site(app, name, offset, operation, reason):
    ids = (f"06{i:06X}" for i in range(1, app.counts[6] + 1))
    token, = [key for key in ids if app.method(key).full_name == f"Escapes::{name}"]
    method = app.method(token)
    raw = int.from_bytes(method.code[offset + 1:offset + 5], "little")
    code, reference = app.site(token, f"IL_{offset:04X}", f"{raw:08X}")
    check(raw >> 24 == 10 and code.startswith("6f") and reference == (*operation, ""), "bad property callvirt")
    owner, _, _ = app.row(10, raw & 0xffffff)
    _, type_name, namespace = app.row(1, owner >> 3)
    check((owner & 7) == 1 and (app.string(namespace), app.string(type_name)) ==
          ("System.Reflection", "PropertyInfo"), "bad reflection owner")
    return f"  invoke: 0x{token} IL_{offset:04X}: {reason} [Access.dll!Escapes.{name}]"


def escapes(work, command):
    target = fault_site(work / "Records.dll", "Remote.Fault::set_Text", 0x19, "System.ArgumentException")
    with closing(image(work / "Access.dll")) as app:
        wrapper = property_site(app, "Wrapped", 0x19, ("GetValue", "20011c1c"), WRAPPER)
        # A private setter on the owning type is outside the supported surface.
        private = property_site(app, "Private", 0x1F, ("SetValue", "2002011c1c"), "unsupported imported property accessor")
    sites = {"Direct": (6, target), "Wrapped": (6, wrapper), "Private": (5, private)}
    rows = ["\t".join(("Escapes", name, *("0" for _ in INPUTS))) for name in sites]
    rows.append(next(line for line in (work / "cases.tsv").read_text(encoding="ascii").splitlines()
                     if line.startswith("Access\tWrapped\t")))
    (work / "escapes.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    proc = subprocess.run([*command, "Access.dll", "escapes.tsv"], cwd=work, timeout=180, capture_output=True)
    errors = []
    for name, (status, site) in sites.items():
        for x in INPUTS:
            errors += [f"Escapes::{name} input={x} expected=0 actual=-2147483648 status={status}", site]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS Access::Wrapped 5", "NovaCLR priority methods=4 rows=20 exceptions=10",
    ], "wrong property rejection count or recovery")
    check(proc.stderr.decode().splitlines() == errors, "wrong exception, physical site or result sentinel")
    print("Uncaught=10 private setter rejected=5 recovery=5")


# Each target must be the actual body, including both assemblies and
# three different implementations selected from the same virtual slot.
TITLE = ["Remote.Replica::set_Title", "Remote.Replica::get_Title"]
TARGETS = {
    "Title": TITLE * 2,
    "Mixed": [f"{owner}::{op}_Item" for op in ("set", "get")
              for owner in ("Remote.Record", "Remote.Replica", "Local")],
    "Identity": ["Remote.Record::set_Payload", "Remote.Record::get_Payload"] * 2,
    "Reject": TITLE,
    "GetIndex": ["Counter::get_Item"], "SetIndex": ["Counter::set_Item"],
    "Get": ["Counter::get_Number"], "Set": ["Counter::set_Number"],
    "Wrapped": ["Remote.Fault::get_Text", "Remote.Fault::set_Text"] * 2,
    "FirstView": ["Remote.Parent::get_Signal"], "SecondView": ["Remote.Parent::get_Signal"],
    "Defaults": ["Remote.Scale::set_Item", "Remote.Scale::get_Item", "Remote.Scale::get_Item"],
}


def audit_calls(work, core_path):
    counts, active = Counter(), []
    calls = {name: [] for name in MASKS}
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "Access.dll")) as app, \
            closing(image(work / "Records.dll")) as remote:
        for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
            row = line.split("\t")
            entry, source, caller, site, operand, dest, token, target, phase = row
            if phase in ("suspend", "resume"):
                continue
            if target.startswith("System.Reflection.PropertyInfo::"):
                check(dest == CORE_SHA and core.method(token).full_name == target, "wrong PropertyInfo method")
                check(source in (CORE_SHA, app.sha), "unknown wrapper source")
                source_image = core if source == CORE_SHA else app
                code, (name, sig, _) = source_image.site(caller, site, operand)
                check(code.startswith("6f") and name == core.method(token).name and
                      sig[:4] == core.method(token).signature.hex()[:4], "wrong property call site")
                if source == CORE_SHA and phase in ("enter", "service"):
                    check(operand == token and active and active[-1][6] == caller, "wrong wrapper parent")
                if phase == "service":
                    check(token in ("0600899B", "060089A0"), "wrong abstract property service")
                    counts[token] += 1
                    continue
                check(core.method(token).ordinary_il(), "missing wrapper IL")
                if phase == "enter":
                    counts["wrapper"] += 1
            elif target == "System.Reflection.MethodBase::HandleTypeMissing":
                check(source == dest == CORE_SHA and token == "0600853A" and core.method(token).ordinary_il()
                      and core.method(token).full_name == target and active
                      and (phase != "callback" or active[-1][6] == caller)
                      and operand in ("0600899B", "060089A0") and core.site(caller, site, operand)[0].startswith("6f"),
                      "unbound missing-argument callback")
                counts[phase] += 1
            elif target.startswith(("Remote.", "Local::", "Counter::")) and "::." not in target:
                owner = remote if target.startswith("Remote.") else app
                body = owner.method(token)
                check(dest == owner.sha and body.full_name == target and body.ordinary_il(), "wrong accessor")
                if phase == "throw":
                    check(source == dest and caller == token and operand == "00000000" and active and
                          active[-1][6] == token and body.code[int(site[3:], 16)] == 0x7a, "wrong throw site")
                    counts["throw"] += 1
                    continue
                operation = "GetValue" if "::get_" in target else "SetValue"
                check(source == app.sha and app.site(caller, site, operand)[1][0] == operation,
                      "wrong user accessor source")
                if phase == "enter":
                    calls[entry.removeprefix("Access::")].append(target)
            else:
                continue
            if phase in ("enter", "callback"):
                active.append(row)
            else:
                check(phase in ("return", "unwind", "callback-return", "callback-unwind") and
                      active and active.pop()[:8] == row[:8], "unmatched accessor exit")
    check(not active, "missing accessor exit")
    for name, events in calls.items():
        check(events == TARGETS.get(name, []) * len(INPUTS), f"wrong accessor dispatch in {name}")
    check(counts == {"wrapper": 210, "0600899B": 80, "060089A0": 90, "throw": 55,
                     "callback": 20, "callback-return": 15, "callback-unwind": 5}, "unexpected property event totals")
    print("PropertyInfo wrappers=210 slots=170 accessors=145 physical throws=55 HandleTypeMissing=20")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    application = ["Access.dll", "cases.tsv"]
    rows = run(work, host, *loads, *application)
    total = f"methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)}"
    check(rows == [f"PASS Access::{name} {len(INPUTS)}" for name in MASKS] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete property invocation")
    print("Access", total)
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
    with tempfile.TemporaryDirectory(prefix="property-dispatch-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
