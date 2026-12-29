"""Small development differential for Boolean async methods, value tasks and completion snapshots."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncBoolean.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
ROUTES = [
    ("ReadyYes",), ("ReadyNo",), ("Begin", "Open", "Tail", "Poll", "Yes"),
    ("Begin", "TailConfigured", "Configure", "No"), ("Begin", "No", "Open", "Tail"),
    ("Begin", "Configure", "Tail", "Fail"), ("Begin", "TailConfigured", "Cancel", "Open"),
    ("ReadyNo",),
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
        run(folder, "build", ["dotnet", "build", HERE / "AsyncBoolean.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncBoolean/release" / DLL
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
            ["Preserve", "AsTask", "GetAwaiter", "ConfigureAwait", "GetResult", "GetAwaiter"]
            and all(r[0] == "System.Private.CoreLib.dll" and int(r[4]) > 0 and len(r[5]) == 64
                    for r in implementations), "Missing .NET implementation evidence")
    (task,) = [row for row in fields if row[0] == "Match" and row[2].startswith("<saved>")]
    (value,) = [row for row in fields if row[0] == "Consume" and row[2].startswith("<saved>")]
    require(task[3].startswith("061512") and value[3].startswith("061511") and
            all(row[3].endswith("0102") for row in [task, value]) and
            [row[0] for row in fields if row[3] == "0602"] == ["Match", "Consume"],
            "Unexpected Boolean spills")
    items = [row.split("\t") for row in results[1:]]
    order = [m for route in ROUTES for m in (*route, "Read", "Poll", "Read")]
    require([r[1] for r in items] == order and all(r[0] == "Flags" and len(r) == 7 for r in items),
            "Invalid Boolean schedule")
    expected = [101, 201, 101, 202, 201, 604, 501, 201]
    require([int(r[2]) for r in items if r[1] == "Read"] == [n for n in expected for _ in range(2)],
            "Unexpected Boolean result")
    return items, {name: (token, bytes.fromhex(body)) for name, token, body in methods}, value


def check_trace(records, methods, routes):
    tokens = {methods[name][0]: name for name in ("Test", "Match", "Consume")}
    observed = []
    for owner, offset, op, operand, entry, token in records:
        if token not in tokens:
            continue
        name = tokens[token]
        il = int(offset[3:], 16)
        opcode = int(op, 16)
        raw = opcode.to_bytes(1 if opcode < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(owner.startswith("Flags+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(raw), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            observed.append((entry, name))
    wanted = []
    for route in routes:
        wanted.extend(("Flags::" + route[0], name) for name in ("Test", "Match", "Consume"))
        completed = opened = tail = False
        for command in route[1:]:
            entry = "Flags::" + command
            if command == "Poll":
                continue
            if command in ("Tail", "TailConfigured"):
                tail = True
                wanted.append((entry, "Consume"))
                continue
            if command in ("Yes", "No", "Fail", "Cancel"):
                completed = True
                wanted.append((entry, "Test"))
            else:
                opened = True
            if opened:
                wanted.append((entry, "Match"))
                if completed and tail:
                    wanted.append((entry, "Consume"))
    require(observed == wanted, f"Incorrect Boolean dispatch order or count {observed}")


def check_run(folder, prefix, hosts, items, methods, routes, errors):
    path = folder / (prefix + ".tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in items), encoding="ascii")
    expected = [f"PASS Flags::{r[1]} 5" for r in items if r[1] not in errors]
    expected.append(f"NovaCLR priority methods={len(items)} rows={len(items)*5} exceptions=0")
    diagnostics = []
    for name, (target, token, offset, status, reason) in errors.items():
        for x in INPUTS:
            diagnostics += [f"Flags::{name} input={x} expected=0 actual=-2147483648 status={status}",
                            f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Flags.{target}]"]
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


def private_field(image, saved):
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
    _, token, name, signature = saved
    rid = int(token, 16) - 0x04000000
    field = base + (rid - 1) * 6
    string = streams[b"#Strings"] + num(field + 2)
    blob = streams[b"#Blob"] + num(field + 4)
    raw = bytes.fromhex(signature)
    require(1 <= rid <= rows[4] and num(field) == 1 and image.startswith(name.encode() + b"\0", string)
            and image.startswith(bytes([len(raw)]) + raw, blob), "Invalid private field")
    return field


def verify(folder, args):
    items, methods, saved = reference(folder, args.image.resolve() if args.image else None)
    hosts = [("trace", args.native)]
    if args.plain:
        hosts.append(("plain", args.plain))
    check_run(folder, "main", hosts, items, methods, ROUTES, {})
    start = sum(len(route) + 3 for route in ROUTES[:2])
    group = items[start:start + len(ROUTES[2]) + 3]
    probe = ["Flags", "Block", *(["0"] * 5)]
    pending = {"Block": ("Block", methods["Block"][0], "IL_000E", 5,
                         "pending task cannot block the current invocation")}
    check_run(folder, "pending", hosts, group[:4] + [probe] + group[4:], methods, ROUTES[2:3], pending)

    original = (folder / DLL).read_bytes()
    entry = [["Flags", "Begin", *(["0"] * 5)]]
    start_token, body = methods["Start"]
    stores = [i for i in range(len(body) - 4) if body[i] == 0x80 and body[i+4] == 4]
    require(len(stores) == 7 and original.count(body) == 1, "Expected three result fields after four initializers")
    first, _, final = stores[-3:]
    require(body[final-5] == 0x28 and body[final-1] == 6, "Missing Consume kickoff")

    # The closed types of the first and last statics differ even though
    # their eventual successful values share the I4 stack representation.
    mismatch = folder / "mismatch"
    mismatch.mkdir()
    image = bytearray(original)
    at = original.index(body) + first
    image[at+1:at+5] = body[final+1:final+5]
    (mismatch / DLL).write_bytes(image)
    denied = {"Begin": ("Start", start_token, f"IL_{first:04X}", 3, "operand type mismatch")}
    check_run(mismatch, "mismatch", hosts, entry, methods, [], denied)

    public = folder / "public"
    public.mkdir()
    image = bytearray(original)
    image[private_field(original, saved)] = 6
    (public / DLL).write_bytes(image)
    token = body[final-4:final][::-1].hex().upper()
    failed = {"Begin": ("Consume", token, "IL_0000", 5, "unsupported TypeDef layout or hierarchy")}
    check_run(public, "public", hosts, entry, methods, [], failed)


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
