"""Check ValueTask<T> read dispatch, nested CoreLib IL and the VM wait boundary."""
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

DLL = "AsyncValueReads.dll"
RUNTIME = "10.0.14"
CORE = "System.Private.CoreLib.dll"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
CASES = ("Inline", "Queue", "Fault", "Canceled", "Pool")
VT = "System.Threading.Tasks.ValueTask`1::"
VA = "System.Runtime.CompilerServices.ValueTaskAwaiter`1::"
T = "System.Threading.Tasks.Task::"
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
        run(folder, "build", ["dotnet", "build", HERE / "AsyncValueReads.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncValueReads/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "core.tsv"), table(folder / "methods.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, core, methods = prior
    rows = [line.split("\t") for line in results[1:]]
    require(tuple(row[1] for row in rows) == CASES and all(r[0] == "Reads" and len(r) == 7 for r in rows) and
            [int(r[2]) for r in rows] == [0, 31, 4, 97, 0], "Unexpected reference results")
    for module, items in ((CORE, core), (DLL, methods)):
        require(all(r[0] == module and r[1].startswith("06") and r[3] for r in items)
                and len({r[1] for r in items}) == len(items), "Invalid method identities")
    require(len(core) == 16 and sum(r[2].endswith("::MoveNext") for r in methods) == 2,
            "Missing task bodies")
    return rows, {r[1]: (r[2], bytes.fromhex(r[3])) for r in methods}, {
        r[1]: (r[2], bytes.fromhex(r[3])) for r in core if r[2] != VT + "GetAwaiter"}


def expected_events(case):
    # Per input, count only the newly linked methods. A pooled value uses
    # the source branch. Inline and pooled reads must never visit Task.
    states = {"Inline": 1, "Queue": 4, "Fault": 1, "Canceled": 1, "Pool": 0}[case]
    queued, pool = int(case == "Queue"), int(case == "Pool")
    completed = 2 * states + queued + pool
    successes = states + int(case == "Inline") + 2 * pool
    results = {"Inline": 4, "Queue": 6, "Fault": 2, "Canceled": 2, "Pool": 1}[case]
    counts = {
        VA + "get_IsCompleted": states + queued + pool,
        VA + "GetResult": 2 if case in ("Inline", "Queue") else 1,
        VT + "get_IsCompleted": completed,
        VT + "get_IsCompletedSuccessfully": successes,
        VT + "get_IsCanceled": states + pool,
        VT + "get_IsFaulted": states + pool,
        VT + "get_Result": results,
    }
    if case not in ("Inline", "Pool"):
        counts.update({T + "get_IsCompleted": completed, T + "IsCompletedMethod": completed,
                       T + "get_IsCompletedSuccessfully": successes, T + "get_IsFaulted": states,
                       T + "get_IsCanceled": states, TA + "ValidateEnd": results,
                       T + "get_IsWaitNotificationEnabledOrNotRanToCompletion": results})
        if queued:
            counts[TT + "get_ResultOnSuccess"] = results
    expected = Counter()
    for name, count in counts.items():
        exit_kind = "return"
        if case in ("Fault", "Canceled") and name in (VA + "GetResult", VT + "get_Result", TA + "ValidateEnd"):
            exit_kind = "unwind"
        expected[name, "enter"] = expected[name, exit_kind] = count * len(INPUTS)
    return expected


def check_audit(folder, trace, events, methods, core, path):
    main_id = sha256((folder / DLL).read_bytes()).hexdigest()
    core_id = sha256(path.read_bytes()).hexdigest()
    calls = Counter()
    services = set()
    for _, offset, opcode, operand, entry, caller in trace:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode == "28":
            calls[entry, caller, offset, operand] += 1
    stack = []
    counts = {case: Counter() for case in CASES}
    slow = verify_waits(events, {
        "Reads::Fault": ["fault", "observed"] * len(INPUTS),
        "Reads::Canceled": ["canceled", "canceled"] * len(INPUTS),
    })
    for index, row in enumerate(events):
        if index in slow:
            require(stack and stack[-1][7] == TA + "ValidateEnd", "slow path outside ValidateEnd")
            continue
        if row[6] not in core:
            require(not stack, "Unexpected child of a task reader")
            continue
        entry, origin, caller, offset, operand, target, callee, name, action = row
        require(target == core_id and core[callee][0] == name, "Wrong target or module")
        case = entry.split("::")[1]
        counts[case][name, action] += 1
        if action == "enter":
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
            require(body[il] in (0x28, 0x6f) and body[il+1:il+5] == int(operand, 16).to_bytes(4, "little"),
                    f"Incorrect caller IL {name} {offset}")
            stack.append(row[:-1])
        else:
            require(action in ("return", "unwind") and stack and row[:-1] == stack.pop(), "Unbalanced trace")
    require(not stack, "Missing managed return")
    for case in CASES:
        expected = expected_events(case)
        require(counts[case] == expected, f"{case} unexpected {counts[case]-expected}, missing {expected-counts[case]}")
    print("managed reads including nested calls", sum(sum(x.values()) for x in counts.values()) // 2)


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
    expected = [f"PASS Reads::{row[1]} 5" for row in rows if not error or row[1] != error[0]]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
    diagnostics = []
    if error:
        name, method, offset, reason = error
        token = next(k for k, v in methods.items() if v[0] == "Reads::" + method)
        for x in INPUTS:
            diagnostics += [f"Reads::{name} input={x} expected=0 actual=-2147483648 status=5",
                            f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Reads.{method}]"]
    require(out == expected and err == diagnostics, f"Unexpected {tag} {err[:4]}")
    records = table(trace)
    if tag.startswith("plain"):
        require(not records, "Unexpected plain trace")
    print(tag, out[-1], "rejected", len(diagnostics)//2)
    return records, table(events) if audit else []


def check_dispatch(records, methods):
    seen = Counter()
    for owner, offset, opcode, operand, entry, token in records:
        if not owner.endswith("::MoveNext") or int(opcode, 16) >= 0x10000:
            continue
        name, body = methods[token]
        op = int(opcode, 16)
        instruction = op.to_bytes(1 if op < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(name == owner and body[int(offset[3:], 16):].startswith(instruction), f"Incorrect IL {owner}")
        if offset == "IL_0001" and opcode == "7B":
            require(owner.startswith("Reads+<Invert>" if entry == "Reads::Queue" else "Reads+<Forward>"),
                    "Wrong resumed machine")
            seen[entry] += 1
    require(seen == {"Reads::Queue": 10, "Reads::Pool": 10}, f"Wrong dispatch counts {seen}")


def check_copy(folder, audit, runtime, methods, core):
    # Only temporary copies are modified. Keep the names, signatures, MVID
    # and call tokens. A different valid body must change the result, while
    # an invalid borrow must fail before any managed read is entered.
    original = (runtime / CORE).read_bytes()
    name = VT + "get_IsCompleted"
    il = next(body for key, body in core.values() if key == name)
    require(original.count(il) == 1 and il[:2] == b"\x02\x7b" and il[8:12] == b"\x2d\x02\x17\x2a",
            "Unknown inline arm")
    for tag, at, code, result in (("constant", 10, 0x16, "-1"), ("borrow", 1, 0x7c, "0")):
        sub = folder / tag
        sub.mkdir()
        shutil.copyfile(folder / DLL, sub / DLL)
        patch = original.replace(il, il[:at] + bytes([code]) + il[at+1:])
        (sub / CORE).write_bytes(patch)
        error = ("Inline", "State", "IL_0002", "unsupported linked value task read") if tag == "borrow" else None
        _, events = execute(sub, "audit-" + tag, audit, [["Reads", "Inline", *([result] * 5)]],
                            (runtime / "System.Runtime.dll", sub / CORE), methods, error)
        if error:
            require(not events, "Entered malformed reader")
        else:
            hits = [row for row in events if row[7] == name and row[8] == "enter"]
            digest = sha256(patch).hexdigest()
            require(len(hits) == 10 and all(row[5] == digest for row in hits), "Wrong modified body")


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
        pending = [["Reads", "Block", *(["0"] * 5)], rows[1]]
        error = ("Block", "Block", "IL_0016", "pending task cannot block the current invocation")
        _, events = execute(folder, "audit-pending", options.audit, pending, deps, methods, error)
        verify_waits(events, {"Reads::Block": ["pending"] * len(INPUTS)})
        unwinds = [row[7] for row in events if row[8] == "unwind"]
        expected = ["System.Threading.Tasks.Task::InternalWait",
                    TA + "HandleNonSuccessAndDebuggerNotification", TA + "ValidateEnd", VT + "get_Result"]
        require(unwinds == expected * len(INPUTS), "Wrong pending unwind")
        if options.plain:
            execute(folder, "plain-pending", options.plain, pending, deps, methods, error)
        check_copy(folder, options.audit, runtime, methods, core)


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
