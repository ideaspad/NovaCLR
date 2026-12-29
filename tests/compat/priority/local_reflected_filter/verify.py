"""Compare first and prepared MethodBase.Invoke calls in the same application image."""

import argparse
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


# XOR masks for the first and subsequent inputs. Shared reuses Optional's
# declaration. Dispatch uses Base's declaration with a different implementation.
# View and Override each start with their own RuntimeMethodInfo.
MASKS = {
    "Optional": (103, 23), "Shared": (23, 23), "View": (27, 11),
    "Empty": (29, 13), "Pair": (28, 12), "Convert": (9, 9),
    "Wrapped": (35, 19), "Static": (21, 5), "Nested": (127, 31),
    "Base": (20, 4), "Dispatch": (8, 8), "Override": (24, 8), "Identity": (22, 6),
}


def prepare(work, cases):
    sdk, = [Path(line[len(SDK) + 2:-1]) for line in run(work, "dotnet", "--list-sdks")
            if line.startswith(f"{SDK} [")]
    refs = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libs = ("System.Runtime", "System.Console", "System.Reflection", "System.Collections")
    run(work, "dotnet", sdk / SDK / "Roslyn/bincore/csc.dll", "-nologo", "-noconfig", "-nostdlib+",
        "-langversion:14", "-optimize+", "-deterministic+", "-debug-", "-warnaserror+",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libs), "-target:exe", "-out:LocalChecks.dll",
        cases / "LocalChecks.cs")
    options = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX}}
    (work / "LocalChecks.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf8")
    rows = run(work, "dotnet", "--fx-version", FX, "LocalChecks.dll")
    expected = []
    for name, (first, later) in MASKS.items():
        values = [str(x ^ (later if i else first)) for i, x in enumerate(INPUTS)]
        expected.append("\t".join(("LocalChecks", name, *values)))
    check(rows == expected, "unexpected .NET filter order, cleanup, identity or notifications")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    fx = sdk.parent / "shared/Microsoft.NETCore.App" / FX
    core = fx / "System.Private.CoreLib.dll"
    check(sha256(core.read_bytes()).hexdigest() == CORE_SHA, "unexpected CoreLib")
    return ["--load", core, "--load", fx / "System.Runtime.dll"]


def escapes(work, command):
    app = work / "LocalChecks.dll"
    sites = {
        "Direct": fault_site(app, "Cell::Fail", 0x0A, "System.InvalidOperationException"),
        "Wrapped": fault_site(app, "Escapes::Wrapped", 0x28, WRAPPER, True),
    }
    # Direct warms Cell.Fail before the next entry. Recovery must stay warm.
    rows = ["\t".join(("Escapes", name, *("0" for _ in INPUTS))) for name in sites]
    rows.append((work / "cases.tsv").read_text(encoding="ascii").splitlines()[1])
    (work / "escapes.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    proc = subprocess.run([*command, app, "escapes.tsv"], cwd=work, timeout=180, capture_output=True)
    errors = []
    for name, site in sites.items():
        for x in INPUTS:
            errors += [f"Escapes::{name} input={x} expected=0 actual=-2147483648 status=6", site]
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() == [
        "PASS LocalChecks::Shared 5", "NovaCLR priority methods=3 rows=15 exceptions=10",
    ], "unexpected uncaught count or recovery")
    check(proc.stderr.decode().splitlines() == errors, "wrong uncaught exception, physical site or sentinel")
    print("Local reflection uncaught=10 recovery=5")


def check_audit(work, core_path):
    wrapper, slot = "0600852E", "0600852F"
    invoke = "System.Reflection.MethodBase::Invoke"
    service = (CORE_SHA, wrapper, "IL_0006", slot)
    expected, observed = [], []
    for name in MASKS:
        direct = ["direct"] * (2 if name == "Nested" else 1)
        bound = ["enter", "service", "unwind"]
        if name == "Wrapped":
            events = ["enter", "service", "callback", "callback-unwind", "unwind"]
        else:
            events = bound * {"Pair": 2, "Convert": 1}.get(name, 0) + direct
        expected.extend((f"LocalChecks::{name}", event) for event in events * len(INPUTS))
    with closing(image(work / "LocalChecks.dll")) as app, closing(Image(core_path, CORE_SHA)) as core:
        check(core.method(wrapper).ordinary_il() and core.site(*service[1:])[0].startswith("6f"),
              "missing MethodBase.Invoke IL wrapper or callvirt")
        for line in (work / "managed.tsv").read_text(encoding="ascii").splitlines():
            entry, source, caller, site, operand, dest, token, target, kind = line.split("\t")
            if target == invoke:
                check(dest == CORE_SHA and core.method(token).full_name == invoke, "wrong MethodBase.Invoke")
                if source == CORE_SHA:
                    check((source, caller, site, operand) == service and token == slot and kind == "service",
                          "unexpected abstract dispatch")
                else:
                    check(source == app.sha, "wrong reflection caller")
                    code, (member, sig, _) = app.site(caller, site, operand)
                    check(code.startswith("6f") and member == "Invoke", "expected reflection callvirt")
                    if token == slot:
                        check(kind == "service" and sig.startswith("2005"), "unexpected direct Invoke signature")
                        kind = "direct"
                    else:
                        check(token == wrapper and sig == "20021c1c1d1c" and kind in ("enter", "unwind"),
                              "unexpected wrapper call")
            elif target.startswith(("Cell::", "Child::")):
                check((source, caller, site, operand) == service and dest == app.sha and
                      app.method(token).full_name == target == "Cell::Wrapped" and app.method(token).ordinary_il() and
                      kind in ("callback", "callback-unwind"), "wrong reflected callback")
            else:
                continue
            observed.append((entry, kind))
    check(observed == expected, "wrong reflected call order or callback on rejected arguments")
    print("MethodBase.Invoke wrappers=20 direct=65 slots=85 callbacks=5")


def verify(work, host, cases, audit=None):
    loads = prepare(work, cases)
    app = ["LocalChecks.dll", "cases.tsv"]
    rows = run(work, host, *loads, *app)
    total = f"methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)}"
    check(rows == [f"PASS LocalChecks::{name} {len(INPUTS)}" for name in MASKS] +
          [f"NovaCLR priority {total} exceptions=0"], "incomplete local reflection execution")
    print("LocalChecks", total)
    escapes(work, [host, *loads])
    if audit:
        other = run(work, audit, *loads, *app, "dispatch.tsv", "managed.tsv")
        check(rows == other, "audit and ordinary host results differ")
        check_audit(work, loads[1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--cases", type=Path, default=HERE)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="local-reflected-filter-") as folder:
        verify(Path(folder), args.native.resolve(strict=True), args.cases.resolve(strict=True),
               args.audit.resolve(strict=True) if args.audit else None)
