"""Compare two readers and a relay of a Boolean completion source over multiple entries."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncBoolSource.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
READERS = ("Primary", "Secondary")
CHECKS = ("Read", "Poll", "Read", "Late", "Read")
ROUTES = [
    ("Begin", "Early", "Yes", "Repeat", "Transfer", "Poll", "Release"),
    ("Begin", "Release", "No", "Transfer", "Repeat"),
    ("Begin", "Cancel", "Transfer", "Repeat"),
    ("Begin", "TryCancel", "Repeat", "TryTransfer"),
    ("Begin", "Fail", "Transfer", "Repeat"),
    ("Begin", "Multiple", "Repeat", "TryTransfer"),
    ("Queued", "No", "Transfer", "Release"),
    ("Queued", "TryYes", "TryTransfer", "Release"),
    ("Queued", "Cancel", "Repeat", "Transfer"),
    ("Queued", "Fail", "TryTransfer", "Repeat"),
    ("Begin", "Yes", "Transfer", "Release"),
]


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
    require(p.returncode == status, f"Unexpected status in {folder} for {tag}: {p.returncode}")
    return p.stdout.decode().splitlines(), p.stderr.decode().splitlines()


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8-sig").splitlines()]


def reference(folder, image):
    if image is None:
        require(run(folder, "sdk", ["dotnet", "--version"]) == (["10.0.403"], []), "SDK mismatch")
        run(folder, "build", ["dotnet", "build", HERE / "AsyncBoolSource.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncBoolSource/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "reference.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, implementations, methods, fields = prior
    require([r[3] for r in implementations] ==
            ["SetResult", "SetCanceled", "SetException", "TrySetException", "TrySetException",
             "TrySetResult", "TrySetCanceled",
             "SetFromTask", "TrySetFromTask"]
            and len({r[2] for r in implementations}) == len(implementations)
            and all(r[0] == "System.Private.CoreLib.dll" and int(r[4]) > 0 and len(r[5]) == 64
                    for r in implementations), "Missing .NET implementation evidence")
    for name in READERS:
        stored = [row[3] for row in fields if row[0] == name]
        require(len(stored) == 3 and stored[0] == "0602" and
                all(s.startswith("061511") and s.endswith(end) for s, end in zip(stored[1:], ("0102", "0108"))),
                f"Unexpected spills in {name}")
    items = [row.split("\t") for row in results[1:]]
    order = [m for route in ROUTES for m in (*route, *CHECKS)]
    require([r[1] for r in items] == order and all(r[0] == "Source" and len(r) == 7 for r in items),
            "Invalid Boolean schedule")
    expected = [101, 202, 501, 502, 110605, 220705, 202, 101, 501, 110605, 101]
    require([int(r[2]) for r in items if r[1] == "Read"] == [n for n in expected for _ in range(CHECKS.count("Read"))],
            "Unexpected Boolean result")
    return items, {name: (token, bytes.fromhex(body)) for name, token, body in methods}


def check_trace(records, methods, routes):
    tokens = {methods[name][0]: name for name in READERS}
    observed = []
    for owner, offset, op, operand, entry, token in records:
        if token not in tokens:
            continue
        name = tokens[token]
        il = int(offset[3:], 16)
        opcode = int(op, 16)
        raw = opcode.to_bytes(1 if opcode < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(owner.startswith("Source+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(raw), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            observed.append((entry, name))
    wanted = []
    for route in routes:
        completed = False
        for command in route:
            if command in ("Yes", "TryYes", "No", "Fail", "Cancel", "TryCancel", "Multiple"):
                completed = True
            elif command not in ("Begin", "Queued") and not (completed and command == "Release"):
                continue
            wanted.extend(("Source::" + command, reader) for reader in READERS)
        wanted.extend(("Source::Late", reader) for reader in READERS)
    require(observed == wanted, f"Incorrect Boolean dispatch order or count {observed}")


def check_run(folder, prefix, hosts, items, methods, routes, errors):
    path = folder / (prefix + ".tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in items), encoding="ascii")
    expected = [f"PASS Source::{r[1]} 5" for r in items if r[1] not in errors]
    expected.append(f"NovaCLR priority methods={len(items)} rows={len(items)*5} exceptions=0")
    diagnostics = []
    for name, (target, token, offset, status, reason) in errors.items():
        for x in INPUTS:
            diagnostics += [f"Source::{name} input={x} expected=0 actual=-2147483648 status={status}",
                            f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Source.{target}]"]
    for mode, host in hosts:
        tag = prefix + "-" + mode
        trace = folder / (tag + ".tsv")
        out, err = run(folder, tag, [host.resolve(), DLL, path.name, trace.name], 1 if errors else 0)
        require(out == expected and err == diagnostics, f"Unexpected {tag} {err[:4]}")
        if mode == "trace" and routes:
            check_trace(table(trace), methods, routes)
        else:
            require(not trace.read_bytes(), "Unexpected trace")
        print(tag, out[-1], "rejected", len(errors) * 5)


def verify(folder, args):
    items, methods = reference(folder, args.image.resolve() if args.image else None)
    hosts = [("trace", args.native)]
    if args.plain:
        hosts.append(("plain", args.plain))
    check_run(folder, "main", hosts, items, methods, ROUTES, {})
    group = items[:len(ROUTES[0]) + len(CHECKS)]
    probe = ["Source", "Block", *(["0"] * 5)]
    pending = {"Block": ("Block", methods["Block"][0], "IL_0013", 5,
                         "pending task cannot block the current invocation")}
    check_run(folder, "pending", hosts, group[:2] + [probe] + group[2:], methods, ROUTES[:1], pending)

    original = (folder / DLL).read_bytes()
    entry = [["Source", "Begin", *(["0"] * 5)]]
    launch, body = methods["Launch"]
    stores = [i for i in range(len(body) - 4) if body[i] == 0x80 and body[i+4] == 4]
    require(len(stores) == 6 and original.count(body) == 1, "Expected six field stores in Launch")
    _, origin, relay, gate, first, _ = stores
    require(all(body[i-5] == 0x73 for i in (origin, relay, gate)), "Unexpected source constructors")
    # Mutate each direction independently. Both result types project to I4,
    # but neither closed source may be assigned to the other field.
    for name, source, destination in (("to_int", origin, gate), ("to_bool", gate, relay)):
        mismatch = folder / name
        mismatch.mkdir()
        image = bytearray(original)
        at = original.index(body) + source
        image[at+1:at+5] = body[destination+1:destination+5]
        (mismatch / DLL).write_bytes(image)
        denied = {"Begin": ("Launch", launch, f"IL_{source:04X}", 3, "operand type mismatch")}
        check_run(mismatch, name, hosts, entry, methods, [], denied)

    # Feed the second kickoff a genuine Task<int>. Replace both the
    # source and getter so only the final managed argument is ill-typed.
    mismatch = folder / "reader"
    mismatch.mkdir()
    image = bytearray(original)
    state = methods["State"][1]
    gate_load = b"\x7e" + body[gate + 1:gate + 5]
    at = first + 5
    require(state.count(gate_load) == 1 and body[at:at + 5] == b"\x7e" + body[origin + 1:origin + 5]
            and body[at + 5] == 0x6f and body[at + 10] == 0x28, "Missing second reader")
    start = state.index(gate_load)
    require(state[start + 5] == 0x6f, "Missing Task<int> getter")
    base = original.index(body) + at
    image[base:base + 10] = state[start:start + 10]
    (mismatch / DLL).write_bytes(image)
    denied = {"Begin": ("Launch", launch, f"IL_{at + 10:04X}", 3, "operand type mismatch")}
    check_run(mismatch, "reader", hosts, entry, methods, [], denied)

    # Reject a noncanonical Boolean before publishing completion or
    # dispatching either continuation. A later Yes must still wake both.
    mismatch = folder / "invalid_result"
    mismatch.mkdir()
    image = bytearray(original)
    token, body = methods["TryYes"]
    require(original.count(body) == 1 and body[0] == 0x7e and body[5:7] == b"\x17\x6f",
            "Missing Boolean argument")
    image[original.index(body) + 5] = 0x18
    (mismatch / DLL).write_bytes(image)
    probe = ["Source", "TryYes", *(["0"] * 5)]
    denied = {"TryYes": ("TryYes", token, "IL_0006", 3, "invalid Boolean task result")}
    check_run(mismatch, "invalid_result", hosts, group[:2] + [probe] + group[2:], methods, ROUTES[:1], denied)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--image", type=Path, help="Existing Release DLL with its runtimeconfig")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory() as temp:
            verify(Path(temp), args)
