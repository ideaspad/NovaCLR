"""Compare mixed string and Int32 indexers with .NET and trace their actual IL targets."""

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
from reflected_exception_chain.verify import image


def virtual_result(x):
    # Byte values were widened by setters. Each getter receives a sign-extended Int16.
    key = (x - 2 + 32768) % 65536 - 32768
    return x ^ ((17 + key) + 3 * (26 - key) + 5 * (32 + 3 * key))


MASKS = {"Nulls": 17, "Single": 43, "Defaults": 47, "Reject": 53, "Fault": 59}
EXPECTED = {"Virtual": [virtual_result(x) for x in INPUTS],
            **{name: [x ^ mask for x in INPUTS] for name, mask in MASKS.items()}}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libs)]
    run(work, *csc, "-target:library", "-out:RemoteGrid.dll", cases / "RemoteGrid.cs")
    run(work, *csc, "-target:exe", "-out:Indices.dll", "-r:RemoteGrid.dll", cases / "Indices.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "Indices.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "Indices.dll")
    expected = ["\t".join(("Indices", name, *map(str, values))) for name, values in EXPECTED.items()]
    check(rows == expected, "unexpected .NET indexer dispatch, binding or writeback")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "RemoteGrid.dll"]


def wrong_order(work, command):
    # Preserve arity and both legal tags, but permute the index list in
    # the shared property declaration only. MethodDef signatures stay intact.
    path = work / "RemoteGrid.dll"
    data = bytearray(path.read_bytes())
    with closing(image(path)) as remote:
        _, name, index = remote.row(23, 1)
        check(remote.string(name) == "Item" and remote.blob(index).hex() == "2802080e08",
              "unexpected property signature")
        offset = remote.streams["#Blob"][0] + index
    check(data[offset:offset + 6].hex() == "052802080e08", "unexpected blob encoding")
    data[offset + 4:offset + 6] = b"\x08\x0e"
    (work / "WrongOrder.dll").write_bytes(data)
    rows = (work / "cases.tsv").read_text(encoding="ascii").splitlines()
    (work / "wrong.tsv").write_text(rows[0] + "\n" + rows[2] + "\n", encoding="ascii")
    proc = subprocess.run([*command, "WrongOrder.dll", "Indices.dll", "wrong.tsv"],
                          cwd=work, timeout=180, capture_output=True)
    errors = []
    for x in INPUTS:
        errors += [
            f"Indices::Virtual input={x} expected={virtual_result(x)} actual=-2147483648 status=5",
            "  invoke: 0x06000009 IL_004B: unsupported imported property signature [Indices.dll!Indices.Virtual]",
        ]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS Indices::Single 5", "NovaCLR priority methods=2 rows=10 exceptions=0",
    ], "wrong rejection count or recovery")
    check(proc.stderr.decode().splitlines() == errors, "wrong status, location or result sentinel")
    print("Reordered indices rejected=5 recovery=5")


TARGETS = {
    "Virtual": [f"{owner}::{op}_Item" for op in ("set", "get")
                for owner in ("Remote.Grid", "Remote.Mirror", "LocalGrid")],
    "Nulls": ["Remote.Mirror::set_Item", "Remote.Mirror::get_Item"],
    "Single": ["Store::set_Item", "Store::get_Item"],
    "Defaults": ["Remote.Labels::set_Item", "Remote.Labels::get_Item"],
    "Reject": ["Remote.Mirror::set_Item"],
    "Fault": ["DoubleLabel::get_Item"] * 3,
}


def audit_calls(work, core_path):
    counts, active = Counter(), []
    calls = {name: [] for name in TARGETS}
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "Indices.dll")) as app, \
            closing(image(work / "RemoteGrid.dll")) as remote:
        for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
            row = line.split("\t")
            entry, source, caller, site, operand, dest, token, target, phase = row
            if phase in ("suspend", "resume"):
                continue
            if target.startswith("System.Reflection.PropertyInfo::"):
                method = core.method(token)
                check(dest == CORE_SHA and method.full_name == target, "wrong PropertyInfo method")
                check(source in (CORE_SHA, app.sha), "wrong wrapper source")
                source_image = core if source == CORE_SHA else app
                code, (name, sig, _) = source_image.site(caller, site, operand)
                check(code.startswith("6f") and name == method.name and sig[:4] == method.signature.hex()[:4],
                      "wrong property call site")
                if source == CORE_SHA:
                    check(operand == token and active and active[-1][6] == caller, "wrong wrapper parent")
                else:
                    check(app.method(caller).full_name == entry, "wrong application caller")
                if phase == "service":
                    check(token in ("0600899B", "060089A0") and not method.ordinary_il(), "wrong abstract slot")
                    counts[token] += 1
                    continue
                check(token in ("0600899A", "0600899F") and method.ordinary_il(), "wrong property wrapper")
                if phase == "enter":
                    counts[token] += 1
            elif target == "System.Reflection.MethodBase::HandleTypeMissing":
                check(source == dest == CORE_SHA and token == "0600853A" and core.method(token).ordinary_il()
                      and core.method(token).full_name == target and active
                      and (phase != "callback" or active[-1][6] == caller)
                      and operand in ("0600899B", "060089A0") and core.site(caller, site, operand)[0].startswith("6f"),
                      "unbound missing-argument callback")
                counts[phase] += 1
            elif target.endswith(("::get_Item", "::set_Item")):
                owner = remote if target.startswith("Remote.") else app
                body = owner.method(token)
                check(dest == owner.sha and body.full_name == target and body.ordinary_il(), "wrong accessor")
                if phase == "throw":
                    check(source == dest and caller == token and operand == "00000000" and active and
                          active[-1][5:7] == [dest, token] and body.code[int(site[3:], 16)] == 0x7a, "wrong throw site")
                    counts["throw"] += 1
                    continue
                operation = "GetValue" if "::get_" in target else "SetValue"
                check(source == app.sha and app.method(caller).full_name == entry and
                      app.site(caller, site, operand)[1][0] == operation, "wrong accessor source")
                if phase == "enter":
                    calls[entry.removeprefix("Indices::")].append(target)
                    if active:
                        check(active[-1][:5] == row[:5], "accessor belongs to a different wrapper")
                    else:
                        check(entry == "Indices::Fault", "unexpected direct accessor")
            else:
                continue
            if phase in ("enter", "callback"):
                active.append(row)
            else:
                check(phase in ("return", "unwind", "callback-return", "callback-unwind") and
                      active and active.pop()[:8] == row[:8], "unmatched accessor exit")
    check(not active, "missing accessor exit")
    for name, events in calls.items():
        check(events == TARGETS[name] * len(INPUTS), f"wrong accessor dispatch in {name}")
    check(counts == {"0600899A": 55, "0600899F": 50, "0600899B": 60, "060089A0": 50, "throw": 10,
                     "callback": 15, "callback-return": 10, "callback-unwind": 5}, "unexpected property event totals")
    print("PropertyInfo wrappers=105 slots=110 accessors=80 physical throws=10 HandleTypeMissing=15")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    application = ["Indices.dll", "cases.tsv"]
    rows = run(work, host, *loads, *application)
    total = f"methods={len(EXPECTED)} rows={len(EXPECTED) * len(INPUTS)}"
    check(rows == [f"PASS Indices::{name} {len(INPUTS)}" for name in EXPECTED] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete property invocation")
    print("Indices", total)
    wrong_order(work, [host, *loads[:-1]])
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
    with tempfile.TemporaryDirectory(prefix="string-indexers-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
