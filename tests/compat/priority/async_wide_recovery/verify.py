"""Verify C# 14 mixed ValueTask inputs, wide saved returns and resumed exception handling."""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "Recovery.dll"
RUNTIME = "10.0.14"
CORE = "System.Private.CoreLib.dll"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
CASES = ("Mixed", "MeasureResult", "LongArgument", "DoubleArgument", "Start", "Fail", "Resume", "Finish")
OFFSETS = (101, 103, 107, 109, 113, 127, 131, 137)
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
        run(folder, "build", ["dotnet", "build", HERE / "Recovery.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/Recovery/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "core.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, core, methods, fields = prior
    rows = [line.split("\t") for line in results[1:]]
    expected = [["Recovery", case] + [str((x + n + 2**31) % 2**32 - 2**31) for x in INPUTS]
                for case, n in zip(CASES, OFFSETS)]
    require(rows == expected, "Unexpected reference outputs")
    for module, items in ((CORE, core), (DLL, methods)):
        require(all(r[0] == module and r[1].startswith("06") and r[3] for r in items)
                and len({r[1] for r in items}) == len(items), "Invalid method identities")
    require(len(core) == 9 and sum(r[2].endswith("::MoveNext") for r in methods) == 4,
            "Missing task bodies")
    fields = {(m, n): (token, sig) for m, n, token, sig in fields}
    for m, n, tag in (("Recover", "<>7__wrap3", "060A"), ("Measure", "<>7__wrap3", "060D"),
                      ("WithLong", "mask", "060A"), ("WithDouble", "offset", "060D")):
        require(fields[m, n][1] == tag, f"Missing wide spill or argument {m} {n}")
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
    expected = [f"PASS Recovery::{row[1]} 5" for row in rows if not error or row[1] != error[0]]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
    diag = []
    if error:
        name, method, token, offset, status, reason = error
        for x in INPUTS:
            diag += [f"Recovery::{name} input={x} expected=0 actual=-2147483648 status={status}",
                     f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Recovery.{method}]"]
    require(out == expected and err == diag, f"Unexpected {tag} {err[:4]}")
    records = table(trace)
    if tag.startswith("plain"):
        require(not records, "Unexpected plain trace")
    print(tag, out[-1], "rejected", len(diag)//2)
    return records, table(events) if tag.startswith("audit") else []


def check_dispatch(records, methods):
    # A dispatch begins with a read of the state field on a specific MoveNext MethodDef.
    expected = {("Mixed", "Recover"): 18, ("MeasureResult", "Measure"): 15,
                ("LongArgument", "WithLong"): 10, ("DoubleArgument", "WithDouble"): 10,
                ("Start", "Recover"): 1, ("Start", "Measure"): 1, ("Fail", "Recover"): 1,
                ("Fail", "Measure"): 1, ("Resume", "Recover"): 1, ("Finish", "Recover"): 1}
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
    require(counts == {VT + ".ctor": 1, VT + "AsTask": 1, VT + "GetAwaiter": 37,
                       VA + "GetResult": 37, VT + "get_Result": 63, TA + "ValidateEnd": 62,
                       TT + "get_ResultOnSuccess": 51}, f"Wrong completed chain {counts}")
    expected = {(case, method): count for case, count in (("Mixed", 8), ("MeasureResult", 2), ("Fail", 1))
                for method in (VA + "GetResult", VT + "get_Result", TA + "ValidateEnd")}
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
        token = bodies["Recovery::" + method][0]
        error = entry, method, token, offset, status, reason
        # The rejected method must not run. An independent valid kickoff
        # must still dispatch and finish in the very same context.
        good = rows[3] if entry == "LongArgument" else rows[2]
        tests = [["Recovery", entry, *(["0"] * 5)], good]
        trace, events = execute(sub, "audit-" + tag, host, tests, deps, error)
        require(trace and events and all(item[4] == "Recovery::" + good[1] for item in trace) and
                all(item[0] == "Recovery::" + good[1] for item in events), "Unverified entry reached execution")

    def field(method, name):
        return int(fields[method, name][0], 16).to_bytes(4, "little")

    def store(tag, entry, method, src, dst, opcode, reason):
        body = bodies["Recovery::" + method][1]
        old = b"\x7d" + field(method, src)
        require(body.count(old) == 1, "Unknown kickoff layout")
        updated = body.replace(old, bytes([opcode]) + field(method, dst))
        check(tag, entry, method, body, updated, f"IL_{body.index(old):04X}", 3, reason)

    for case, method, other in (("Mixed", "Recover", "alternate"), ("MeasureResult", "Measure", "gate")):
        store("mismatch-" + case, case, method, other, "input", 0x7d, "operand type mismatch")
        store("spill-" + case, case, method, "input", "<>7__wrap3", 0x7d, "numeric spill outside MoveNext")
    store("read", "LongArgument", "WithLong", "mask", "mask", 0x7b, "numeric spill outside MoveNext")
    store("borrow", "DoubleArgument", "WithDouble", "offset", "offset", 0x7c, "numeric spill outside MoveNext")

    # Replace only the scalar parameter of the unique static method
    # signature. Field signatures and the width of the value are unchanged.
    def field_type(method, name):
        return bytes.fromhex(fields[method, name][1])[1:]

    for case, method, result, scalar, other, reverse in (
            ("LongArgument", "WithLong", "Recover", "mask", b"\x0d", False),
            ("DoubleArgument", "WithDouble", "Measure", "offset", b"\x0a", True)):
        prefix = b"\x00\x02" + field_type(result, "input")
        value_task = field_type(method, "input")
        raw = field_type(method, scalar)
        before = prefix + (value_task + raw if reverse else raw + value_task)
        after = prefix + (value_task + other if reverse else other + value_task)
        check("signature-" + case, case, method, before, after, "IL_0000", 5,
              "unsupported TypeDef layout or hierarchy")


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
