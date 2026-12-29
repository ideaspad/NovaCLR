"""Verify wide result layout across managed ValueTask<T> construction, suspension and consumption."""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from async_wait_events import verify_waits

DLL = "AsyncWide.dll"
RUNTIME = "10.0.14"
CORE = "System.Private.CoreLib.dll"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
CASES = ("Inline", "Real", "Completion", "Transfer", "Fault", "Cancel", "Original", "Zero",
         "Start", "First", "Finish", "Recall", "Recall")
OFFSETS = (101, 103, 107, 109, 4, 113, 0, 127, 0, 129, 131, 137, 137)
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
    p = subprocess.run(args, cwd=folder, capture_output=True, env=env, timeout=180)
    (folder / (tag + ".out")).write_bytes(p.stdout)
    (folder / (tag + ".err")).write_bytes(p.stderr)
    require(p.returncode == status, f"Unexpected exit {tag} {p.returncode} {p.stderr[:320]}")
    return p.stdout.decode().splitlines(), p.stderr.decode().splitlines()


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8-sig").splitlines()]


def reference(folder, image):
    if image is None:
        require(run(folder, "sdk", ["dotnet", "--version"]) == (["10.0.403"], []), "SDK mismatch")
        run(folder, "build", ["dotnet", "build", HERE / "AsyncWide.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncWide/release" / DLL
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
    expected = [["Wide", case] + [str((x + n + 2**31) % 2**32 - 2**31) for x in INPUTS]
                for case, n in zip(CASES, OFFSETS)]
    require(rows == expected, "Unexpected reference outputs")
    for module, items in ((CORE, core), (DLL, methods)):
        require(all(r[0] == module and r[1].startswith("06") and r[3] for r in items)
                and len({r[1] for r in items}) == len(items), "Invalid method identities")
    require(len(core) == 9 and sum(r[2].endswith("::MoveNext") for r in methods) == 3,
            "Missing task bodies")
    spills = {name.split(">")[0]: sig for method, name, _, sig in fields if method == "Combine"}
    require(spills.get("<first") == "060A" and spills.get("<marker") == "060D", "Missing wide spills")
    return rows, {r[1]: (r[2], bytes.fromhex(r[3])) for r in methods}, {
        r[1]: (r[2], bytes.fromhex(r[3])) for r in core}


def execute(folder, tag, host, rows, hosts, methods, error=None):
    path = folder / (tag + ".tsv")
    trace = folder / (tag + "-raw.tsv")
    events = folder / (tag + "-events.tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    command = [host.resolve()]
    if hosts:
        for assembly in hosts:
            command.extend(("--load", assembly))
    command.extend((DLL, path.name, trace.name))
    audit = tag.startswith("audit")
    if audit:
        command.append(events.name)
    out, err = run(folder, tag, command, int(bool(error)))
    expected = [f"PASS Wide::{row[1]} 5" for row in rows if not error or row[1] != error[0]]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
    diagnostics = []
    if error:
        name, method, offset, status, reason = error
        token = next(k for k, v in methods.items() if v[0] == "Wide::" + method)
        for x in INPUTS:
            diagnostics += [f"Wide::{name} input={x} expected=0 actual=-2147483648 status={status}",
                            f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Wide.{method}]"]
    require(out == expected and err == diagnostics, f"Unexpected {tag} {err[:4]}")
    records = table(trace)
    if tag.startswith("plain"):
        require(not records, "Unexpected plain trace")
    print(tag, out[-1], "rejected", len(diagnostics)//2)
    return records, table(events) if audit else []


def check_dispatch(records, methods):
    # Each MoveNext dispatch begins by reading the compiler's state field.
    seen = Counter()
    expected = {"Completion": ("Map", 15), "Fault": ("Map", 10), "Transfer": ("Half", 10),
                "Cancel": ("Half", 10), "Start": ("Combine", 1), "First": ("Combine", 1),
                "Finish": ("Combine", 1)}
    for owner, offset, opcode, operand, entry, token in records:
        if not owner.endswith("::MoveNext") or int(opcode, 16) >= 0x10000:
            continue
        name, body = methods[token]
        op = int(opcode, 16)
        instruction = op.to_bytes(1 if op < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(name == owner and body[int(offset[3:], 16):].startswith(instruction), f"Incorrect IL {owner}")
        if offset == "IL_0001" and opcode == "7B":
            case = entry.split("::")[1]
            require(case in expected and name.startswith("Wide+<" + expected[case][0] + ">"),
                    "Wrong resumed machine")
            seen[case] += 1
    require(seen == {k: v[1] for k, v in expected.items()}, f"Wrong dispatch counts {seen}")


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
    slow = verify_waits(events, {
        "Wide::Fault": ["fault", "fault", "observed"] * len(INPUTS),
        "Wide::Cancel": ["cause"] * len(INPUTS),
    })
    for index, row in enumerate(events):
        if index in slow:
            require(stack and stack[-1][7] == TA + "ValidateEnd", "slow path outside ValidateEnd")
            continue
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
            counts[case, name] += 1
        else:
            require(action in ("return", "unwind") and stack and row[:-1] == stack.pop(), "Unbalanced trace")
            if action == "unwind":
                unwinds[case, name] += 1
    require(not stack, "Missing managed return")
    for name, wanted in ((".ctor", {"Inline": 10, "Real": 10, "Completion": 5, "Original": 5,
                                    "Zero": 20, "Start": 1}),
                         ("AsTask", {"Inline": 5, "Real": 5, "Completion": 5, "Original": 5, "Zero": 30})):
        require({k: v for (k, n), v in counts.items() if n == VT + name} == wanted, f"Wrong {name} coverage")
    totals = Counter()
    for (_, name), count in counts.items():
        totals[name] += count
    require(totals == {VT + ".ctor": 51, VT + "AsTask": 50, VT + "GetAwaiter": 62,
                       VA + "GetResult": 57, VT + "get_Result": 112, TA + "ValidateEnd": 57,
                       TT + "get_ResultOnSuccess": 37}, f"Wrong completed chain {totals}")
    expected = {("Fault", VA + "GetResult"): 10, ("Cancel", VA + "GetResult"): 5}
    for name in (VT + "get_Result", TA + "ValidateEnd"):
        expected["Fault", name] = 15
        expected["Cancel", name] = 5
    require(unwinds == expected, f"Wrong unwinds {unwinds}")
    print("verified managed entries", sum(totals.values()), "including unwinds", sum(unwinds.values()))


def rejection(name):
    return ["Wide", name, *(["0"] * 5)]


def check_copies(folder, audit, runtime, methods, core):
    # Use separate assemblies in the scratch directory. Keep the original
    # signatures and interchange only the closed constructor MemberRefs.
    app = (folder / DLL).read_bytes()
    deps = (runtime / "System.Runtime.dll", runtime / CORE)
    bodies = {name: il for name, il in methods.values()}
    for method, other, entry in (("IntValue", "RealValue", "Inline"), ("RealValue", "IntValue", "Real"),
                                 ("FromLong", "FromDouble", "Completion"), ("FromDouble", "FromLong", "Transfer")):
        a, b = bodies["Wide::" + method], bodies["Wide::" + other]
        require(app.count(a) == 1 and all(x[:2] == b"\x02\x73" and x[6:] == b"\x2a" for x in (a, b)),
                "Unknown constructor call")
        sub = folder / method
        sub.mkdir()
        (sub / DLL).write_bytes(app.replace(a, b))
        error = (entry, method, "IL_0001", 3, "operand type mismatch")
        _, events = execute(sub, "audit-swap-" + method, audit, [rejection(entry)], deps, methods, error)
        require(not events, "Entered a mismatched closed constructor")

    original = (runtime / CORE).read_bytes()
    # Invert the branch on _obj in a private AsTask copy. A task-backed
    # output now executes the inline path with its default _result field.
    # Completion must observe zero instead of the wrapped nonzero result.
    as_task = next(body for key, body in core.values() if key == VT + "AsTask")
    require(original.count(as_task) == 1 and as_task[6:10] == b"\x0a\x06\x2d\x0c", "Unknown AsTask branch")
    sub = folder / "branch"
    sub.mkdir()
    shutil.copyfile(folder / DLL, sub / DLL)
    modified = original.replace(as_task, as_task[:8] + b"\x2c" + as_task[9:])
    (sub / CORE).write_bytes(modified)
    _, events = execute(sub, "audit-branch", audit, [["Wide", "Completion", *(["-110"] * 5)]],
                        (deps[0], sub / CORE), methods)
    hits = [row for row in events if row[7] == VT + "AsTask" and row[8] == "enter"]
    digest = sha256(modified).hexdigest()
    require(len(hits) == 5 and all(row[5] == digest for row in hits), "Wrong modified body")

    for name, offset in ((".ctor", "IL_0055"), ("get_Result", "IL_0021"), ("AsTask", "IL_0038")):
        il = next(body for key, body in core.values() if key == VT + name and body[0] == 2)
        require(original.count(il) == 1, "Ambiguous CoreLib body")
        if name == ".ctor":
            # Change the result store to the Int16 token field.
            require(il[:3] == b"\x02\x03\x7d" and il[-8:-5] == b"\x02\x16\x7d", "Unknown constructor")
            patch = il[:3] + il[-5:-1] + il[7:]
            reason = "unsupported linked value awaiter"
        else:
            # An I4 constant cannot replace the generic result field.
            require(il[10:12] == b"\x02\x7b", "Unknown inline payload")
            patch = il[:10] + b"\x16" + bytes(5) + il[16:]
            reason = "unsupported linked value task read"
        sub = folder / ("bad-" + name)
        sub.mkdir()
        shutil.copyfile(folder / DLL, sub / DLL)
        (sub / CORE).write_bytes(original.replace(il, patch))
        error = ("Inline", "Inline", offset, 5, reason)
        _, events = execute(sub, "audit-bad-" + name, audit, [rejection("Inline")],
                            (deps[0], sub / CORE), methods, error)
        require(not events, "Entered malformed CoreLib closure")


def verify(folder, options):
    rows, methods, core = reference(folder, options.image.resolve() if options.image else None)
    hosts = [("trace", options.native)]
    if options.plain:
        hosts.append(("plain", options.plain))
    for mode, host in hosts:
        records, _ = execute(folder, mode, host, rows, None, methods)
        if mode == "trace":
            check_dispatch(records, methods)
    if options.audit:
        runtime = options.runtime.resolve()
        deps = (runtime / "System.Runtime.dll", runtime / CORE)
        records, events = execute(folder, "audit", options.audit, rows, deps, methods)
        check_dispatch(records, methods)
        check_audit(folder, records, events, methods, core, deps[1])
        if options.plain:
            execute(folder, "plain-loaded", options.plain, rows, deps, methods)
        pending = [rejection("Block"), rows[2]]
        error = ("Block", "Block", "IL_0012", 5, "pending task cannot block the current invocation")
        _, events = execute(folder, "audit-pending", options.audit, pending, deps, methods, error)
        verify_waits(events, {"Wide::Block": ["pending"] * len(INPUTS)})
        unwinds = [row[7] for row in events if row[8] == "unwind"]
        expected = ["System.Threading.Tasks.Task::InternalWait",
                    TA + "HandleNonSuccessAndDebuggerNotification", TA + "ValidateEnd", VT + "get_Result"]
        require(unwinds == expected * len(INPUTS), "Wrong pending unwind")
        if options.plain:
            execute(folder, "plain-pending", options.plain, pending, deps, methods, error)
        check_copies(folder, options.audit, runtime, methods, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--runtime", type=Path, help="Microsoft.NETCore.App 10.0.14 directory")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--image", type=Path, help="Existing Release DLL with its runtimeconfig")
    args = parser.parse_args()
    if bool(args.audit) != bool(args.runtime):
        parser.error("Specify --audit and --runtime together")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory() as temp:
            verify(Path(temp), args)
