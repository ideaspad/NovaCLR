"""Verify closed generic C# async kickoffs, suspension, resumption and fault propagation."""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "GenericAsync.dll"
RUNTIME = "10.0.14"
CORE = "System.Private.CoreLib.dll"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
CASES = ("I32", "I64", "Both", "Value", "Fault", "ClosedInput", "Rethrow", "Start", "Complete", "Release",
         "Recall", "Cancel", "PostFault", "RecallFault")
OFFSETS = (101, 103, 107, 109, 113, 127, 131, 137, 139, 149, 151, 157, 163, 167)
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
        run(folder, "build", ["dotnet", "build", HERE / "GenericAsync.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/GenericAsync/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, *(table(folder / path) for path in ("core.tsv", "methods.tsv", "fields.tsv", "specs.tsv"))
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, core, methods, fields, specs = prior
    rows = [line.split("\t") for line in results[1:]]
    expected = [["GenericAsync", case] + [str((x + n + 2**31) % 2**32 - 2**31) for x in INPUTS]
                for case, n in zip(CASES, OFFSETS)]
    require(rows == expected, "Unexpected reference outputs")
    for items in (core, methods):
        require(all(r[0].startswith("06") and r[2] and r[3] for r in items)
                and len({r[0] for r in items}) == len(items), "Invalid method identities")
    require(len(core) == 5 and sum(r[1].endswith("::MoveNext") for r in methods) == 4, "Missing task bodies")
    field_sig = {(owner, name): sig for owner, _, name, _, sig in fields}
    for machine in ("Hold", "Carry", "Read", "Recover"):
        kickoff, = [r for r in methods if r[1] == "GenericAsync::" + machine]
        require(kickoff[3].startswith("1001") and "1E00" in kickoff[3] and kickoff[4].endswith("011E00")
                and field_sig[machine, "<>t__builder"].endswith("011300"), f"Wrong generic signature {machine}")
    require(field_sig["Hold", "value"] == field_sig["Carry", "value"] == field_sig["Recover", "fallback"] ==
            "061300" and field_sig["Read", "work"] == field_sig["Recover", "work"] and
            field_sig["Read", "work"].endswith("011300"), "Missing generic input")
    awaiters = [sig for (m, name), sig in field_sig.items() if m == "Recover" and name.startswith("<>u__")]
    require(len(awaiters) == 2 and {sig[-4:] for sig in awaiters} == {"1300", "0108"},
            "Missing distinct generic and literal awaiter slots")
    return rows, {r[0]: (r[1], bytes.fromhex(r[2])) for r in methods}, {
        r[0]: (r[1], bytes.fromhex(r[2])) for r in core}, specs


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
    expected = [f"PASS GenericAsync::{row[1]} 5" for row in rows if not error or row[1] != error[0]]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
    diag = []
    if error:
        name, method, token, offset, status, reason = error
        for x in INPUTS:
            diag += [f"GenericAsync::{name} input={x} expected=0 actual=-2147483648 status={status}",
                     f"  invoke: 0x{token} {offset}: {reason} [{DLL}!GenericAsync.{method}]"]
    require(out == expected and err == diag, f"Unexpected {tag} {err[:4]}")
    records = table(trace)
    if tag.startswith("plain"):
        require(not records, "Unexpected plain trace")
    print(tag, out[-1], "rejected", len(diag)//2)
    return records, table(events) if tag.startswith("audit") else []


def check_dispatch(records, methods, specs):
    # Both instantiations share the same MoveNext definition. Check the closed call site as well.
    calls = {token: (name, sig) for token, sig, owner, name in specs
             if owner == "GenericAsync" and token.startswith("2B")}
    expected_sites = {("I32", "Hold", "0A0108"): 5, ("I64", "Hold", "0A010A"): 5,
                      ("Both", "Hold", "0A0108"): 5, ("Both", "Hold", "0A010A"): 10,
                      ("Value", "Carry", "0A0108"): 5, ("Value", "Carry", "0A010A"): 5,
                      ("Fault", "Hold", "0A010A"): 5, ("ClosedInput", "Read", "0A010A"): 5,
                      ("Rethrow", "Recover", "0A010A"): 5, ("Start", "Recover", "0A0108"): 1,
                      ("Start", "Recover", "0A010A"): 1, ("Cancel", "Hold", "0A010A"): 5,
                      ("PostFault", "Recover", "0A010A"): 1}
    expected = {("I32", "Hold"): 10, ("I64", "Hold"): 10, ("Both", "Hold"): 25,
                ("Value", "Carry"): 20, ("Fault", "Hold"): 10, ("ClosedInput", "Read"): 10,
                ("Rethrow", "Recover"): 15, ("Start", "Recover"): 2, ("Complete", "Recover"): 2,
                ("Release", "Recover"): 2, ("Cancel", "Hold"): 10, ("PostFault", "Recover"): 3}
    sites = Counter()
    seen = Counter()
    for owner, offset, opcode, operand, entry, token in records:
        if int(opcode, 16) >= 0x10000:
            continue
        if operand in calls and opcode == "28":
            sites[entry.split("::")[1], *calls[operand]] += 1
        elif not owner.endswith("::MoveNext") and owner not in {
                "GenericAsync::Hold", "GenericAsync::Read", "GenericAsync::Carry", "GenericAsync::Recover"}:
            continue
        name, body = methods[token]
        op = int(opcode, 16)
        instruction = op.to_bytes(1 if op < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(name == owner and body[int(offset[3:], 16):].startswith(instruction), f"Incorrect IL {owner}")
        if owner.endswith("::MoveNext") and offset == "IL_0001" and opcode == "7B":
            seen[entry.split("::")[1], name.split("<", 1)[1].split(">")[0]] += 1
    require(sites == expected_sites, f"Wrong closed calls {sites}")
    require(seen == expected, f"Wrong dispatch counts {seen}")
    print("verified MethodSpec calls", sum(sites.values()), "MoveNext dispatches", sum(seen.values()))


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
    require(counts == {VT + "GetAwaiter": 20, VA + "GetResult": 20, VT + "get_Result": 30,
                       TA + "ValidateEnd": 30, TT + "get_ResultOnSuccess": 20}, f"Wrong completed chain {counts}")
    expected = {(case, name): 5 for case in ("Rethrow", "RecallFault")
                for name in (VA + "GetResult", VT + "get_Result", TA + "ValidateEnd")}
    require(unwinds == expected, f"Wrong unwinds {unwinds}")
    print("verified managed entries", sum(counts.values()), "including unwinds", sum(unwinds.values()))


def check_rejection(folder, host, deps, methods, specs, rows):
    original = (folder / DLL).read_bytes()
    bodies = {name.split("::")[-1]: (token, il) for token, (name, il) in methods.items()
              if not name.endswith("::MoveNext")}
    entries = {row[1]: row for row in rows}

    def check(tag, entry, method, before, after, offset, reason, good="Value", status=3):
        require(original.count(before) == 1 and before != after and len(before) == len(after), "Bad patch")
        sub = folder / tag
        sub.mkdir()
        (sub / DLL).write_bytes(original.replace(before, after))
        error = entry, method, bodies[method][0], f"IL_{offset:04X}", status, reason
        tests = [["GenericAsync", entry, *(["0"] * 5)], entries[good]]
        trace, events = execute(sub, "audit-" + tag, host, tests, deps, error)
        # No instruction from the rejected method may run. The other closure
        # still works in the same context. Only Value invokes the audited BCL chain.
        require(trace and all(item[4] == "GenericAsync::" + good for item in trace) and
                bool(events) == (good == "Value") and all(item[0] == "GenericAsync::" + good for item in events),
                "Unverified entry reached execution")

    def rewrite(tag, entry, method, old, new, reason):
        body = bodies[method][1]
        require(body.count(old) == 1, "Unexpected call or store")
        check(tag, entry, method, body, body.replace(old, new), body.index(old), reason)

    def token_bytes(token):
        return int(token, 16).to_bytes(4, "little")

    def field(machine, argument="Int32"):
        # Oracle substituted Int32 for !!0 and Int64 for !0 when resolving MemberRefs.
        result, = [token_bytes(t) for t, sig, parent, name in specs if name == "value" and sig == "061300"
                   and parent.startswith(f"GenericAsync+<{machine}>") and parent.endswith(f"[System.{argument}]")]
        return result

    def start(machine):
        result, = [b"\x28" + token_bytes(t) for t, _, _, name in specs if name == "Start" and t.startswith("2B")
                   and b"\x28" + token_bytes(t) in bodies[machine][1]]
        return result

    def hold(element):
        result, = [token_bytes(t) for t, sig, owner, name in specs
                   if name == "Hold" and owner == "GenericAsync" and sig == "0A01" + element]
        return b"\x28" + result

    store = b"\x7d" + field("Hold")
    rewrite("scope", "I32", "Hold", store, b"\x7d" + field("Hold", "Int64"), "generic variable outside caller scope")
    rewrite("owner", "I32", "Hold", store, b"\x7d" + field("Carry"), "mismatched closed async field owner")
    rewrite("read", "I32", "Hold", store, b"\x7b" + field("Hold"), "invalid async parameter capture")
    rewrite("wide-read", "I64", "Hold", store, b"\x7b" + field("Hold"), "numeric spill outside MoveNext")
    rewrite("transition", "I32", "Hold", start("Hold"), start("Read"), "mismatched closed async transition")
    rewrite("narrow", "I64", "I64", hold("0A"), hold("08"), "operand type mismatch")
    rewrite("wide", "I32", "I32", hold("08"), hold("0A"), "operand type mismatch")

    # The blob is shared by all instantiations of this signed scalar in this image.
    # A consumer of the other scalar must remain callable.
    for entry, good, old, new in (("I32", "I64", "08", "09"), ("I64", "I32", "0A", "0B")):
        offset = bodies[entry][1].index(hold(old))
        check("unsigned-" + entry, entry, entry, bytes.fromhex("030A01" + old), bytes.fromhex("030A01" + new),
              offset, "unsupported typed slot", good, 5)

def verify(folder, options):
    rows, methods, core, specs = reference(folder, options.image.resolve() if options.image else None)
    records, _ = execute(folder, "trace", options.native, rows)
    check_dispatch(records, methods, specs)
    execute(folder, "plain", options.plain, rows)
    runtime = options.runtime.resolve()
    deps = (runtime / "System.Runtime.dll", runtime / CORE)
    records, events = execute(folder, "audit", options.audit, rows, deps)
    check_dispatch(records, methods, specs)
    check_audit(folder, records, events, methods, core, deps[1])
    execute(folder, "plain-loaded", options.plain, rows, deps)
    check_rejection(folder, options.audit, deps, methods, specs, rows)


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
