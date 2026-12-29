"""Compare static PropertyInfo calls and fault boundaries across two registered application images."""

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


def signed_i4(value):
    return (value + (1 << 31)) % (1 << 32) - (1 << 31)


EXPECTED = {
    "Scalar": [signed_i4(x + 9) for x in INPUTS],
    "Identity": [x ^ 23 for x in INPUTS],
    "Foreign": [signed_i4(3 * x + 2) for x in INPUTS],
    "Text": [x ^ 29 for x in INPUTS],
    "Binding": [x ^ 31 for x in INPUTS],
    "RemoteFault": [x ^ 37 for x in INPUTS],
    "LocalFault": [x ^ 41 for x in INPUTS],
    "Share": [signed_i4(x + 5) for x in INPUTS],
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:Shelf.dll", cases / "Shelf.cs")
    run(work, *csc, "-target:exe", "-out:StaticChecks.dll", "-r:Shelf.dll", cases / "StaticChecks.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "StaticChecks.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "StaticChecks.dll")
    expected = ["\t".join(("StaticChecks", name, *map(str, values))) for name, values in EXPECTED.items()]
    check(rows == expected, "unexpected .NET static property dispatch, binding or writeback")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "Shelf.dll"]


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
    return f"  invoke: 0x{token} IL_{offset:04X}: {reason} [StaticChecks.dll!Escapes.{name}]"


def escapes(work, command):
    target = fault_site(work / "Shelf.dll", "Remote.Shelf::set_Fault", 0x0D, "System.ArgumentException")
    with closing(image(work / "StaticChecks.dll")) as app:
        wrapper = property_site(app, "Wrapped", 0x15, ("GetValue", "20011c1c"), WRAPPER)
        # A private setter on the owning type is outside the supported surface.
        private = property_site(app, "Restricted", 0x1B, ("SetValue", "2002011c1c"), "unsupported imported property accessor")
    sites = {"Direct": (6, target), "Wrapped": (6, wrapper), "Restricted": (5, private)}
    rows = ["\t".join(("Escapes", name, *("0" for _ in INPUTS))) for name in sites]
    rows.append(next(line for line in (work / "cases.tsv").read_text(encoding="ascii").splitlines()
                     if line.startswith("StaticChecks\tForeign\t")))
    (work / "escapes.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    proc = subprocess.run([*command, "StaticChecks.dll", "escapes.tsv"], cwd=work, timeout=180, capture_output=True)
    errors = []
    for name, (status, site) in sites.items():
        for x in INPUTS:
            errors += [f"Escapes::{name} input={x} expected=0 actual=-2147483648 status={status}", site]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS StaticChecks::Foreign 5", "NovaCLR priority methods=4 rows=20 exceptions=10",
    ], "wrong property rejection count or recovery")
    check(proc.stderr.decode().splitlines() == errors, "wrong exception, physical site or result sentinel")
    print("Uncaught=10 private setter rejected=5 recovery=5")


def mismatched_instance(work, command):
    # Change the property calling convention only. Its static MethodDefs
    # and the two original call sites must stay intact.
    path = work / "StaticChecks.dll"
    data = bytearray(path.read_bytes())
    with closing(image(path)) as app:
        _, name, index = app.row(23, 1)
        check(app.string(name) == "Number" and app.blob(index).hex() == "080008", "wrong static property")
        pos = app.streams["#Blob"][0] + index
    check(data[pos:pos + 4].hex() == "03080008", "wrong signature encoding")
    data[pos + 1] |= 0x20
    (work / "Mismatch.dll").write_bytes(data)
    lines = (work / "cases.tsv").read_text(encoding="ascii").splitlines()
    (work / "mismatch.tsv").write_text(lines[0] + "\n" + lines[2] + "\n", encoding="ascii")
    proc = subprocess.run([*command, "Mismatch.dll", "mismatch.tsv"], cwd=work, timeout=180, capture_output=True)
    errors = []
    for x, result in zip(INPUTS, EXPECTED["Scalar"], strict=True):
        errors += [
            f"StaticChecks::Scalar input={x} expected={result} actual=-2147483648 status=3",
            "  invoke: 0x06000008 IL_001E: property and accessor signatures disagree [StaticChecks.dll!StaticChecks.Scalar]",
        ]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS StaticChecks::Foreign 5", "NovaCLR priority methods=2 rows=10 exceptions=0",
    ], "wrong calling convention rejection or recovery")
    check(proc.stderr.decode().splitlines() == errors, "wrong signature rejection")
    print("HasThis mismatch rejected=5 recovery=5")


TARGETS = {
    "Scalar": ["Local::set_Number", "Local::get_Number"] * 2,
    "Identity": ["Local::set_Payload", "Local::get_Payload"] * 2,
    "Foreign": ["Remote.Shelf::set_Number", "Remote.Shelf::get_Number"] * 2,
    "Text": ["Remote.Shelf::set_Title", "Remote.Shelf::get_Title"] * 2,
    "Binding": ["Remote.Shelf::set_Number", "Remote.Shelf::get_Number"] * 2,
    "RemoteFault": ["Remote.Shelf::get_Fault", "Remote.Shelf::set_Fault"] * 2 +
                   ["Remote.Shelf::set_Fault", "Remote.Shelf::get_Number"],
    "LocalFault": ["Local::get_Fault", "Local::set_Fault", "Local::set_Fault"],
    "Share": ["Remote.Shelf::set_Shared", "Remote.Shelf::get_Shared"],
}


def audit_calls(work, core_path):
    counts, active = Counter(), []
    calls = {name: [] for name in EXPECTED}
    pending = None
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "StaticChecks.dll")) as app, \
            closing(image(work / "Shelf.dll")) as remote:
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
                    pending = ((active[0] if active else row)[:5], name)
                    continue
                check(token in ("06008999", "0600899A", "0600899E", "0600899F") and method.ordinary_il(),
                      "wrong CoreLib wrapper")
                if phase == "enter":
                    counts[token] += 1
                elif pending:
                    check(phase == "unwind" and entry == "StaticChecks::Binding", "missing static call")
                    counts["binding"] += 1
                    pending = None
            elif target.startswith(("Remote.Shelf::", "Local::")) and "::." not in target:
                owner = remote if target.startswith("Remote.") else app
                body = owner.method(token)
                check(dest == owner.sha and body.full_name == target and body.ordinary_il() and
                      (body.flags & 0x17) == 0x16 and body.signature[0] == 0, "wrong static accessor")
                if phase == "throw":
                    check(source == dest and caller == token and active and active[-1][5:7] == [dest, token]
                          and operand == "00000000" and body.code[int(site[3:], 16)] == 0x7a, "wrong throw site")
                    counts["throw"] += 1
                    continue
                operation = "GetValue" if "::get_" in target else "SetValue"
                check(source == app.sha and app.method(caller).full_name == entry and
                      app.site(caller, site, operand)[1][0] == operation, "wrong accessor source")
                if phase == "enter":
                    check(pending == (row[:5], operation), "wrong accessor service")
                    pending = None
                    calls[entry.removeprefix("StaticChecks::")].append(target)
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
    check(counts == {"06008999": 65, "0600899A": 70, "0600899B": 80,
                     "0600899E": 75, "0600899F": 75, "060089A0": 90,
                     "throw": 35, "binding": 15}, "unexpected property event totals")
    print("PropertyInfo wrappers=285 slots=170 static accessors=155 physical throws=35 binding failures=15")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    application = ["StaticChecks.dll", "cases.tsv"]
    rows = run(work, host, *loads, *application)
    total = f"methods={len(EXPECTED)} rows={len(EXPECTED) * len(INPUTS)}"
    check(rows == [f"PASS StaticChecks::{name} {len(INPUTS)}" for name in EXPECTED] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete property invocation")
    print("StaticChecks", total)
    escapes(work, [host, *loads])
    mismatched_instance(work, [host, *loads])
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
    with tempfile.TemporaryDirectory(prefix="static-properties-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
