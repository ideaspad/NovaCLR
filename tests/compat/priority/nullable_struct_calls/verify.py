"""Verify CoreLib Nullable<T> on local structs, with explicit framework dependencies."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


SOURCE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
CORE = "System.Private.CoreLib.dll"
DLL = "NullableCalls.dll"
CASES = ("Direct", "Create", "Empty", "Fallback", "Missing", "Closed", "Generic",
         "Message", "Zero", "Separate", "Roots", "Unwind", "Mixed")


def check(ok, detail):
    if not ok:
        raise ValueError(detail)


def table(path):
    return [line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines()]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(work, *args, tiered=None, status=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           {"LIB", "PLATFORM", "COMPLUS_TIEREDCOMPILATION", "DOTNET_TIEREDCOMPILATION"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    result = subprocess.run(args, cwd=work, env=env, timeout=300, capture_output=True)
    output = result.stdout.decode("utf-8").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    if result.returncode != status:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" + "\n".join(output + errors))
    return output, errors


def prepare(work):
    versions, _ = run(work, "dotnet", "--list-sdks")
    folders = [Path(row[len(SDK) + 2:-1]) for row in versions if row.startswith(f"{SDK} [")]
    if len(folders) != 1:
        raise ValueError(f"Need SDK {SDK}, found {versions}")
    csc = folders[0] / SDK / "Roslyn/bincore/csc.dll"
    refs = folders[0].parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection", "System.Linq",
                 "System.Reflection.Metadata", "System.Collections.Immutable",
                 "System.Runtime.InteropServices", "System.IO", "System.IO.FileSystem", "System.Runtime.Extensions")
    dll = work / DLL
    args = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
            "-optimize+", "-debug-", "-warnaserror+"]
    references = [f"-r:{refs / (lib + '.dll')}" for lib in libraries]
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "Cases.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    check(not errors, errors)
    repeated, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    check(repeated == rows and not errors, "Reference behavior changed with tiering disabled")
    parsed = [row.split("\t") for row in rows]
    check(tuple(row[1] for row in parsed) == CASES and
          all(len(row) == 7 and row[0] == "NullableCalls" for row in parsed), "Incomplete reference rows")
    print("reference", RUNTIME, len(rows) * len(INPUTS), "observations", digest(dll))
    return parsed


def invoke(work, label, host, runtime, core, rows, audit=False, invalid=False):
    cases = work / f"{label}.tsv"
    trace = work / f"{label}-raw.tsv"
    events = work / f"{label}-events.tsv"
    cases.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    command = [host.resolve(), "--load", runtime / "System.Runtime.dll", "--load", core, DLL, cases, trace]
    if audit:
        command.append(events)
    output, errors = run(work, *command, status=int(invalid))
    (work / f"{label}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
    expected = [] if invalid else [f"PASS NullableCalls::{row[1]} 5" for row in rows]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(INPUTS)} exceptions=0")
    check(output == expected, (label, output, errors[:4]))
    if not invalid:
        check(not errors, errors)
    print(label, output[-1])
    return table(trace), table(events) if audit else [], errors


def methods(work):
    app, core = {}, {}
    for module, token, name, arity, body in table(work / "methods.tsv"):
        check(module in (DLL, CORE), module)
        records = core if module == CORE else app
        check(token not in records, token)
        records[token] = name, int(arity), bytes.fromhex(body)
    check(len(core) == 7, "Missing CoreLib methods")
    return app, core


def dispatch(work, raw, core):
    references = {ref: (token, name) for ref, token, name, _ in table(work / "references.tsv")}
    calls = Counter()
    services = set()
    gc = Counter()
    for _, offset, opcode, operand, entry, caller in raw:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode in ("28", "73") and operand in references:
            token, name = references[operand]
            if token in core:
                calls[entry, caller, offset, operand, token] += 1
            else:
                gc[entry, name] += 1
    expected = {(f"NullableCalls::{case}", op): n * len(INPUTS)
                for case, n in (("Roots", 3), ("Unwind", 2))
                for op in ("Collect", "WaitForPendingFinalizers")}
    check(gc == expected, f"Wrong GC sequence counts {gc}")
    check(not any(key[:3] in services for key in calls), "Native replacement at a Nullable<T> call")
    check({key[4] for key in calls} == {token for token, (name, _, _) in core.items()
                                     if name.startswith("System.Nullable`1::")}, "Missing nullable overload")
    return calls


def audit(work, raw, events, path):
    app, core = methods(work)
    pending = dispatch(work, raw, core)
    app_id, core_id = digest(work / DLL), digest(path)
    stack = []
    causes = Counter()
    calls = Counter()
    for row in events:
        entry, source, caller, offset, operand, target, callee, name, action = row
        if callee not in core:
            check(not stack, "Unexpected nested managed call")
            continue
        check(target == core_id and core[callee][0] == name, f"Wrong target {name}")
        if action == "enter":
            if stack:
                check(source == core_id and entry == stack[-1][0] and caller == stack[-1][6] and
                      operand == callee, "Broken nested call chain")
                body = core[caller][2]
            else:
                key = entry, caller, offset, operand, callee
                check(source == app_id and pending[key] > 0, f"Unexpected caller {key}")
                pending[key] -= 1
                body = app[caller][2]
            il = int(offset[3:], 16)
            check(body[il] in (0x28, 0x73) and body[il + 1:il + 5] == int(operand, 16).to_bytes(4, "little"),
                  f"Wrong caller IL {row}")
            calls[name, core[callee][1]] += 1
            stack.append(row[:-1])
        else:
            check(action in ("return", "unwind") and stack and row[:-1] == stack.pop(), "Unbalanced calls")
            if action == "unwind":
                causes[entry, name] += 1
    check(not stack and not any(pending.values()), "Missing managed calls or returns")
    value = "System.Nullable`1::"
    helper = "System.ThrowHelper::ThrowInvalidOperationException_InvalidOperation_NoValue"
    resource = "System.SR::get_InvalidOperation_NoValue"
    faults = ("Missing", "Message", "Unwind")
    expected = {(f"NullableCalls::{case}", method): len(INPUTS)
                for case in faults for method in (value + "get_Value", helper)}
    check(causes == expected, f"Wrong exception path {causes}")
    counts = {(value + ".ctor", 1): 53, (value + "get_HasValue", 0): 30, (value + "get_Value", 0): 55,
              (value + "GetValueOrDefault", 0): 15, (value + "GetValueOrDefault", 1): 25,
              (helper, 0): 15, (resource, 0): 15}
    check(calls == counts, f"Wrong CoreLib methods {calls}")
    print("CoreLib calls", sum(calls.values()), "including", calls[helper, 0], "exception paths")


def controls(work, host, runtime):
    # A disposable copy retains the method tokens and MVID. Flip the actual
    # fallback branch, then use the Boolean field in place of the T field.
    app, core = methods(work)
    token, il = next((key, body) for key, (name, argc, body) in core.items()
                     if name.endswith("::GetValueOrDefault") and argc == 1)
    original = (runtime / CORE).read_bytes()
    check(original.count(il) == 1 and il[:2] == b"\x02\x7b" and il[6:12] == b"\x2d\x02\x03\x2a\x02\x7b",
          "Unknown fallback body")
    changes = {"branch": il[:6] + b"\x2c" + il[7:], "field": il[:12] + il[2:6] + il[16:]}
    for tag, replacement in changes.items():
        folder = work / tag
        folder.mkdir()
        copy = folder / CORE
        copy.write_bytes(original.replace(il, replacement))
        invalid = tag == "field"
        answers = ["0"] * len(INPUTS) if invalid else [str(~x ^ 19) for x in INPUTS]
        rows = [["NullableCalls", "Fallback", *answers]]
        _, events, errors = invoke(work, tag, host, runtime, copy, rows, audit=True, invalid=invalid)
        if invalid:
            method, body = next((key, body) for key, (name, _, body) in app.items()
                                if name == "NullableCalls::Fallback")
            member = next(key for key, callee, _, _ in table(work / "references.tsv")
                          if callee == token and b"\x28" + int(key, 16).to_bytes(4, "little") in body)
            offset = body.index(b"\x28" + int(member, 16).to_bytes(4, "little"))
            wanted = []
            for x in INPUTS:
                wanted.extend([f"NullableCalls::Fallback input={x} expected=0 actual=-2147483648 status=5",
                               f"  invoke: 0x{method} IL_{offset:04X}: unsupported linked nullable body "
                               f"[{DLL}!NullableCalls.Fallback]"])
            check(not events and errors == wanted, f"Unexpected malformed body execution {errors[:2]}")
        else:
            targets = [row for row in events if row[6] == token]
            check(len(targets) == 2 * len(INPUTS) and {row[5] for row in targets} == {digest(copy)},
                  "Changed body did not execute")
    print("Verified changed fallback results and pre-execution rejection of the wrong field")


def verify(work, options):
    rows = prepare(work)
    runtime = options.runtime.resolve(strict=True)
    core = runtime / CORE
    for label, host in (("plain", options.plain), ("trace", options.native), ("audit", options.audit)):
        raw, events, _ = invoke(work, label, host, runtime, core, rows, audit=label == "audit")
        if label == "audit":
            audit(work, raw, events, core)
        elif label == "trace":
            dispatch(work, raw, methods(work)[1])
        else:
            check(not raw, "Unexpected plain trace")
    controls(work, options.audit, runtime)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--audit", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path, help="Microsoft.NETCore.App 10.0.14 directory")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-nullable-calls-") as temp:
            verify(Path(temp), args)
