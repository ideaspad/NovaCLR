"""Small development differential for preserved ValueTask<int> results and cleanup."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncValueChain.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
ROUTES = [
    ("Inline",), ("Ready",), ("Warm", "Poll", "Open", "Finish"),
    ("Begin", "Open", "Poll", "Supply", "Finish"), ("Begin", "Supply", "Poll", "Open", "Finish"),
    ("Begin", "Fail", "Poll", "Open", "Finish"), ("Begin", "Open", "Cancel", "Finish"),
    ("Begin", "Cancel", "Open", "Replace"), ("Begin", "Open", "Fail", "Abort"), ("Ready",),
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
        run(folder, "build", ["dotnet", "build", HERE / "AsyncValueChain.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncValueChain/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "reference.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, implementations, methods, fields = prior
    require([r[3] for r in implementations] == ["Preserve", "AsTask", "GetAwaiter", "ConfigureAwait", "GetResult"]
            and all(r[0] == "System.Private.CoreLib.dll" and int(r[4]) > 0 and len(r[5]) == 64
                    for r in implementations), "Missing .NET implementation evidence")
    (saved,) = [row for row in fields if row[0] == "Consume" and row[2].startswith("<saved>")]
    require(saved[3].startswith("061511") and saved[3].endswith("0108"), "Unexpected preserved value field")
    items = [row.split("\t") for row in results[1:]]
    order = [m for route in ROUTES for m in (*route, "Read", "Poll", "Read")]
    require([r[1] for r in items] == order and all(r[0] == "Chain" and len(r) == 7 for r in items),
            "Invalid preserved value schedule")
    expected = [12, 468, -12, 468, 468, 605, 501, 706, 501, 468]
    require([int(r[2]) for r in items if r[1] == "Read"] == [n for n in expected for _ in range(2)],
            "Unexpected preserved result")
    return items, {name: (token, bytes.fromhex(body)) for name, token, body in methods}, saved


def check_trace(records, methods, routes):
    tokens = {methods[name][0]: name for name in ("Direct", "Produce", "Consume")}
    observed = []
    for owner, offset, op, operand, entry, token in records:
        if token not in tokens:
            continue
        name = tokens[token]
        il = int(offset[3:], 16)
        opcode = int(op, 16)
        raw = opcode.to_bytes(1 if opcode < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(owner.startswith("Chain+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(raw), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            observed.append((entry, name))
    wanted = []
    for route in routes:
        if route[0] == "Inline":
            wanted.append(("Chain::Inline", "Direct"))
            continue
        start = "Chain::" + route[0]
        wanted += [(start, "Consume"), (start, "Produce")]
        opened = False
        for command in route[1:]:
            entry = "Chain::" + command
            if command in ("Supply", "Fail", "Cancel"):
                wanted.append((entry, "Produce"))
                if opened:
                    wanted.append((entry, "Consume"))
            elif command != "Poll":
                opened |= command == "Open"
                wanted.append((entry, "Consume"))
    require(observed == wanted, f"Incorrect dispatch order or count {observed}")


def check_run(folder, prefix, hosts, items, methods, routes, errors):
    path = folder / (prefix + ".tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in items), encoding="ascii")
    expected = [f"PASS Chain::{r[1]} 5" for r in items if r[1] not in errors]
    expected.append(f"NovaCLR priority methods={len(items)} rows={len(items)*5} exceptions=0")
    diagnostics = []
    for name, (target, token, offset, status, reason) in errors.items():
        for x in INPUTS:
            diagnostics += [f"Chain::{name} input={x} expected=0 actual=-2147483648 status={status}",
                            f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Chain.{target}]"]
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
    block = ["Chain", "Block", *(["0"] * 5)]
    token, before = methods["Block"]
    pending = {"Block": ("Block", token, "IL_000D", 5, "pending task cannot block the current invocation")}
    start = sum(len(route) + 3 for route in ROUTES[:3])
    group = items[start:start + len(ROUTES[3]) + 3]
    check_run(folder, "pending", hosts, group[:3] + [block] + group[3:], methods, ROUTES[3:4], pending)

    original = (folder / DLL).read_bytes()
    public = folder / "public"
    public.mkdir()
    image = bytearray(original)
    image[private_field(original, saved)] = 6
    (public / DLL).write_bytes(image)
    body = methods["Begin"][1]
    calls = [body[i+1:i+5] for i in range(len(body) - 4) if body[i] == 0x28 and body[i+4] == 6]
    require(len(calls) == 3, "Expected Reset, Consume and Snapshot")
    failed = {"Begin": ("Consume", calls[1][::-1].hex().upper(), "IL_0000", 5,
                        "unsupported TypeDef layout or hierarchy")}
    check_run(public, "public", hosts, [["Chain", "Begin", *(["0"] * 5)]], methods, [], failed)

    # Reuse Roslyn's actual initobj operand, but direct it at the readonly
    # static value instead of the private MoveNext field.
    readonly = folder / "readonly"
    readonly.mkdir()
    consume = methods["Consume"][1]
    marker = b"\x7c" + bytes.fromhex(saved[1])[::-1] + b"\xfe\x15"
    require(consume.count(marker) == 1 and before[0] == 0x7f and original.count(before) == 1,
            "Missing field clear or static address")
    at = consume.index(marker) + 5
    after = before[:5] + consume[at:at+6] + bytes(len(before) - 13) + b"\x02\x2a"
    (readonly / DLL).write_bytes(original.replace(before, after))
    denied = {"Block": ("Block", token, "IL_0005", 3, "expected a writable value slot")}
    check_run(readonly, "readonly", hosts, [block], methods, [], denied)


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
