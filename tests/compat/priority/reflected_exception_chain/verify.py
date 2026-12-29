"""Exercise nested reflection faults in two application images and check uncaught IL sites."""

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


# Independent predictions for the five inputs, also checked against .NET.
# The explicit wrapper in Chain survives every reflection flag combination.
MASKS = {
    "DirectFirst": 2, "WrappedFirst": 2,
    "BothWrapped": 12, "OuterWrapped": 11, "InnerWrapped": 11, "NeitherWrapped": 10,
    "Explicit": 7, "BaseCause": 21, "Generic": 32, "Immediate": 31,
    "RejectThenRecover": 151, "Retention": 41,
}
WRAPPER = "System.Reflection.TargetInvocationException"


def image(file):
    return Image(file, sha256(file.read_bytes()).hexdigest())


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    csc = ["dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
           "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
           *(f"-r:{refs / (lib + '.dll')}" for lib in libraries)]
    run(work, *csc, "-target:library", "-out:RelayFaults.dll", cases / "RelayFaults.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": FX}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    for name, masks in (("RelayChecks", MASKS), ("TargetOnly", {"Minimal": 17})):
        run(work, *csc, "-target:exe", f"-out:{name}.dll", "-r:RelayFaults.dll", cases / f"{name}.cs")
        (work / f"{name}.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
        rows = run(work, "dotnet", "--fx-version", FX, f"{name}.dll")
        check(rows == ["\t".join((name, member, *(str(x ^ mask) for x in INPUTS)))
                       for member, mask in masks.items()], f"unexpected Microsoft results for {name}")
        (work / f"{name}.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    with closing(image(work / "TargetOnly.dll")) as minimal:
        for rid in range(1, minimal.counts[1] + 1):
            _, name, namespace = minimal.row(1, rid)
            check((minimal.string(namespace), minimal.string(name)) != ("System", "Exception"),
                  "TargetOnly must not supply a TypeRef for the callee's private cause parameter")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll", "--load", "RelayFaults.dll"]


def fault_site(file, method, offset, fault, wrapped=False):
    with closing(image(file)) as assembly:
        tokens = [f"06{rid:06X}" for rid in range(1, assembly.counts[6] + 1)]
        token, = [key for key in tokens if assembly.method(key).full_name == method]
        target = assembly.method(token)
        check(target.ordinary_il(), "missing fault body")
        if wrapped:
            check(target.code[offset] == 0x6f, "missing reflection callvirt")
            operand = int.from_bytes(target.code[offset + 1:offset + 5], "little")
            site = f"{operand:08X}"
            _, reference = assembly.site(token, f"IL_{offset:04X}", site)
            check(operand >> 24 == 10 and reference == ("Invoke", "20021c1c1d1c", ""),
                  "wrong MethodBase.Invoke overload")
            parent, _, _ = assembly.row(10, operand & 0xffffff)
            check((parent & 7) == 1, "expected framework TypeRef")
            _, name, namespace = assembly.row(1, parent >> 3)
            check((assembly.string(namespace), assembly.string(name)) == ("System.Reflection", "MethodBase"),
                  "wrong reflection owner")
        else:
            check(target.code[offset] == 0x7a, "missing physical throw")
        return f"  invoke: 0x{token} IL_{offset:04X}: {fault} [{file.name}!{target.owner}.{target.name}]"


def escapes(work, command):
    remote = work / "RelayFaults.dll"
    original = fault_site(remote, "Remote.Emitter::Relay", 0x11, "System.FormatException")
    expected = {
        "DirectCold": original,
        "DirectWarm": original,
        "Wrapped": fault_site(work / "RelayChecks.dll", "Escapes::Wrapped", 0x27, WRAPPER, True),
        "Declared": fault_site(remote, "Remote.Emitter::Chain", 0x2f, WRAPPER),
    }
    rows = ["\t".join(("Escapes", name, *("0" for _ in INPUTS))) for name in expected]
    rows.append((work / "RelayChecks.tsv").read_text(encoding="ascii").splitlines()[0])
    (work / "escapes.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    proc = subprocess.run([*command, "RelayChecks.dll", "escapes.tsv"], cwd=work, timeout=180, capture_output=True)
    errors = []
    for name, diagnostic in expected.items():
        for x in INPUTS:
            errors += [f"Escapes::{name} input={x} expected=0 actual=-2147483648 status=6", diagnostic]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS RelayChecks::DirectFirst 5", "NovaCLR priority methods=5 rows=25 exceptions=20",
    ], "incorrect uncaught count or recovery")
    check(proc.stderr.decode().splitlines() == errors, "wrong exception class, IL offset, image or result sentinel")
    print("Uncaught reflection faults with verified IL sites=20 recovery=5")


def check_audit(work, core_path):
    invokes, callbacks, throws = Counter(), Counter(), Counter()
    method = "System.Reflection.MethodBase::Invoke"
    service = (CORE_SHA, "0600852E", "IL_0006", "0600852F")
    with closing(Image(core_path, CORE_SHA)) as core, closing(image(work / "RelayFaults.dll")) as remote:
        check(core.method("0600852E").ordinary_il() and core.site(*service[1:])[0].startswith("6f"),
              "expected MethodBase.Invoke IL wrapper and physical callvirt")
        for name in ("RelayChecks", "TargetOnly"):
            stack = []
            prior = None
            with closing(image(work / f"{name}.dll")) as app:
                for line in (work / f"{name}.managed.tsv").read_text(encoding="ascii").splitlines():
                    row = line.split("\t")
                    entry, source, caller, site, operand, dest, token, target, kind = row
                    if target == method:
                        check(dest == CORE_SHA and core.method(token).full_name == target, "wrong Invoke target")
                        if source == CORE_SHA:
                            check(tuple(row[1:5]) == service and kind == "service" and stack and
                                  stack[-1][0] == entry and stack[-1][6:] == ["0600852E", method, "enter"],
                                  "unbound Invoke slot")
                        else:
                            check(source == app.sha, "wrong Invoke caller image")
                            code, (member, sig, _) = app.site(caller, site, operand)
                            arity = "05" if kind == "service" else "02"
                            check(code.startswith("6f") and member == "Invoke" and sig.startswith("20" + arity),
                                  "wrong reflected call site")
                        invokes[token, kind] += 1
                    elif target.startswith("Remote."):
                        body = remote.method(token)
                        check(dest == remote.sha and body.full_name == target and body.ordinary_il(),
                              "wrong remote target")
                        check(kind in ("throw", "enter", "return", "unwind", "callback", "callback-return",
                                       "callback-unwind"), "unexpected remote event")
                        if kind == "throw":
                            check(stack and stack[-1][5:8] == row[5:8] and source == dest and caller == token and
                                  operand == "00000000" and body.code[int(site[3:], 16)] == 0x7a, "wrong remote throw")
                            throws[token, site] += 1
                        elif kind.startswith("callback"):
                            check(tuple(row[1:5]) == service and stack, "unbound reflection callback")
                            if kind == "callback":
                                check(prior and prior[:5] == row[:5] and prior[7:] == [method, "service"],
                                      "missing callback service")
                            callbacks[kind] += 1
                        else:
                            check(source == app.sha, "wrong direct target image")
                            member = app.site(caller, site, operand)[1][0]
                            if target.endswith("::.ctor"):
                                check(member == ".ctor", "wrong constructor origin")
                            elif kind == "enter":
                                check(member == "Invoke" and prior and prior[:5] == row[:5] and
                                      prior[7:] == [method, "service"], "unbound direct target")
                    else:
                        prior = row
                        continue
                    if kind in ("enter", "callback"):
                        stack.append(row)
                    elif kind in ("return", "unwind", "callback-return", "callback-unwind"):
                        active = stack.pop() if stack else []
                        check(active[:8] == row[:8] and (active[-1] == "callback") == kind.startswith("callback"),
                              "mismatched reflected exit")
                    prior = row
            check(not stack, "missing reflected exit")
    check(invokes == {("0600852E", "enter"): 75, ("0600852E", "return"): 20,
                      ("0600852E", "unwind"): 55, ("0600852F", "service"): 140}, "wrong Invoke coverage")
    check(callbacks == {"callback": 65, "callback-return": 20, "callback-unwind": 45}, "wrong callback coverage")
    check(throws == {("06000001", "IL_0011"): 10, ("06000002", "IL_0015"): 10,
                     ("06000002", "IL_0022"): 10, ("06000002", "IL_002F"): 10,
                     ("06000003", "IL_000B"): 10, ("06000004", "IL_0006"): 5,
                     ("06000004", "IL_000C"): 5, ("06000006", "IL_0011"): 5,
                     ("06000006", "IL_001E"): 5}, "wrong remote exception path")
    print("MethodBase.Invoke wrappers=75 slots=140 callbacks=65 direct target throws=70")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    command = [host, *loads]
    for name, members in (("RelayChecks", MASKS), ("TargetOnly", ("Minimal",))):
        rows = run(work, *command, f"{name}.dll", f"{name}.tsv")
        total = f"methods={len(members)} rows={len(members) * len(INPUTS)}"
        check(rows == [f"PASS {name}::{member} {len(INPUTS)}" for member in members] +
              [f"NovaCLR priority {total} exceptions=0"], f"incomplete {name} execution")
        print(name, total)
        if audit:
            rows2 = run(work, audit, *loads, f"{name}.dll", f"{name}.tsv",
                        f"{name}.dispatch.tsv", f"{name}.managed.tsv")
            check(rows2 == rows, "audit and ordinary host results differ")
    escapes(work, command)
    if audit:
        check_audit(work, loads[1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path, help="also verify MethodBase.Invoke and remote throws")
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reflected-exceptions-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
