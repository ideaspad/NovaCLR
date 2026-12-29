"""Exercise constrained Object slots through CoreLib Nullable<T>, overrides and ValueType."""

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
DLL = "NullableObject.dll"
CASES = ("LiveHash", "NoHash", "LiveEq", "NoEq", "LiveText", "NoText", "Different", "NullText",
         "Mutation", "Shared", "Generic", "Unwind", "ClosedLive", "ClosedEmpty", "ClosedSame",
         "ClosedWrong", "ClosedText", "ClosedShared", "ClosedGeneric", "ClosedMutate",
         "Inherited", "InheritedEmpty", "InheritedMixed", "InheritedClosed", "InheritedReuse",
         "DefaultSame", "DefaultFirst", "DefaultLast", "DefaultWrong", "DefaultEmpty", "DefaultNull",
         "DefaultRepeat", "DefaultGeneric", "DefaultNumber", "DefaultWidths",
         "HashEmpty", "HashRepeat", "HashSame", "HashMixed", "HashTail", "HashBlock", "HashGeneric")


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
          all(len(row) == 7 and row[0] == "NullableObject" for row in parsed), "Incomplete reference rows")
    print("reference", RUNTIME, len(rows) * len(INPUTS), "observations", digest(dll))
    return parsed


def invoke(work, label, host, runtime, core, rows, audit=False, invalid=False):
    cases = work / f"{label}.tsv"
    trace = work / f"{label}-raw.tsv"
    events = work / f"{label}-events.tsv"
    cases.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    modules = ["--load", runtime / "System.Runtime.dll", "--load", core] if core else []
    command = [host.resolve(), *modules, DLL, cases, trace]
    if audit:
        command.append(events)
    output, errors = run(work, *command, status=int(invalid))
    (work / f"{label}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
    expected = [] if invalid else [f"PASS NullableObject::{row[1]} 5" for row in rows]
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
    check(len(core) == 10, "Missing CoreLib methods")
    return app, core


def dispatch(work, raw, core):
    # Raw traces contain physical call offsets, including the six bytes of
    # constrained. before callvirt. A plan-local specialization is not a token.
    slots = {name.split("::")[1]: token for token, (name, _, _) in core.items()
             if name.startswith("System.Nullable`1::")}
    references = {}
    for operand, token, name, _ in table(work / "references.tsv"):
        if name in ("GetHashCode", "Equals", "ToString"):
            references[operand] = slots[name]
        elif token in core:
            references[operand] = token
    gc = {operand: name for operand, _, name, _ in table(work / "references.tsv")
          if name in ("Collect", "WaitForPendingFinalizers")}
    collections, calls, services = Counter(), Counter(), set()
    for _, offset, opcode, operand, entry, caller in raw:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode in ("28", "73", "6F") and operand in references:
            calls[entry, caller, offset, operand, references[operand]] += 1
        elif opcode == "28" and operand in gc:
            collections[entry, gc[operand]] += 1
    check(collections == {("NullableObject::" + case, name): 5 for case in ("Unwind", "InheritedReuse", "HashMixed")
                          for name in
                          ("Collect", "WaitForPendingFinalizers")}, f"Missing collections {collections}")
    check(not any(key[:3] in services for key in calls), "Native replacement at a Nullable<T> call")
    counts = Counter()
    for key, n in calls.items():
        counts[core[key[4]][0].split("::")[1]] += n
    check(counts == {".ctor": 212, "GetHashCode": 160, "Equals": 100, "ToString": 70, "get_Value": 35},
          f"Wrong nullable call counts {counts}")
    return calls


def verify_site(body, offset, operand, virtual):
    il = int(offset[3:], 16)
    if virtual:
        check(il >= 6 and body[il-6:il-4] == b"\xfe\x16" and body[il-1] == 0x1b and body[il] == 0x6f,
              f"Missing constrained TypeSpec at {offset}")
    else:
        check(body[il] in (0x28, 0x73), f"Expected call or newobj at {offset}")
    check(body[il+1:il+5] == int(operand, 16).to_bytes(4, "little"), f"Wrong IL token at {offset}")


def value_methods(work, filename):
    return {token: (name, int(arity), bytes.fromhex(body))
            for token, name, arity, body in table(work / filename)}


def value_edge(row, stack, core, methods, member, slot, calls):
    entry, source, caller, offset, operand, target, callee, name, action = row
    if action == "return":
        check(stack.pop() == row[:-1], row)
        return
    check(action in ("enter", "service") and stack[-1][6] == caller and stack[-1][0] == entry, row)
    if len(stack) == 1:
        check(core[caller][0].endswith("::" + member) and operand == slot and
              name == "System.ValueType::" + member and action == "enter", row)
        verify_site(core[caller][2], offset, operand, True)
    elif caller in methods:
        parent, _, body = methods[caller]
        il = int(offset[3:], 16)
        check(body[il] in (0x28, 0x6f, 0x73) and
              body[il+1:il+5] == int(operand, 16).to_bytes(4, "little"), row)
        if parent == "System.ValueType::ToString" and body[il] == 0x6f:
            check(operand == slot and name == "System.RuntimeType::ToString", row)
        elif member == "Equals" and operand.startswith("2B"):
            check((parent, name) in {
                ("System.Runtime.CompilerServices.RuntimeHelpers::GetRawData",
                 "System.Runtime.CompilerServices.Unsafe::As"),
                ("System.SpanHelpers::SequenceEqual", "System.Runtime.CompilerServices.Unsafe::AreSame"),
            } and action == "service", row)
        else:
            check(operand == callee, row)
    if callee in methods:
        actual, arity, _ = methods[callee]
        check(actual == name, row)
        calls[entry, name, arity, action] += 1
    if action == "enter":
        stack.append(row[:-1])


def check_comparisons(actual):
    expected = Counter()
    helpers = "System.Runtime.CompilerServices.RuntimeHelpers::"
    auxiliary = "System.Runtime.CompilerServices.MethodTableAuxiliaryData::"
    tables = "System.Runtime.CompilerServices.MethodTable::"
    test = "CanCompareBitsOrUseFastGetHashCode"
    # Empty and null stop in Nullable. Different types exit after both
    # GetType calls. Repeated comparisons share the method-table flags.
    for case in ("Same", "First", "Last", "Wrong", "Repeat", "Generic", "Number", "Widths", "HashSame"):
        entry = "NullableObject::" + (case if case == "HashSame" else "Default" + case)
        n = len(INPUTS) * (2 if case in ("Repeat", "Generic", "Widths") else 1)
        match = 0 if case in ("Wrong", "Number") else n
        cold = len(INPUTS) if match else 0
        for name, arity, visits in (
            ("System.ValueType::Equals", 1, n), ("System.Object::GetType", 0, 2*n),
            ("System.RuntimeTypeHandle::GetRuntimeType", 1, 2*n), ("System.GC::KeepAlive", 1, 2*n),
            ("System.Type::op_Inequality", 2, n), ("System.Type::op_Equality", 2, n),
            ("System.ValueType::" + test, 1, match), ("System.ValueType::" + test + "Helper", 1, cold),
            (auxiliary + "get_HasChecked" + test, 0, match), (auxiliary + "get_" + test, 0, match - cold),
            (helpers + "GetRawData", 1, 2*match), ("System.SpanHelpers::SequenceEqual", 3, match),
        ):
            if visits:
                expected[entry, name, arity, "enter"] = visits
        expected[entry, helpers + "GetMethodTable", 1, "service"] = 2 * (n + match)
        if match:
            expected[entry, tables + "GetNumInstanceFieldBytes", 0, "service"] = match
            expected[entry, f"System.ValueType::<{test}Helper>g____PInvoke|2_0", 1, "service"] = cold
    check(actual == expected, f"Wrong equality calls, missing {expected - actual}, extra {actual - expected}")
    print("Verified 60 ValueType.Equals calls, 50 SequenceEqual calls and 35 bitwise eligibility queries")


def hash_edge(row, stack, core, methods, slot, seed, calls):
    entry, _, caller, offset, operand, _, callee, name, action = row
    if action == "return":
        check(stack.pop() == row[:-1], row)
        return
    check(action in ("enter", "service") and stack[-1][6] == caller and stack[-1][0] == entry, row)
    if len(stack) == 1:
        check(core[caller][0].endswith("::GetHashCode") and operand == slot and
              name == "System.ValueType::GetHashCode" and action == "enter", row)
        verify_site(core[caller][2], offset, operand, True)
    else:
        parent, _, body = methods[caller]
        il = int(offset[3:], 16)
        if body[il:il+2] == b"\xfe\x16":
            check(parent == "System.HashCode::Add" and name == "System.IntPtr::GetHashCode", row)
            il += 6
        check(body[il+1:il+5] == int(operand, 16).to_bytes(4, "little"), row)
        if name == "System.HashCode::.cctor":
            check(body[il] == 0x7e and operand == seed and action == "enter", row)
        elif body[il] == 0x6f:
            check(parent == "System.HashCode::Add" and operand == slot and name == "System.IntPtr::GetHashCode" and
                  body[il-6:il-4] == b"\xfe\x16", row)
        else:
            check(body[il] in (0x28, 0x73), row)
            if operand.startswith("0A"):
                check(name in ("System.ReadOnlySpan`1::.ctor",
                               "System.ReadOnlySpan`1::get_Length"), row)
            elif operand.startswith("2B"):
                check(name.startswith("System.Runtime.CompilerServices.Unsafe::") or name in (
                    "System.HashCode::Add", "System.Runtime.InteropServices.MemoryMarshal::GetReference",
                    "System.Runtime.InteropServices.MemoryMarshal::CreateReadOnlySpan"), row)
            else:
                check(operand == callee, row)
    check(methods[callee][0] == name, row)
    calls[entry, name, action] += 1
    if action == "enter":
        stack.append(row[:-1])


def check_hashes(calls):
    counts = Counter()
    for (entry, name, action), n in calls.items():
        counts[name, action] += n
    for case in ("Empty", "Repeat", "Same", "Mixed", "Tail", "Block", "Generic"):
        entry = "NullableObject::Hash" + case
        visits = 0 if case == "Empty" else 2 * len(INPUTS)
        for name in ("System.ValueType::GetHashCode", "System.HashCode::ToHashCode",
                     "System.HashCode::AddBytes", "System.HashCode::MixFinal", "System.IntPtr::GetHashCode",
                     "System.Int64::GetHashCode", "System.Runtime.InteropServices.MemoryMarshal::CreateReadOnlySpan"):
            check(calls[entry, name, "enter"] == visits and not calls[entry, name, "service"], (entry, name))
    for name, visits in ((".cctor", 1), ("GenerateGlobalSeed", 1), ("Initialize", 30), ("Round", 160),
                         ("MixEmptyState", 30), ("MixState", 30), ("QueueRound", 90)):
        check(counts["System.HashCode::" + name, "enter"] == visits, (name, counts))
    for name, visits in (("Interop+BCrypt::BCryptGenRandom", 1),
                         ("System.Runtime.CompilerServices.Unsafe::ReadUnaligned", 160),
                         ("System.Runtime.CompilerServices.MethodTable::GetNumInstanceFieldBytes", 60),
                         ("System.ValueType::<CanCompareBitsOrUseFastGetHashCodeHelper>g____PInvoke|2_0", 25)):
        check(counts[name, "service"] == visits, (name, counts))
    print("Verified 60 ValueType.GetHashCode, AddBytes and ToHashCode calls with one process seed")


def audit(work, raw, events, path):
    app, core = methods(work)
    pending = dispatch(work, raw, core)
    app_id, core_id = digest(work / DLL), digest(path)
    slots = {name: token for _, token, name, _ in table(work / "references.tsv")
             if name in ("GetHashCode", "Equals", "ToString")}
    stack = []
    callbacks, faults = Counter(), Counter()
    display, inherited = value_methods(work, "display.tsv"), Counter()
    equal, comparisons = value_methods(work, "comparison.tsv"), Counter()
    hash_methods, hashes = equal | value_methods(work, "hash.tsv"), Counter()
    seed = table(work / "seed.tsv")[0][0]
    for row in events:
        entry, source, caller, offset, operand, target, callee, name, action = row
        if target == core_id and callee in core:
            check(source == app_id and name == core[callee][0], f"Wrong CoreLib target {row}")
            if action == "enter":
                key = entry, caller, offset, operand, callee
                check(not stack and pending[key] > 0, f"Unexpected managed call {row}")
                pending[key] -= 1
                verify_site(app[caller][2], offset, operand, name.split("::")[1] in slots)
                stack.append(row[:-1])
            else:
                check(action in ("return", "unwind") and stack and row[:-1] == stack.pop(), row)
                if action == "unwind":
                    faults[entry, name] += 1
        elif stack and entry.startswith("NullableObject::Inherited"):
            check(source == target == core_id, row)
            value_edge(row, stack, core, display, "ToString", slots["ToString"], inherited)
        elif stack and (entry.startswith("NullableObject::Default") or
                        (entry == "NullableObject::HashSame" and stack[0][7].endswith("::Equals"))):
            check(source == target == core_id, row)
            value_edge(row, stack, core, equal, "Equals", slots["Equals"], comparisons)
        elif stack and entry.startswith("NullableObject::Hash"):
            check(source == target == core_id, row)
            hash_edge(row, stack, core, hash_methods, slots["GetHashCode"], seed, hashes)
        elif action.startswith("callback"):
            check(target == app_id and source == core_id and callee in app and name == app[callee][0], row)
            if action == "callback":
                check(len(stack) == 1 and stack[0][6] == caller and stack[0][0] == entry, row)
                member = name.split("::")[1]
                check(core[caller][0].endswith("::" + member) and operand == slots[member], row)
                verify_site(core[caller][2], offset, operand, True)
                stack.append(row[:-1])
                callbacks[entry, name] += 1
            else:
                check(action in ("callback-return", "callback-unwind") and stack and row[:-1] == stack.pop(), row)
                if action == "callback-unwind":
                    faults[entry, name] += 1
        else:
            check(not stack or (len(stack) == 2 and entry == "NullableObject::Unwind"), row)
    check(not stack and not any(pending.values()), "Incomplete managed dispatch")
    expected = Counter()
    for case, names in (
        ("LiveHash", ("Cell::GetHashCode",)),
        ("LiveEq", ("Cell::Equals",)),
        ("LiveText", ("Cell::ToString",)),
        ("Different", ("Cell::Equals",)),
        ("NullText", ("Cursor::ToString",)),
        ("Mutation", ("Cursor::GetHashCode", "Cursor::GetHashCode")),
        ("Shared", ("Cell::GetHashCode", "Cursor::GetHashCode")),
        ("Generic", ("Cell::GetHashCode", "Cursor::GetHashCode")),
        ("Unwind", ("Guard::GetHashCode",)),
        ("ClosedLive", ("Stamp`1::GetHashCode",)),
        ("ClosedSame", ("Stamp`1::Equals",)),
        ("ClosedWrong", ("Stamp`1::Equals",)),
        ("ClosedText", ("Stamp`1::ToString",)),
        ("ClosedShared", ("Stamp`1::GetHashCode", "Stamp`1::GetHashCode")),
        ("ClosedGeneric", ("Stamp`1::GetHashCode", "Stamp`1::GetHashCode")),
        ("ClosedMutate", ("Stamp`1::GetHashCode", "Stamp`1::GetHashCode")),
    ):
        for name in names:
            expected["NullableObject::" + case, name] += len(INPUTS)
    check(callbacks == expected, f"Wrong override counts {callbacks}")
    check(faults == {("NullableObject::Unwind", name): 2 for name in
                     ("Guard::GetHashCode", "System.Nullable`1::GetHashCode")}, faults)
    print("Verified", sum(callbacks.values()), "override calls and two propagated exceptions")
    # No display edge is allowed for an empty nullable. The mixed case
    # always formats Nested and additionally formats Tick on positive inputs.
    chain = (("System.ValueType::ToString", 0, "enter"), ("System.Object::GetType", 0, "enter"),
            ("System.Runtime.CompilerServices.RuntimeHelpers::GetMethodTable", 1, "service"),
            ("System.RuntimeTypeHandle::GetRuntimeType", 1, "enter"), ("System.GC::KeepAlive", 1, "enter"),
            ("System.RuntimeType::ToString", 0, "enter"),
            ("System.RuntimeType+RuntimeTypeCache::GetToString", 0, "enter"),
            ("System.RuntimeType+RuntimeTypeCache::ConstructName", 2, "enter"),
            ("System.RuntimeTypeHandle::ConstructName", 1, "enter"),
            ("System.RuntimeTypeHandle::ConstructName", 3, "service"))
    expected = {("NullableObject::" + case, *edge): n for edge in chain
                for case, n in (("Inherited", 5), ("InheritedMixed", 7), ("InheritedClosed", 10))}
    # Each pair runs GetToString twice and ConstructName once. The weak
    # cache has to be initialized again after a collection between pairs.
    for edge in chain:
        expected["NullableObject::InheritedReuse", *edge] = 10 if edge[0].endswith("::ConstructName") else 20
    check(inherited == expected, f"Incorrect default display calls {inherited}")
    print("Verified 42 inherited ValueType display calls and 32 name constructions")
    check_comparisons(comparisons)
    check_hashes(hashes)


def controls(work, host, runtime, plain, expected_rows):
    # Mutate only disposable images. An inverted branch must change results.
    # A substituted field or Object slot must fail before entering either body.
    app, core = methods(work)
    token, body = next((key, il) for key, (name, _, il) in core.items() if name.endswith("::GetHashCode"))
    original = (runtime / CORE).read_bytes()
    check(original.count(body) == 1 and body[:2] == b"\x02\x7b" and
          body[6:12] == b"\x2d\x02\x16\x2a\x02\x7c" and body[-6] == 0x6f, "Unexpected hash method")
    wrong = next(target for _, target, name, _ in table(work / "references.tsv") if name == "ToString")
    changes = {"branch": body[:6] + b"\x2c" + body[7:],
               "slot": body[:-5] + int(wrong, 16).to_bytes(4, "little") + body[-1:],
               "field": body[:12] + body[2:6] + body[16:]}
    caller, app_il = next((key, il) for key, (name, _, il) in app.items() if name == "NullableObject::LiveHash")
    site = app_il.index(b"\xfe\x16")
    for tag, replacement in changes.items():
        folder = work / tag
        folder.mkdir()
        copy = folder / CORE
        copy.write_bytes(original.replace(body, replacement))
        invalid = tag != "branch"
        rows = [["NullableObject", "LiveHash", *(["0"] * len(INPUTS))]]
        _, events, errors = invoke(work, tag, host, runtime, copy, rows, audit=True, invalid=invalid)
        if invalid:
            wanted = []
            for x in INPUTS:
                wanted.extend([f"NullableObject::LiveHash input={x} expected=0 actual=-2147483648 status=5",
                               f"  invoke: 0x{caller} IL_{site:04X}: unsupported linked nullable body "
                               f"[{DLL}!NullableObject.LiveHash]"])
            check(not events and errors == wanted, f"Unexpected {tag} result {errors[:2]}")
        else:
            targets = [row for row in events if row[6] == token]
            check(len(targets) == 2 * len(INPUTS) and {row[5] for row in targets} == {digest(copy)} and
                  not any(row[8].startswith("callback") for row in events), "Modified branch did not execute")
    print("Verified modified branch results and rejection of wrong callback slot and field")

    # Both constraints use the same virtual MemberRef. Switch only the second
    # one to the first payload type and keep the original evaluation stack.
    # ClosedShared also uses a single declaring TypeDef and equal-width
    # type arguments. Its two owner identities must remain distinct.
    application = (work / DLL).read_bytes()
    invalid_calls = []
    for case in ("Shared", "ClosedShared"):
        shared, code = next((key, il) for key, (name, _, il) in app.items() if name == f"NullableObject::{case}")
        first = code.index(b"\xfe\x16")
        second = code.index(b"\xfe\x16", first + 2)
        check(code[first+2:first+6] != code[second+2:second+6] and
              code[first+6:first+11] == code[second+6:second+11], "Expected two constrained receivers")
        check(application.count(code) == 1, "Unexpected Shared method")
        folder = work / ("receiver-" + case)
        folder.mkdir()
        changed = code[:second+2] + code[first+2:first+6] + code[second+6:]
        (folder / DLL).write_bytes(application.replace(code, changed))
        invalid_calls.append((folder, case, shared, second, runtime / CORE, 3, "operand type mismatch"))
    missing, empty = next((key, il) for key, (name, _, il) in app.items() if name == "NullableObject::NoHash")
    invalid_calls.append((work, "NoHash", missing, empty.index(b"\xfe\x16"), None, 5,
                          "unsupported constrained builtin"))
    for directory, case, token, site, image, status, reason in invalid_calls:
        rows = [["NullableObject", case, *(["0"] * len(INPUTS))]]
        raw, events, errors = invoke(directory, case, host, runtime, image, rows, audit=True, invalid=True)
        expected = []
        for x in INPUTS:
            expected.extend([f"NullableObject::{case} input={x} expected=0 actual=-2147483648 status={status}",
                             f"  invoke: 0x{token} IL_{site:04X}: {reason} [{DLL}!NullableObject.{case}]"])
        check(not raw and not events and errors == expected, f"Unexpected {case} execution {errors[:2]}")
    print("Verified receiver mismatch and missing framework rejection before execution")

    # ClosedEmpty never reaches its override at runtime. Verification must
    # still reject an invalid generic constraint or store to an initonly field.
    field, parameter = map(int, table(work / "closed-rows.tsv")[0])
    method, code = next((key, il) for key, (name, _, il) in app.items() if name == "Stamp`1::GetHashCode")
    caller, empty = next((key, il) for key, (name, _, il) in app.items() if name == "NullableObject::ClosedEmpty")
    for variant, offset, flags, changed, token, site, status, reason, owner in (
        ("readonly", field, 3, 0x23, method, code.index(b"\x7d"), 3,
         "store to readonly closed value field", "Stamp`1.GetHashCode"),
        ("constraint", parameter, 0x18, 4, caller, empty.index(b"\xfe\x16"), 5,
         "generic special constraint failed", "NullableObject.ClosedEmpty"),
    ):
        check(application[offset:offset+2] == flags.to_bytes(2, "little"), "Unexpected metadata flags")
        folder = work / variant
        folder.mkdir()
        (folder / DLL).write_bytes(application[:offset] + changed.to_bytes(2, "little") + application[offset+2:])
        rows = [["NullableObject", "ClosedEmpty", *(["0"] * len(INPUTS))]]
        raw, events, errors = invoke(folder, variant, host, runtime, runtime / CORE, rows, audit=True, invalid=True)
        expected = []
        for x in INPUTS:
            expected.extend([f"NullableObject::ClosedEmpty input={x} expected=0 actual=-2147483648 status={status}",
                             f"  invoke: 0x{token} IL_{site:04X}: {reason} [{DLL}!{owner}]"])
        check(not raw and not events and errors == expected, f"Unexpected {variant} execution {errors[:2]}")
    print("Verified closed payload constraints and readonly fields before execution")

    # Even a null receiver must verify the cold path. Substitute GetHashCode
    # for the virtual slot and ToString for GetType in separate CoreLib copies.
    start, token = table(work / "display-row.tsv")[0]
    start = int(start)
    display = value_methods(work, "display.tsv")
    name, _, body = display[token]
    check(name == "System.ValueType::ToString" and body[1] == 0x28 and body[6] == 0x6f and
          original[start] == 4 * len(body) + 2 and original[start+1:start+1+len(body)] == body,
          "Wrong ValueType body offset")
    hash_slot = next(token for _, token, name, _ in table(work / "references.tsv") if name == "GetHashCode")
    caller, empty = next((key, code) for key, (name, _, code) in app.items()
                         if name == "NullableObject::InheritedEmpty")
    site = empty.index(b"\xfe\x16")
    for variant, index, replacement, reason in (
        ("display-slot", 7, int(hash_slot, 16).to_bytes(4, "little"), "invalid value display slot"),
        ("display-type", 2, body[7:11], "invalid value display dispatch"),
    ):
        folder = work / variant
        folder.mkdir()
        offset = start + 1 + index
        image = folder / CORE
        image.write_bytes(original[:offset] + replacement + original[offset+4:])
        rows = [["NullableObject", "InheritedEmpty", *(["0"] * len(INPUTS))]]
        raw, events, errors = invoke(work, variant, host, runtime, image, rows, audit=True, invalid=True)
        expected = []
        for x in INPUTS:
            expected.extend([f"NullableObject::InheritedEmpty input={x} expected=0 actual=-2147483648 status=5",
                             f"  invoke: 0x{caller} IL_{site:04X}: {reason} [{DLL}!NullableObject.InheritedEmpty]"])
        check(not raw and not events and errors == expected, (variant, errors[:2]))
    print("Verified rejection of both modified ValueType calls before execution")

    # An empty nullable still binds the entire comparison graph. Redirect
    # just its first field's signature to the known byte and reference
    # signatures. The byte creates a three-byte gap before the second int.
    layout, width, field, narrow, reference = map(int, table(work / "layout-row.tsv")[0])
    check(width in (2, 4) and application[layout] & 0x18 == 8, "Expected a sequential layout")

    def reject(variant, case, payload, reason, modified=None):
        caller, empty = next((key, code) for key, (name, _, code) in app.items()
                             if name == "NullableObject::" + case)
        site = empty.index(b"\xfe\x16")
        folder = work / variant
        folder.mkdir()
        (folder / DLL).write_bytes(payload)
        image = runtime / CORE
        if modified is not None:
            image = folder / CORE
            image.write_bytes(modified)
        rows = [["NullableObject", case, *(["0"] * len(INPUTS))]]
        raw, events, errors = invoke(folder, variant, host, runtime, image, rows, audit=True, invalid=True)
        expected = []
        for x in INPUTS:
            expected.extend([f"NullableObject::{case} input={x} expected=0 actual=-2147483648 status=5",
                             f"  invoke: 0x{caller} IL_{site:04X}: {reason} [{DLL}!NullableObject.{case}]"])
        check(not raw and not events and errors == expected, (variant, errors[:2]))

    for variant, offset, replacement in (
        ("padding", field, application[narrow:narrow+width]),
        ("reference", field, application[reference:reference+width]),
        ("explicit", layout, bytes([application[layout] ^ 0x18])),
    ):
        payload = application[:offset] + replacement + application[offset+len(replacement):]
        check(payload != application, variant)
        for prefix, case in (("equality", "DefaultEmpty"), ("hash", "HashEmpty")):
            reject(prefix + "-" + variant, case, payload, "unsupported nullable bitwise layout")

    # Both byte paths require the inspected CoreLib, even for a null receiver.
    body = next(code for name, _, code in value_methods(work, "comparison.tsv").values()
                if name == "System.ValueType::Equals")
    check(original.count(body) == 1 and body[0] == 3, "Unexpected ValueType.Equals IL")
    reject("equality-image", "DefaultEmpty", application, "invalid byte equality helper",
           original.replace(body, b"\x02" + body[1:]))
    body = next(code for name, _, code in value_methods(work, "hash.tsv").values()
                if name == "System.HashCode::ToHashCode")
    check(original.count(body) == 1 and body[0] == 2, "Unexpected HashCode.ToHashCode IL")
    reject("hash-image", "HashEmpty", application, "invalid value hash image",
           original.replace(body, b"\x03" + body[1:]))

    # Convert the hash override to an ordinary method. The retained custom
    # Equals prevents the bitwise shortcut on the now inherited hash slot.
    flags, width, name = map(int, table(work / "hash-row.tsv")[0])
    check(width in (2, 4) and application[flags:flags+2] == b"\xc6\x00", "Invalid hash override")
    changed = application[:flags] + b"\x86\x00" + application[name:name+width] + application[flags+2+width:]
    reject("hash-custom-equals", "NoHash", changed, "unsupported nullable hash equality override")
    print("Verified rejection of padding, references, explicit layout, changed images and custom equality")

    # Verify same-context recovery after hash refusal on both hosts: an
    # earlier bind refusal must leave sentinel untouched and allow a valid
    # ValueType.GetHashCode entry to execute original CoreLib IL afterward.
    repeat_row = next(row for row in expected_rows if row[1] == "HashRepeat")
    for variant, case, reason in (
        ("hash-custom-equals", "NoHash", "unsupported nullable hash equality override"),
        ("hash-padding", "HashEmpty", "unsupported nullable bitwise layout"),
    ):
        caller, empty = next((key, code) for key, (cname, _, code) in app.items()
                             if cname == "NullableObject::" + case)
        site = empty.index(b"\xfe\x16")
        folder = work / variant
        expected_err = []
        for x in INPUTS:
            expected_err.extend([f"NullableObject::{case} input={x} expected=0 actual=-2147483648 status=5",
                                 f"  invoke: 0x{caller} IL_{site:04X}: {reason} [{DLL}!NullableObject.{case}]"])
        expected_out = ["PASS NullableObject::HashRepeat 5",
                        f"NovaCLR priority methods=2 rows={2 * len(INPUTS)} exceptions=0"]
        mixed_rows = [["NullableObject", case, *(["0"] * len(INPUTS))], repeat_row]
        for label, runner, audited in (("recover-audit", host, True), ("recover-plain", plain, False)):
            cases_file = folder / f"{label}.tsv"
            raw_file = folder / f"{label}-raw.tsv"
            events_file = folder / f"{label}-events.tsv"
            cases_file.write_text("".join("\t".join(r) + "\n" for r in mixed_rows), encoding="ascii")
            cmd = [runner.resolve(), "--load", runtime / "System.Runtime.dll", "--load", runtime / CORE,
                   DLL, cases_file, raw_file]
            if audited:
                cmd.append(events_file)
            out, err = run(folder, *cmd, status=1)
            (folder / f"{label}.log").write_text("\n".join(out + err) + "\n", encoding="utf-8")
            check(out == expected_out and err == expected_err, (variant, label, out, err[:2]))
            if audited:
                ev = table(events_file)
                check(ev and all(r[0] == "NullableObject::HashRepeat" for r in ev), (variant, label, ev[:2]))
                names = Counter((r[7], r[8]) for r in ev)
                check(names["System.ValueType::GetHashCode", "enter"] == 2 * len(INPUTS) and
                      names["System.HashCode::AddBytes", "enter"] == 2 * len(INPUTS) and
                      names["System.HashCode::ToHashCode", "enter"] == 2 * len(INPUTS) and
                      names["System.HashCode::.cctor", "enter"] == 1 and
                      names["Interop+BCrypt::BCryptGenRandom", "service"] == 1,
                      (variant, label, names))
            else:
                check(not table(raw_file), (variant, label, "Unexpected plain trace"))
    print("Verified same-context recovery after hash refusals on plain and audit hosts")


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
    controls(work, options.audit, runtime, options.plain, rows)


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
        with tempfile.TemporaryDirectory(prefix="novaclr-nullable-object-") as temp:
            verify(Path(temp), args)
