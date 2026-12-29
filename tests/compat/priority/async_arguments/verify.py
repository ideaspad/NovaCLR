"""Verify C# 14 async arguments across reordered fields, repeated closed types and suspension."""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "Arguments.dll"
RUNTIME = "10.0.14"
CORE = "System.Private.CoreLib.dll"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
CASES = ("Nested", "Interleave", "Fault", "Start", "Choose", "Left", "Price", "Right", "PublishResult")
OFFSETS = (101, 103, 107, 109, 113, 127, 131, 137, 139)
VT = "System.Threading.Tasks.ValueTask`1::"
VA = "System.Runtime.CompilerServices.ValueTaskAwaiter`1::"
TT = "System.Threading.Tasks.Task`1::"
TA = "System.Runtime.CompilerServices.TaskAwaiter::"


def require(value, message):
    if not value:
        raise ValueError(message)


def run(folder, tag, args, status=0, tier=None):
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           ("PLATFORM", "LIB", "COMPLUS_TIEREDCOMPILATION", "DOTNET_TIEREDCOMPILATION")}
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    result = subprocess.run(args, cwd=folder, capture_output=True, env=env, timeout=180)
    (folder / (tag + ".out")).write_bytes(result.stdout)
    (folder / (tag + ".err")).write_bytes(result.stderr)
    require(result.returncode == status, f"Unexpected exit {tag} {result.returncode} {result.stderr[:320]}")
    return result.stdout.decode().splitlines(), result.stderr.decode().splitlines()


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8-sig").splitlines()]


def reference(folder, image):
    if image is None:
        require(run(folder, "sdk", ["dotnet", "--version"]) == (["10.0.403"], []), "SDK mismatch")
        run(folder, "build", ["dotnet", "build", HERE / "Arguments.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/Arguments/release" / DLL
    shutil.copyfile(image, folder / DLL)
    shutil.copyfile(image.with_suffix('.runtimeconfig.json'), folder / 'Arguments.runtimeconfig.json')
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "core.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, core, methods, fields = prior
    rows = [line.split("\t") for line in results[1:]]
    expected = [["Arguments", case] + [str((x + n + 2**31) % 2**32 - 2**31) for x in INPUTS]
                for case, n in zip(CASES, OFFSETS)]
    require(rows == expected, "Unexpected reference outputs")
    for module, items in ((CORE, core), (DLL, methods)):
        require(all(r[0] == module and r[1].startswith("06") and r[3] for r in items)
                and len({r[1] for r in items}) == len(items), "Invalid method identities")
    require(len(core) == 9 and sum(r[2].endswith("::MoveNext") for r in methods) == 4,
            "Missing task bodies")
    fields = {(m, n): (token, sig) for m, n, token, sig in fields}
    expected_order = {"Blend": ["item", "factor", "salt"], "Relay": ["factor", "salt", "item", "add"],
                      "Pick": ["enabled", "first", "value", "last"],
                      "Publish": ["number", "enabled", "basis", "receiver"]}
    for method, order in expected_order.items():
        actual = [n for m, n in fields if m == method and not n.startswith("<")]
        require(actual == order, f"Unexpected argument layout {method} {actual}")
    require(fields["Pick", "first"][1] == fields["Pick", "last"][1] != fields["Pick", "value"][1],
            "Missing repeated closed arguments")
    require(fields["Blend", "salt"][1] == "060A" and fields["Publish", "basis"][1] == "060D",
            "Missing wide scalar arguments")
    return rows, {r[1]: (r[2], bytes.fromhex(r[3])) for r in methods}, {
        r[1]: (r[2], bytes.fromhex(r[3])) for r in core}, fields


def execute(folder, tag, host, rows, deps=(), error=None):
    path = folder / (tag + ".tsv")
    trace = folder / (tag + "-raw.tsv")
    events = folder / (tag + "-events.tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    command = [host.resolve()]
    for assembly in deps:
        command.extend(("--load", assembly))
    command.extend((DLL, path.name, trace.name))
    if tag.startswith("audit"):
        command.append(events.name)
    out, err = run(folder, tag, command, int(bool(error)))
    expected = [f"PASS Arguments::{row[1]} 5" for row in rows if not error or row[1] != error[0]]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
    diag = []
    if error:
        name, method, token, offset, status, reason = error
        for x in INPUTS:
            diag += [f"Arguments::{name} input={x} expected=0 actual=-2147483648 status={status}",
                     f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Arguments.{method}]"]
    require(out == expected and err == diag, f"Unexpected {tag} {err[:4]}")
    records = table(trace)
    if tag.startswith("plain"):
        require(not records, "Unexpected plain trace")
    print(tag, out[-1], "rejected", len(diag)//2)
    return records, table(events) if tag.startswith("audit") else []


def check_dispatch(records, methods):
    # A dispatch begins with a read of the state field on a specific MoveNext MethodDef.
    expected = {("Nested", "Relay"): 10, ("Nested", "Blend"): 20, ("Interleave", "Blend"): 20,
                ("Fault", "Relay"): 10, ("Fault", "Blend"): 10, ("PublishResult", "Publish"): 15,
                ("Start", "Pick"): 1, ("Choose", "Pick"): 1, ("Left", "Pick"): 1, ("Price", "Pick"): 1,
                ("Right", "Pick"): 1}
    seen = Counter()
    for owner, offset, opcode, operand, entry, token in records:
        if not owner.endswith("::MoveNext") or int(opcode, 16) >= 0x10000:
            continue
        name, body = methods[token]
        op = int(opcode, 16)
        instruction = op.to_bytes(1 if op < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(name == owner and body[int(offset[3:], 16):].startswith(instruction), f"Incorrect IL {owner}")
        if offset == "IL_0001" and opcode == "7B":
            seen[entry.split("::")[1], name.split("<", 1)[1].split(">")[0]] += 1
    require(seen == expected, f"Wrong dispatch counts {seen}")
    print("verified MoveNext dispatches", sum(seen.values()))


def check_audit(folder, trace, events, methods, core, path):
    main_id = sha256((folder / DLL).read_bytes()).hexdigest()
    core_id = sha256(path.read_bytes()).hexdigest()
    calls = Counter()
    services = set()
    for _, offset, opcode, operand, entry, caller in trace:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode in ("28", "73"):
            calls[entry, caller, offset, operand] += 1
    stack = []
    counts, unwinds = Counter(), Counter()
    for row in events:
        entry, origin, caller, offset, operand, target, callee, name, action = row
        if callee not in core:
            continue
        require(target == core_id and core[callee][0] == name, "Wrong target or module")
        case = entry.split("::")[1]
        if action == "enter":
            if name == VT + ".ctor":
                require(core[callee][1][:3] == b"\x02\x03\x7d", "Wrong ValueTask overload")
            if stack:
                require(entry == stack[-1][0] and caller == stack[-1][6] and origin == core_id,
                        "Broken CoreLib call stack")
                body = core[caller][1]
            else:
                key = entry, caller, offset, operand
                require(origin == main_id and calls[key] > 0 and key[:3] not in services,
                        f"Unmatched or substituted call {key}")
                calls[key] -= 1
                body = methods[caller][1]
            il = int(offset[3:], 16)
            require(body[il] in (0x28, 0x6f, 0x73) and body[il+1:il+5] == int(operand, 16).to_bytes(4, "little"),
                    f"Incorrect caller IL {name} {offset}")
            stack.append(row[:-1])
            counts[name] += 1
        else:
            require(action in ("return", "unwind") and stack and row[:-1] == stack.pop(), "Unbalanced trace")
            if action == "unwind":
                unwinds[case, name] += 1
    require(not stack, "Missing managed return")
    require(counts == {VT + ".ctor": 15, VT + "GetAwaiter": 83, VA + "GetResult": 83, VT + "get_Result": 156,
                       TA + "ValidateEnd": 126, TT + "get_ResultOnSuccess": 111}, f"Wrong completed chain {counts}")
    expected = {("Fault", name): 15 for name in (VA + "GetResult", VT + "get_Result", TA + "ValidateEnd")}
    require(unwinds == expected, f"Wrong unwinds {unwinds}")
    print("verified managed entries", sum(counts.values()), "including unwinds", sum(unwinds.values()))


def check_rejection(folder, host, deps, methods, fields, rows):
    original = (folder / DLL).read_bytes()
    bodies = {name: (token, il) for token, (name, il) in methods.items()}

    def check(tag, entry, method, before, after, offset, status, reason):
        require(original.count(before) == 1 and before != after and len(before) == len(after), "Bad patch")
        sub = folder / tag
        sub.mkdir()
        (sub / DLL).write_bytes(original.replace(before, after))
        token = bodies["Arguments::" + method][0]
        error = entry, method, token, offset, status, reason
        # The rejected method must not run. An independent valid kickoff
        # must still dispatch and finish in the very same context.
        good = rows[1] if entry == "PublishResult" else rows[8]
        tests = [["Arguments", entry, *(["0"] * 5)], good]
        trace, events = execute(sub, "audit-" + tag, host, tests, deps, error)
        require(trace and events and all(item[4] == "Arguments::" + good[1] for item in trace) and
                all(item[0] == "Arguments::" + good[1] for item in events), "Unverified entry reached execution")

    def field(method, name):
        return int(fields[method, name][0], 16).to_bytes(4, "little")

    def store(tag, entry, method, src, dst, opcode, reason):
        body = bodies["Arguments::" + method][1]
        old = b"\x7d" + field(method, src)
        require(body.count(old) == 1, "Unknown kickoff layout")
        updated = body.replace(old, bytes([opcode]) + field(method, dst))
        check(tag, entry, method, body, updated, f"IL_{body.index(old):04X}", 3, reason)

    store("closed", "Start", "Pick", "last", "value", 0x7d, "operand type mismatch")
    store("borrow", "Start", "Pick", "value", "value", 0x7c, "value task spill outside MoveNext")
    store("read", "Nested", "Relay", "add", "add", 0x7b, "invalid async parameter capture")
    store("source", "PublishResult", "Publish", "receiver", "receiver", 0x7b,
          "invalid async parameter capture")
    initial, = [name for method, name in fields if method == "Blend" and name.startswith("<initial>")]
    store("private", "Interleave", "Blend", "salt", initial, 0x7d, "numeric spill outside MoveNext")

    # Rewrite one parameter's type without touching a field or the kickoff IL.
    # One occurrence of a matching type cannot authorize two more arguments.
    def field_type(method, name):
        return bytes.fromhex(fields[method, name][1])[1:]

    def signature(tag, case, method, result, names, index, replacement):
        args = [field_type(method, n) for n in names]
        prefix = bytes([0, len(names)]) + result
        before = prefix + b"".join(args)
        args[index] = replacement
        after = prefix + b"".join(args)
        check(tag, case, method, before, after, "IL_0000", 5, "unsupported TypeDef layout or hierarchy")

    long_task = field_type("Pick", "first")
    double_task = field_type("Pick", "value")
    signature("repeat", "Start", "Pick", double_task, ["last", "enabled", "first", "value"], 3, long_task)
    signature("width", "Interleave", "Blend", long_task, ["factor", "salt", "item"], 1, b"\x0d")
    signature("boolean", "Nested", "Relay", long_task, ["add", "item", "factor", "salt"], 0, b"\x02")


def check_order(folder, host, deps, methods, fields, rows):
    # Swapping two stfld operands of identical closed type is valid IL.
    # Pick now waits for the right source first and must reject the reversed data.
    original = (folder / DLL).read_bytes()
    body, = [il for name, il in methods.values() if name == "Arguments::Pick"]
    stores = [b"\x7d" + int(fields["Pick", name][0], 16).to_bytes(4, "little") for name in ("first", "last")]
    require(original.count(body) == 1 and all(body.count(s) == 1 for s in stores), "Missing Pick stores")
    changed = bytearray(body)
    for old, new in zip(stores, reversed(stores)):
        start = body.index(old)
        changed[start:start+5] = new
    sub = folder / "reverse"
    sub.mkdir()
    altered = original.replace(body, bytes(changed))
    (sub / DLL).write_bytes(altered)
    # Only the changed fixture is executed by the independent reference.
    out, err = run(sub, "ref", ["dotnet", "exec", "--fx-version", RUNTIME, "--runtimeconfig",
                                folder / "Arguments.runtimeconfig.json", sub / DLL], tier=0)
    expected = rows[:5] + [["Arguments", case, *([str(value)] * 5)]
                           for case, value in (("Left", -115), ("Price", -116), ("Right", -117))] + rows[8:]
    require(not err and out == [RUNTIME] + ["\t".join(row) for row in expected], "Bad reference field mapping")
    records, events = execute(sub, "audit-reverse", host, expected[3:8], deps)
    starts = Counter(entry for owner, offset, op, _, entry, _ in records
                     if owner.endswith("::MoveNext") and offset == "IL_0001" and op == "7B")
    require(starts == {"Arguments::Start": 1, "Arguments::Choose": 1, "Arguments::Right": 1},
            f"Wrong source order {starts}")
    digest = sha256(altered).hexdigest()
    require(any(r[1] == digest and r[8] == "enter" for r in events), "Wrong edited module")


def verify(folder, options):
    rows, methods, core, fields = reference(folder, options.image.resolve() if options.image else None)
    records, _ = execute(folder, "trace", options.native, rows)
    check_dispatch(records, methods)
    execute(folder, "plain", options.plain, rows)
    runtime = options.runtime.resolve()
    deps = (runtime / "System.Runtime.dll", runtime / CORE)
    records, events = execute(folder, "audit", options.audit, rows, deps)
    check_dispatch(records, methods)
    check_audit(folder, records, events, methods, core, deps[1])
    execute(folder, "plain-loaded", options.plain, rows, deps)
    check_order(folder, options.audit, deps, methods, fields, rows)
    check_rejection(folder, options.audit, deps, methods, fields, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--audit", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path, help="Microsoft.NETCore.App 10.0.14 directory")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--image", type=Path, help="Existing Release DLL with its runtimeconfig")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory() as temp:
            verify(Path(temp), args)
