"""Verify CoreLib Nullable<T> vectors of Int32 and Int64 with the registered implementation."""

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
DLL = "NullableVectors.dll"
CASES = ("Copy", "Parameter", "Return", "Element", "Reset", "Wide", "Missing", "Bounds", "NullArray",
         "Nested", "Zero", "Alias", "WideAlias", "NullElement", "Empty")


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
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "NullableVectors.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework, "rollForward": "Disable"}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    check(not errors, errors)
    repeated, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    check(repeated == rows and not errors, "Reference behavior changed with tiering disabled")
    parsed = [row.split("\t") for row in rows]
    check(tuple(row[1] for row in parsed) == CASES and
          all(len(row) == 7 and row[0] == "NullableVectors" for row in parsed), "Incomplete reference rows")
    print("reference", RUNTIME, len(rows) * len(INPUTS), "observations", digest(dll))
    return parsed


def invoke(work, label, host, runtime, core, rows, audit=False):
    cases = work / f"{label}.tsv"
    trace = work / f"{label}-raw.tsv"
    events = work / f"{label}-events.tsv"
    cases.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    command = [host.resolve(), "--load", runtime / "System.Runtime.dll", "--load", core, DLL, cases, trace]
    if audit:
        command.append(events)
    output, errors = run(work, *command, status=0)
    (work / f"{label}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
    expected = [f"PASS NullableVectors::{row[1]} 5" for row in rows]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(INPUTS)} exceptions=0")
    check(output == expected, (label, output, errors[:4]))
    check(not errors, errors)
    print(label, output[-1])
    return table(trace), table(events) if audit else []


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
    references = {ref: (token, owner) for ref, token, owner in table(work / "references.tsv")}
    pending = Counter()
    calls = Counter()
    services = set()
    for _, offset, opcode, operand, entry, caller in raw:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode in ("28", "73") and operand in references:
            token, owner = references[operand]
            name, arity, _ = core[token]
            calls[owner, name.split("::")[1], arity] += 1
            pending[entry, caller, offset, operand, token] += 1
    expected = {}
    for owner, counts in (("Int32", (45, 15, 40, 0, 36)), ("Int64", (25, 30, 25, 5, 10))):
        methods = ((".ctor", 1), ("get_HasValue", 0), ("get_Value", 0),
                   ("GetValueOrDefault", 0), ("GetValueOrDefault", 1))
        expected.update({(owner, name, arity): count for (name, arity), count in zip(methods, counts) if count})
    check(calls == expected, f"Wrong scalar call counts {calls}")
    check(not any(key[:3] in services for key in pending), "Native replacement at nullable call")
    return pending


def audit(work, raw, events, path):
    app, core = methods(work)
    pending = dispatch(work, raw, core)
    app_id, core_id = digest(work / DLL), digest(path)
    stack = []
    causes = Counter()
    calls = Counter()
    for row in events:
        entry, source, caller, offset, operand, target, callee, name, action = row
        check(callee in core, f"Unexpected linked target {name}")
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
    check(causes == {("NullableVectors::Missing", name): 5 for name in (value + "get_Value", helper)},
          f"Incorrect exception path {causes}")
    check(calls[helper, 0] == calls[resource, 0] == 5, "Missing nested throw path")
    print("CoreLib calls", sum(calls.values()), "including", calls[helper, 0], "exception paths")


def controls(work, host, runtime, rows):
    # Change only the first ldelema in the caller. The vector remains Int32?,
    # but the address requests Int64?. No framework file is modified.
    app, _ = methods(work)
    token, body = next((t, il) for t, (name, _, il) in app.items() if name == "NullableVectors::Element")
    wide = next(il for name, _, il in app.values() if name == "NullableVectors::Zero")
    narrow_at, wide_at = body.index(b"\x8f"), wide.index(b"\x8f")
    check(body[narrow_at + 4] == wide[wide_at + 4] == 27 and body[narrow_at + 5] == 0x28,
          "Unexpected ldelema and call sequence")
    changed = body[:narrow_at] + wide[wide_at:wide_at + 5] + body[narrow_at + 5:]
    dll = (work / DLL).read_bytes()
    check(body != changed and dll.count(body) == 1, "Cannot isolate exact Element IL")
    (work / "Mixed.dll").write_bytes(dll.replace(body, changed))
    row = next(row for row in rows if row[1] == "Element")
    (work / "element.tsv").write_text("\t".join(row) + "\n", encoding="ascii")
    loaded = ["--load", runtime / "System.Runtime.dll", "--load", runtime / CORE]
    for label, image, dependencies, offset, code, reason in (
        ("mixed", "Mixed.dll", loaded, narrow_at, 3, "operand type mismatch"),
        ("unregistered", DLL, [], narrow_at + 5, 5, "nullable array receiver requires linked method"),
    ):
        raw = work / f"{label}-raw.tsv"
        events = work / f"{label}-events.tsv"
        out, errors = run(work, host.resolve(), *dependencies, image, "element.tsv", raw, events, status=1)
        (work / f"{label}.log").write_text("\n".join(out + errors) + "\n", encoding="utf-8")
        wanted = []
        for x, value in zip(INPUTS, row[2:]):
            wanted.append(f"NullableVectors::Element input={x} expected={value} actual=-2147483648 status={code}")
            wanted.append(f"  invoke: 0x{token} IL_{offset:04X}: {reason} [{DLL}!NullableVectors.Element]")
        check(out == ["NovaCLR priority methods=1 rows=5 exceptions=0"] and errors == wanted, (label, out, errors))
        check(not table(raw) and not table(events), f"{label} reached execution")
        print(label, "rejected before execution", code)


def verify(work, options):
    rows = prepare(work)
    runtime = options.runtime.resolve(strict=True)
    core = runtime / CORE
    for label, host in (("plain", options.plain), ("trace", options.native), ("audit", options.audit)):
        raw, events = invoke(work, label, host, runtime, core, rows, audit=label == "audit")
        if label == "audit":
            audit(work, raw, events, core)
        elif label == "trace":
            dispatch(work, raw, methods(work)[1])
        else:
            check(not raw, "Unexpected plain trace")
    controls(work, options.audit, runtime, rows)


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
        with tempfile.TemporaryDirectory(prefix="novaclr-nullable-vectors-") as temp:
            verify(Path(temp), args)
