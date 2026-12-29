"""Validate Task-backed ValueTask<T>, carried inputs and the registered CoreLib copy."""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncWrapped.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
ROUNDS = [("Signal", "Release"), ("Release", "No"), ("Fail",), ("Cancel",), ("No", "Release")]
READERS = ("Bridge", "Consume")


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
    require(status == p.returncode, f"Unexpected exit {tag} {p.returncode} {p.stderr[:240]}")
    return p.stdout.decode().splitlines(), p.stderr.decode().splitlines()


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8-sig").splitlines()]


def reference(folder, image):
    if image is None:
        require(run(folder, "sdk", ["dotnet", "--version"]) == (["10.0.403"], []), "SDK mismatch")
        run(folder, "build", ["dotnet", "build", HERE / "AsyncWrapped.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncWrapped/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "framework.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, framework, methods, fields = prior
    require([row[3] for row in framework] ==
            [".ctor", "GetAwaiter", ".ctor", "AsTask", "get_IsCompleted", "get_Result", "GetResult"] and
            len({row[2] for row in framework}) == len(framework), "Missing framework methods")
    for module, _, token, name, size, digest, body in framework:
        il = bytes.fromhex(body)
        require(module == "System.Private.CoreLib.dll" and token.startswith("06") and
                len(il) == int(size) > 0 and sha256(il).hexdigest().upper() == digest, name)
    captured = {(owner, name): sig for owner, name, _, sig in fields}
    require(captured["Bridge", "input"].startswith("061511") and captured["Bridge", "input"].endswith("0102")
            and captured["Consume", "input"].startswith("061512") and captured["Consume", "input"].endswith("0102")
            and captured["Bridge", "<>u__1"].endswith("0102") and captured["Bridge", "<>u__2"].endswith("0108")
            and captured["Bridge", "<flag>5__2"] == "0602", "Unexpected captures")
    rows = [row.split("\t") for row in results[1:]]
    order = ["Null", "Local", "Integer"]
    for route in ROUNDS:
        order.extend(("Begin", "Poll"))
        for operation in route:
            order.extend((operation, "Poll"))
        order.extend(("Read", "Poll", "Read"))
    require([r[1] for r in rows] == order and all(r[0] == "Wrapped" and len(r) == 7 for r in rows),
            "Wrong reference schedule")
    require([int(r[2]) for r in rows if r[1] == "Read"] ==
            [v for v in (101, 202, 607, 501, 202) for _ in range(2)], "Wrong outcomes")
    return rows, {name: (token, bytes.fromhex(body)) for name, token, body in methods}, framework


def check_trace(records, methods, routes, audit):
    tokens = {methods[name][0]: name for name in READERS}
    observed = []
    for owner, offset, op, operand, entry, token in records:
        if token not in tokens:
            continue
        name = tokens[token]
        il, opcode = int(offset[3:], 16), int(op, 16)
        # The audit host also reports VM service IDs in a separate range.
        if audit and 0x10000 <= opcode < 0x20000:
            continue
        instruction = opcode.to_bytes(1 if opcode < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(owner.startswith("Wrapped+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(instruction), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            observed.append((entry, name))
    expected = []
    for route in routes:
        expected.extend(("Wrapped::Begin", name) for name in READERS)
        for i, action in enumerate(route):
            if action != "Release" or i:
                expected.append(("Wrapped::" + action, "Bridge"))
            if i == len(route) - 1:
                expected.append(("Wrapped::" + action, "Consume"))
    require(observed == expected, f"Unexpected dispatch sequence {observed}")


def check_audit(folder, events, core, methods, framework, rows):
    main_sha = sha256((folder / DLL).read_bytes()).hexdigest()
    core_sha = sha256(core.read_bytes()).hexdigest()
    getter, ctor = framework[1][2], framework[2][2]
    getter_il = bytes.fromhex(framework[1][-1])
    require(getter_il[:2] == bytes([2, 0x73]) and getter_il[6:] == b"\x2a", "Wrong getter")
    operand = f"{int.from_bytes(getter_il[2:6], 'little'):08X}"
    names = {token: il for token, il in methods.values()}
    observed = Counter()
    index = 0
    while index < len(events):
        current = events[index]
        if current[6] != getter:
            require(current[6] != ctor, "Unpaired constructor")
            index += 1
            continue
        entry, origin, owner, offset, ref, target, _, qualified, action = current
        il = int(offset[3:], 16)
        require(origin == main_sha and target == core_sha and action == "enter" and
                qualified == "System.Threading.Tasks.ValueTask`1::GetAwaiter" and
                names[owner][il:il+5] == b"\x28" + int(ref, 16).to_bytes(4, "little"), "Getter identity")
        interior = [entry, core_sha, getter, "IL_0001", operand, core_sha, ctor,
                    "System.Runtime.CompilerServices.ValueTaskAwaiter`1::.ctor"]
        require(events[index+1:index+4] == [interior + ["enter"], interior + ["return"],
                                             current[:-1] + ["return"]], "Incorrect nested copy")
        index += 4
        observed[entry] += 1
    counts = Counter(row[1] for row in rows)
    multiplicity = {"Begin": 1, "Integer": 5, "Local": 10, "Poll": 5, "Read": 10}
    expected = {"Wrapped::" + key: factor * counts[key] for key, factor in multiplicity.items()}
    require(observed == expected, f"Missing managed copies {observed}")
    print("registered CoreLib getters + copying constructors", sum(observed.values()))


def check_run(folder, prefix, hosts, rows, methods, routes, error=None, registered=None):
    path = folder / (prefix + ".tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    expected = [f"PASS Wrapped::{r[1]} 5" for r in rows if not error or r[1] != error[0]]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
    diagnostics = []
    if error:
        name, method, offset, code, reason = error
        for x in INPUTS:
            diagnostics += [f"Wrapped::{name} input={x} expected=0 actual=-2147483648 status={code}",
                            f"  invoke: 0x{methods[method][0]} {offset}: {reason} [{DLL}!Wrapped.{method}]"]
    for mode, host in hosts:
        tag = prefix + "-" + mode
        trace = folder / (tag + ".tsv")
        events = folder / (tag + "-events.tsv")
        args = [host.resolve()]
        if registered:
            runtime, framework = registered
            core = runtime / "System.Private.CoreLib.dll"
            args += ["--load", runtime / "System.Runtime.dll", "--load", core]
        args += [DLL, path.name, trace.name]
        if mode == "audit":
            args.append(events.name)
        out, err = run(folder, tag, args, int(bool(error)))
        require(out == expected and err == diagnostics, f"Unexpected {tag} {err[:4]}")
        if mode != "plain" and routes:
            check_trace(table(trace), methods, routes, mode == "audit")
        else:
            require(not trace.read_bytes(), "Unexpected trace")
        if mode == "audit":
            check_audit(folder, table(events), core, methods, framework, rows)
        print(tag, out[-1], "rejected", 5 if error else 0)


def verify(folder, options):
    rows, methods, framework = reference(folder, options.image.resolve() if options.image else None)
    hosts = [("trace", options.native)]
    if options.plain:
        hosts.append(("plain", options.plain))
    check_run(folder, "main", hosts, rows, methods, ROUNDS)
    group = rows[3:12]
    probe = ["Wrapped", "Block", *(["0"] * 5)]
    error = ("Block", "Block", "IL_000E", 5, "pending task cannot block the current invocation")
    check_run(folder, "pending", hosts, group[:2] + [probe] + group[2:], methods, ROUNDS[:1], error)

    # Replace only the newobj operand. Neither Task<T> can construct the other ValueTask<T>.
    original = (folder / DLL).read_bytes()
    for method, other, entry in (("Wrap", "WrapInt", "Null"), ("WrapInt", "Wrap", "Integer")):
        mismatch = folder / method
        mismatch.mkdir()
        body = methods[method][1]
        replacement = methods[other][1]
        for il in (body, replacement):
            require(il[:2] == b"\x02\x73" and il[6:] == b"\x2a" and original.count(il) == 1,
                    "Constructor not unique")
        (mismatch / DLL).write_bytes(original.replace(body, replacement))
        denied = (entry, method, "IL_0001", 3, "operand type mismatch")
        check_run(mismatch, method, hosts, [["Wrapped", entry, *(["0"] * 5)]], methods, [], denied)
    if options.audit:
        registered = [("audit", options.audit)]
        if options.plain:
            registered.append(("plain", options.plain))
        check_run(folder, "registered", registered, rows, methods, ROUNDS,
                  registered=(options.runtime.resolve(), framework))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--image", type=Path, help="Existing Release DLL with its runtimeconfig")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--runtime", type=Path, help="Microsoft.NETCore.App 10.0.14 directory")
    args = parser.parse_args()
    if bool(args.audit) != bool(args.runtime):
        parser.error("Specify --audit and --runtime together")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory() as temp:
            verify(Path(temp), args)
