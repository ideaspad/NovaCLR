"""Verify local Nullable<Enum> vectors and CoreLib calls across ordinary frames."""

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
DLL = "NullableEnumArrays.dll"
CASES = ("IntegerControl", "Defaults", "Store", "SameWidth", "Transfer", "Copy",
         "Clear", "Missing", "Bounds", "NullArray", "Wide", "Unsigned",
         "SignedByteSlot", "UnsignedByteSlot", "SignedShortSlot", "UnsignedShortSlot", "UnsignedWordSlot")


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
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "NullableEnumArrays.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework, "rollForward": "Disable"}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    check(not errors, errors)
    repeated, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    check(repeated == rows and not errors, "Reference behavior changed with tiering disabled")
    parsed = [row.split("\t") for row in rows]
    check(tuple(row[1] for row in parsed) == CASES and
          all(len(row) == 7 and row[0] == "NullableEnumArrays" for row in parsed), "Incomplete reference rows")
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
    expected = [f"PASS NullableEnumArrays::{row[1]} 5" for row in rows]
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


def dispatch(work, raw, app, core):
    references = {ref: (token, owner) for ref, token, owner in table(work / "references.tsv")}
    collect = (work / "gc.txt").read_text(encoding="ascii")
    pending = Counter()
    calls = Counter()
    collections = Counter()
    services = set()
    for source, offset, opcode, operand, entry, caller in raw:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode == "28" and operand == collect:
            name, _, body = app[caller]
            il = int(offset[3:], 16)
            check(source == name and body[il:il + 5] == b"\x28" + int(collect, 16).to_bytes(4, "little"),
                  f"Wrong GC caller {source} {offset}")
            collections[entry] += 1
        elif opcode in ("28", "73") and operand in references:
            token, owner = references[operand]
            name, arity, _ = core[token]
            calls[owner, name.split("::")[1], arity] += 1
            pending[entry, caller, offset, operand, token] += 1
    expected = {"NullableEnumArrays::Transfer": 15, "NullableEnumArrays::Missing": 10,
                "NullableEnumArrays::Wide": 5}
    check(collections == expected, f"Missing GC calls {collections}")
    expected = {}
    members = ((".ctor", 1), ("get_HasValue", 0), ("get_Value", 0),
               ("GetValueOrDefault", 0), ("GetValueOrDefault", 1))
    for owner, counts in (
        ("Mode", (35, 15, 20, 5, 25)),
        ("State", (15, 10, 0, 0, 15)),
        ("Int32", (5, 0, 0, 0, 5)),
        ("SignedLong", (5, 0, 5, 5, 5)),
        ("UnsignedLong", (5, 0, 5, 5, 5)),
        ("SignedByte", (5, 0, 0, 5, 5)),
        ("UnsignedByte", (5, 0, 0, 5, 5)),
        ("SignedShort", (5, 0, 0, 5, 5)),
        ("UnsignedShort", (5, 0, 0, 5, 5)),
        ("UnsignedWord", (5, 0, 0, 5, 5)),
    ):
        expected.update({(owner, name, argc): n for (name, argc), n in zip(members, counts) if n})
    check(calls == expected, f"Wrong scalar call counts {calls}")
    check(not any(key[:3] in services for key in pending), "Native replacement at nullable call")
    print("GC.Collect", sum(collections.values()), "calls to Nullable<T>", sum(calls.values()))
    return pending


def audit(work, raw, events, path):
    app, core = methods(work)
    pending = dispatch(work, raw, app, core)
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
    check(causes == {("NullableEnumArrays::Missing", name): 5 for name in (value + "get_Value", helper)},
          f"Incorrect exception path {causes}")
    check(calls[helper, 0] == calls[resource, 0] == 5, "Missing nested throw path")
    print("CoreLib calls", sum(calls.values()), "including", calls[helper, 0], "exception paths")


def controls(work, host, runtime, rows):
    # Swap the exact MethodDef or MemberRef without changing stack width,
    # argument count, the target implementation or any framework image.
    app, core = methods(work)
    definitions = {name.split("::")[1]: token for token, (name, _, _) in app.items()
                   if name.startswith("NullableEnumArrays::")}
    fallbacks = {owner: ref for ref, token, owner in table(work / "references.tsv")
                 if core[token][0].endswith("::GetValueOrDefault") and core[token][1] == 1}
    image = (work / DLL).read_bytes()
    loaded = ("--load", runtime / "System.Runtime.dll", "--load", runtime / CORE)

    def reject(label, entry, token, offset, dll, dependencies, code, reason):
        method = f"NullableEnumArrays::{entry}"
        row = next(row for row in rows if row[1] == entry)
        cases = work / f"{label}.tsv"
        cases.write_text("\t".join(row) + "\n", encoding="ascii")
        raw = work / f"{label}-raw.tsv"
        events = work / f"{label}-events.tsv"
        out, errors = run(work, host.resolve(), *dependencies, dll, cases, raw, events, status=1)
        (work / f"{label}.log").write_text("\n".join(out + errors) + "\n", encoding="utf-8")
        wanted = []
        for x, value in zip(INPUTS, row[2:]):
            sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
            wanted.append(f"{method} input={x} expected={value} actual={sentinel} status={code}")
            wanted.append(f"  invoke: 0x{token} IL_{offset:04X}: {reason} "
                          f"[{DLL}!NullableEnumArrays.{entry}]")
        check(out == ["NovaCLR priority methods=1 rows=5 exceptions=0"] and errors == wanted, (label, out, errors))
        check(not table(raw) and not table(events), f"{label} reached execution")
        print(label, "rejected before execution")


    for label, entry, tokens, source, target in (
        ("array", "Store", definitions, "ReadMode", "ReadState"),
        ("raw", "Store", definitions, "ReadMode", "ReadInteger"),
        ("scalar", "Transfer", definitions, "UnwrapMode", "UnwrapState"),
        ("receiver", "Defaults", fallbacks, "Mode", "State"),
        ("wide", "Wide", fallbacks, "SignedLong", "UnsignedLong"),
    ):
        token = definitions[entry]
        body = app[token][2]
        original = int(tokens[source], 16).to_bytes(4, "little")
        replacement = int(tokens[target], 16).to_bytes(4, "little")
        check(body.count(b"\x28" + original) == 1 and image.count(body) == 1, "Ambiguous call site")
        offset = body.index(b"\x28" + original)
        changed = body[:offset + 1] + replacement + body[offset + 5:]
        dll = work / f"mixed-{label}.dll"
        dll.write_bytes(image.replace(body, changed))
        reject(label, entry, token, offset, dll, loaded, 3, "operand type mismatch")

    # Both operands refer to local enum TypeSpecs with the same I4
    # representation. Mutate only ldelema or stelem, leaving newarr intact.
    def element(entry):
        body = app[definitions[entry]][2]
        check(body[1] == 0x8d and body[5] == 0x1b, "Expected newarr of a TypeSpec")
        return body[2:6]

    first, second = element("Store"), element("SameWidth")
    check(first != second, "Same-width enums must use different TypeSpecs")
    for label, entry, opcode in (("load-address", "Defaults", 0x8f), ("store", "Store", 0xa4)):
        token = definitions[entry]
        body = app[token][2]
        check(image.count(body) == 1, "Ambiguous array instruction")
        offset = body.index(bytes([opcode]) + first)
        changed = body[:offset + 1] + second + body[offset + 5:]
        dll = work / f"mixed-{label}.dll"
        dll.write_bytes(image.replace(body, changed))
        reject(label, entry, token, offset, dll, loaded, 3, "operand type mismatch")

    # Without a registered implementation, even an otherwise valid enum
    # receiver must be rejected before any native or managed body runs.
    token = definitions["Defaults"]
    body = app[token][2]
    getter = next(ref for ref, method, owner in table(work / "references.tsv")
                  if owner == "Mode" and core[method][0].endswith("::get_HasValue"))
    offset = body.index(b"\x28" + int(getter, 16).to_bytes(4, "little"))
    reject("unregistered", "Defaults", token, offset, DLL, (), 5,
           "nullable enum receiver requires linked method")


def verify(work, options):
    rows = prepare(work)
    runtime = options.runtime.resolve(strict=True)
    core = runtime / CORE
    for label, host in (("plain", options.plain), ("trace", options.native), ("audit", options.audit)):
        raw, events = invoke(work, label, host, runtime, core, rows, audit=label == "audit")
        if label == "audit":
            audit(work, raw, events, core)
        elif label == "trace":
            dispatch(work, raw, *methods(work))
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
        with tempfile.TemporaryDirectory(prefix="novaclr-nullable-enum-arrays-") as temp:
            verify(Path(temp), args)
