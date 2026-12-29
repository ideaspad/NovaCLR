"""Small development differential for repeated suspension and asynchronous cleanup."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncLoop.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
ROUTES = [
    ("Control", "Step", "Step", "Step"),
    ("Start", "Step", "Step", "Poll", "Step", "Finish", "Poll", "Seal"),
    ("Start", "Step", "Cancel", "Finish", "Seal"),
    ("Start", "Step", "Step", "Fail", "Finish", "Seal"),
    ("Start", "Cancel", "Replace"),
    ("Start", "Step", "Fail", "Abort"),
    ("Start", "Step", "Cancel", "Finish", "Reject"),
    ("Start", "Step", "Step", "Step", "Finish", "Seal"),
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
        run(folder, "build", ["dotnet", "build", HERE / "AsyncLoop.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncLoop/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "reference.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, implementations, methods, fields = prior
    require([r[3] for r in implementations] == ["WhenAll", "SetResult", "SetCanceled", "SetException", "GetAwaiter"]
            and all(r[0] == "System.Private.CoreLib.dll" and int(r[4]) > 0 and len(r[5]) == 64
                    for r in implementations), "Missing .NET implementation evidence")
    worker = [row for row in fields if row[0] == "Worker"]
    require(len(worker) == 8 and [r[3] for r in worker].count("0608") == 4 and
            [r[3] for r in worker].count("061C") == 1 and
            len({r[3] for r in worker if r[2].startswith("<>u__")}) == 3, "Unexpected worker layout")
    items = [row.split("\t") for row in results[1:]]
    order = [m for route in ROUTES for m in (*route, "Poll", "Read")]
    require([r[1] for r in items] == order and all(r[0] == "Loop" and len(r) == 7 for r in items),
            "Invalid loop schedule")
    require([int(r[2]) for r in items if r[1] == "Read"] ==
            [1822, 1822, 220501, 110604, 110705, 220501, 110804, 1822], "Unexpected reference cleanup")
    return items, {name: (token, bytes.fromhex(body)) for name, token, body in methods}, worker


def check_trace(records, methods, routes):
    tokens = {methods[name][0]: name for name in ("Simple", "Worker", "Observe")}
    observed = []
    for owner, offset, op, operand, entry, token in records:
        if token not in tokens:
            continue
        name = tokens[token]
        il = int(offset[3:], 16)
        opcode = int(op, 16)
        raw = opcode.to_bytes(1 if opcode < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(owner.startswith("Loop+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(raw), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            observed.append((entry, name))
    wanted = []
    for route in routes:
        worker = "Simple" if route[0] == "Control" else "Worker"
        for index, command in enumerate(route):
            entry = "Loop::" + command
            if command != "Poll":
                wanted.extend([(entry, worker)] * 2)
            if index in (0, len(route) - 1):
                wanted.append((entry, "Observe"))
    require(observed == wanted, f"Incorrect dispatch order or count {observed}")


def check_run(folder, prefix, hosts, items, methods, routes, errors):
    path = folder / (prefix + ".tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in items), encoding="ascii")
    expected = [f"PASS Loop::{r[1]} 5" for r in items if r[1] not in errors]
    expected.append(f"NovaCLR priority methods={len(items)} rows={len(items)*5} exceptions=0")
    diagnostics = []
    for name, (target, token, offset, reason) in errors.items():
        for x in INPUTS:
            diagnostics += [f"Loop::{name} input={x} expected=0 actual=-2147483648 status=5",
                            f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Loop.{target}]"]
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


def private_fields(image, worker):
    # Locate the actual FieldDef rows in this small Release image. Require
    # short heap and table indices before touching any byte of the replica.
    def num(offset, count=2):
        return int.from_bytes(image[offset:offset + count], "little")

    root = image.index(b"BSJB")
    cursor = root + 16 + num(root + 12, 4)
    count = num(cursor + 2)
    cursor += 4
    streams = {}
    for _ in range(count):
        end = image.index(0, cursor + 8)
        streams[image[cursor + 8:end]] = root + num(cursor, 4)
        cursor = (end + 4) & ~3
    head = streams[b"#~"]
    valid = num(head + 8, 8)
    cursor = head + 24
    rows = [0] * 64
    for table_id in range(64):
        if valid & (1 << table_id):
            rows[table_id] = num(cursor, 4)
            cursor += 4
    require(image[head + 6] & 7 == 0 and max(rows) < 16384, "Expected small metadata indices")
    base = cursor + sum(count * width for count, width in zip(rows, (10, 6, 14, 2)))
    result = []
    for _, token, name, signature in worker:
        rid = int(token, 16) - 0x04000000
        field = base + (rid - 1) * 6
        string = streams[b"#Strings"] + num(field + 2)
        blob = streams[b"#Blob"] + num(field + 4)
        raw = bytes.fromhex(signature)
        require(1 <= rid <= rows[4] and num(field) == 1 and image.startswith(name.encode() + b"\0", string)
                and image.startswith(bytes([len(raw)]) + raw, blob), "Invalid private field")
        result.append(field)
    return result


def verify(folder, args):
    items, methods, worker = reference(folder, args.image.resolve() if args.image else None)
    hosts = [("trace", args.native)]
    if args.plain:
        hosts.append(("plain", args.plain))
    check_run(folder, "main", hosts, items, methods, ROUTES, {})
    errors = {"Orphan": ("Orphan", methods["Orphan"][0], "IL_0000",
                         "pending async operation cannot leave invocation"),
              "Block": ("Block", methods["Block"][0], "IL_000D", "pending task cannot block the current invocation")}
    start = len(ROUTES[0]) + 2
    group = items[start:start + len(ROUTES[1]) + 2]
    recovery = group[:2] + [["Loop", name, *(["0"] * 5)] for name in errors] + group[2:]
    check_run(folder, "recovery", hosts, recovery, methods, ROUTES[1:2], errors)

    # The two Worker kickoff calls in Start share a MethodDef operand.
    body = methods["Start"][1]
    calls = [body[i+1:i+5] for i in range(len(body) - 4) if body[i] == 0x28 and body[i+4] == 6]
    (kickoff,) = {c for c in calls if calls.count(c) == 2}
    denied = {"Start": ("Worker", kickoff[::-1].hex().upper(), "IL_0000", "unsupported TypeDef layout or hierarchy")}
    original = (folder / DLL).read_bytes()
    offsets = private_fields(original, worker)
    for prefix in ("repeated", "public"):
        subdir = folder / prefix
        subdir.mkdir()
        image = bytearray(original)
        if prefix == "repeated":
            # Duplicate a non-primary awaiter shape.
            previous, last = offsets[-2:]
            image[last+4:last+6] = image[previous+4:previous+6]
        else:
            # Turn a private Int32 spill into an unmatched kickoff input.
            image[offsets[0]] = 6
        (subdir / DLL).write_bytes(image)
        check_run(subdir, prefix, hosts, [["Loop", "Start", *(["0"] * 5)]], methods, [], denied)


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
