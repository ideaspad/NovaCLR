"""TASK-025. Compare C# 14 managed function pointers against Microsoft .NET 10."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
VERSION = "10.0.14"
EXPECTED = {
    "Control": 42, "Readonly": 56, "Write": 520, "Location": 36, "Update": 4,
    "Aliased": 271, "Viewed": 13, "Narrow": 255 * 97 - 125, "Unsigned": 65532,
    "Vector": 17, "Relay": 45, "Factory": 33, "PassReadonly": 34, "PassOutput": 260,
    "ChooseBoth": 35 - 18, "MergeBoth": 0, "Boolean": 6, "WideRead": 203, "WideWrite": 7,
    "Signed": -256, "UnsignedWide": 16, "NativeRead": -5, "NativeWrite": 83, "Recover": 19,
    "Directions": 7 + 13 + 6, "ReadReturn": -25, "RefReturn": 79,
    "ManyValues": 127 - 64, "ManyCallbacks": 3 + 6, "LastDirection": 30 - 61,
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def run(folder, *args):
    result = subprocess.run(args, cwd=folder, capture_output=True, timeout=180)
    if result.returncode or result.stderr:
        raise RuntimeError(f"{args[0]} exited {result.returncode}\n{result.stdout!r}\n{result.stderr!r}")
    return result.stdout


def compiler(folder):
    dotnet = Path(shutil.which("dotnet")).resolve()
    sdk = run(folder, dotnet, "--version").decode().strip()
    if not sdk.startswith("10.0."):
        raise ValueError(f"Expected SDK 10.0, got {sdk}")
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    paths = sorted(refs.glob("*.dll"))
    if not paths:
        raise ValueError(f"No reference assemblies in {refs}")
    rsp = folder / "refs.rsp"
    rsp.write_text("".join(f'-r:"{path}"\n' for path in paths), encoding="utf-8")
    csc = [dotnet, dotnet.parent / "sdk" / sdk / "Roslyn/bincore/csc.dll", "-noconfig",
           "-nostdlib", "-nologo", "-deterministic", "-warnaserror", "-utf8output",
           "-preferreduilang:en-US", "-langversion:14", "@" + str(rsp)]
    run(folder, *csc, "-target:exe", "-optimize+", "-out:Oracle.dll", HERE / "Oracle.cs")
    runtime = {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": VERSION}}
    (folder / "Oracle.runtimeconfig.json").write_text(
        json.dumps({"runtimeOptions": runtime}), encoding="utf-8")
    return csc, sdk


def boundaries():
    # Force the first two-byte parameter count, many callback parameters,
    # and the top bit of the directed-reference mask without a generated file in Git.
    def params(t, count):
        return ", ".join(f"{t} p{i}" for i in range(count))

    def args(count):
        return ", ".join(str(i) for i in range(count))

    callback = "delegate* managed<int, int>"
    return f"""public static unsafe partial class Language14
{{
    private static int Difference({params('int', 128)}) => p127 - p64;
    public static int ManyValues()
    {{
        delegate* managed<{'int, ' * 128}int> f = &Difference;
        return f({args(128)});
    }}
    private static int RunMany({params(callback, 128)}) => p0(2) + p127(5);
    public static int ManyCallbacks() => RunMany({', '.join(['&Increment'] * 128)});
    private static int Last({params('int', 31)}, in int last) => p30 - last;
    public static int LastDirection()
    {{
        int x = 61;
        delegate* managed<{'int, ' * 31}in int, int> f = &Last;
        return f({args(31)}, in x);
    }}
}}
"""


def reference(folder, csc, config):
    options = ["-optimize+"] if config == "Release" else ["-optimize-", "-debug:portable"]
    (folder / "Boundaries.cs").write_text(boundaries(), encoding="utf-8")
    run(folder, *csc, "-target:library", "-unsafe", *options, "-out:Pointers.dll",
        HERE / "Pointers.cs", "Boundaries.cs")
    data = run(folder, csc[0], "--fx-version", VERSION, folder.parent / "Oracle.dll")
    (folder / "oracle.json").write_bytes(data)
    info = json.loads(data)
    if (info["results"] != EXPECTED or info["runtime"] != VERSION
            or info["sha256"] != digest(folder / "Pointers.dll")):
        raise ValueError(f"Unexpected reference {info['results']}")
    return info


def invoke(folder, host, image, entries):
    data = run(folder, host, image, *entries)
    (folder / (image.stem + ".tsv")).write_bytes(data)
    rows = [line.split("\t") for line in data.decode("utf-8").splitlines()]
    if [row[0] for row in rows] != entries or any(len(row) != 5 for row in rows):
        raise ValueError(f"Unexpected output for {image.name}: {rows}")
    return rows


def success(name):
    return [name, "invoke", "0", str(EXPECTED[name]), ""]


def token(value):
    return struct.pack("<I", value)


def payload(record):
    return bytes.fromhex(record["hex"])


def edit(image, record, old, new):
    data = payload(record)
    if data.count(old) != 1 or len(old) != len(new):
        raise ValueError(f"Expected a unique {old.hex()} in {data.hex()}")
    start = record["offset"] + data.index(old)
    if image[start:start + len(old)] != old:
        raise ValueError(f"Wrong blob offset {start}")
    image[start:start + len(old)] = new


def variants(info, source):
    methods = info["methods"]
    signatures = info["signatures"]

    def named(name):
        value = info["types"]["System." + name]
        if value >= 128:
            raise ValueError("Fixture requires one-byte TypeDefOrRef")
        return bytes([value])

    def site(name, blob):
        matches = [(int(k), record) for k, record in signatures.items() if payload(record) == blob]
        (key, record), = matches
        ins = b"\x29" + token(key)
        if ins not in payload(methods[name]["il"]):
            raise ValueError(f"No expected calli in {name}")
        return ins, record

    def target(name):
        return b"\xfe\x06" + token(methods[name]["token"])

    def replace_locals(data, method, old, new):
        record = signatures[str(methods[method]["locals"])]
        before = payload(record)
        if b"\x1b" + old not in before:
            raise ValueError(f"No expected FNPTR in {method} locals")
        edit(data, record, before, before.replace(b"\x1b" + old, b"\x1b" + new))

    in_ref = b"\x1f" + named("Runtime.InteropServices.InAttribute") + b"\x10\x08"
    out_ref = b"\x1f" + named("Runtime.InteropServices.OutAttribute") + b"\x10\x08"
    loc_ref = b"\x20" + named("Runtime.CompilerServices.RequiresLocationAttribute") + b"\x10\x08"
    unary = b"\0\1\x08"
    read, write, location = (unary + item for item in (in_ref, out_ref, loc_ref))
    read_op, read_site = site("Readonly", read)
    write_op, write_site = site("Write", write)
    alias_op, _ = site("Aliased", b"\0\1\x10\x08\x10\x08")
    _, location_site = site("Location", location)
    signed_op, _ = site("Signed", b"\0\1\x0a\x0a")
    unsigned_op, _ = site("UnsignedWide", b"\0\1\x0b\x0b")
    narrow = b"\0\3\x08\5\6\3"
    site("Narrow", narrow)
    _, returned_site = site("Viewed", b"\0\1" + in_ref + in_ref)

    # Exercise a two-byte compressed count and the last directed parameter.
    site("ManyValues", b"\0\x80\x80" + b"\x08" * 129)
    _, last_site = site("LastDirection", b"\0\x20" + b"\x08" * 32 + in_ref)
    _, native_site = site("NativeRead", b"\0\1\x18" + in_ref[:-1] + b"\x18")
    callbacks = methods["ManyCallbacks"]["il"]
    calls = payload(callbacks)
    inc = target("Increment")
    if calls.count(inc) != 128:
        raise ValueError("Expected 128 callback arguments")
    offset = calls.rindex(inc)
    image = bytearray(source)
    edit(image, callbacks, calls, calls[:offset] + target("Read") + calls[offset + len(inc):])
    yield "last-callback", "ManyCallbacks", image, 3, "function pointer signature mismatch"

    # Same carrier width, different storage type, direction, or return modifier.
    for label, entry, record, old, new in (
            ("in-to-out", "Readonly", read_site, read, write),
            ("last-direction", "LastDirection", last_site, in_ref, out_ref),
            ("native-element", "NativeRead", native_site, b"\x10\x18", b"\x10\x0a"),
            ("out-to-in", "Write", write_site, write, read),
            ("location-to-in", "Location", location_site, location, read),
            ("signedness", "Signed", methods["Signed"]["il"], signed_op, unsigned_op),
            ("return-access", "Viewed", returned_site, in_ref + in_ref, out_ref + in_ref)):
        image = bytearray(source)
        edit(image, record, old, new)
        if label == "return-access":
            yield label, entry, image, 5, "unsupported static managed calli signature"
        else:
            yield label, entry, image, 3, "calli signature mismatch"

    # Roslyn interns identical StandAloneSig and MethodDef blobs. Edit the
    # distinct FNPTR local instead of silently changing both declarations.
    image = bytearray(source)
    replace_locals(image, "Narrow", narrow, narrow.replace(b"\x05", b"\x04"))
    yield "byte-sign", "Narrow", image, 3, "function pointer signature mismatch"

    # Updating both inline encodings still cannot override Param or attributes.
    for label, entry, record, old, new in (
            ("target-direction", "Readonly", read_site, read, write),
            ("target-location", "Location", location_site, location, read)):
        image = bytearray(source)
        edit(image, record, old, new)
        replace_locals(image, entry, old, new)
        yield label, entry, image, 3, "function pointer signature mismatch"

    for label, entry, method, old, new in (
            ("parameter", "Relay", "Relay", "Increment", "Read"),
            ("factory", "Factory", "Select", "Increment", "Read"),
            ("merge", "MergeBoth", "Merged", "Multiply", "Borrow")):
        image = bytearray(source)
        edit(image, methods[method]["il"], target(old), target(new))
        yield label, entry, image, 3, "function pointer signature mismatch"

    # All three signatures agree here. The actual borrowed address must still
    # be readable / writable at this instruction, including a ref readonly result.
    for label, entry, method, old, new, reason in (
            ("readonly-write", "PassReadonly", "ReadThrough", "Read", "Assign", "invalid calli reference access"),
            ("readonly-return", "ReadReturn", "ThroughReturn", "Multiply", "Assign", "invalid calli reference access"),
            ("out-read", "PassOutput", "AssignThrough", "Assign", "Read", "read from unassigned out parameter")):
        image = bytearray(source)
        first, second = (read, write) if old != "Assign" else (write, read)
        a, b = (read_op, write_op) if old != "Assign" else (write_op, read_op)
        replace_locals(image, method, first, second)
        edit(image, methods[method]["il"], target(old), target(new))
        edit(image, methods[method]["il"], a, b)
        yield label, entry, image, 3, reason

    image = bytearray(source)
    record = methods["Expose"]["il"]
    # ldarga.s step / ldftn Alias / calli / ret would return a frame address.
    rewritten = b"\x0f\x02" + target("Alias") + alias_op + b"\x2a"
    edit(image, record, payload(record), rewritten.ljust(len(payload(record)), b"\0"))
    yield "escape", "RefReturn", image, 3, "escaping frame or readonly address"

    image = bytearray(source)
    parameter, = methods["Read"]["parameters"]
    p = parameter["offset"]
    if parameter["index"] != 1 or parameter["flags"] != 1 or image[p:p + 2] != b"\1\0":
        raise ValueError("Expected Param.In")
    image[p] = 0
    yield "stale-marker", "Readonly", image, 5, "unsupported managed reference parameter contract"

    for label, replacement, status, reason in (
            ("unknown-modifier", named("Object"), 5, "unsupported static managed calli signature"),
            ("bad-index", b"\x03", 3, "invalid TypeDefOrRef in specification")):
        image = bytearray(source)
        edit(image, read_site, in_ref, b"\x1f" + replacement + b"\x10\x08")
        yield label, "Readonly", image, status, reason


def location(info, label, entry, row, reason):
    owners = {"readonly-write": "ReadThrough", "readonly-return": "ThroughReturn",
              "out-read": "AssignThrough", "factory": "Select", "merge": "Merged",
              "escape": "Expose", "stale-marker": "Read"}
    method = info["methods"][owners.get(label, entry)]
    prefix = f"invoke: 0x{method['token']:08X} IL_"
    if not row.startswith(prefix):
        return False
    raw, _, diagnostic = row[len(prefix):].partition(": ")
    if len(raw) != 4 or not diagnostic.startswith(reason + " ["):
        return False
    offset = int(raw, 16)
    if label == "escape":
        return offset == 13  # ldarga.s + ldftn + calli
    il = payload(method["il"])
    if offset >= len(il):
        return False
    if label in {"last-direction", "native-element", "in-to-out", "out-to-in", "location-to-in", "signedness", "return-access",
                 "readonly-write", "readonly-return", "out-read", "unknown-modifier", "bad-index"}:
        return il[offset] == 0x29 and il[offset + 4] == 0x11
    if label in {"parameter", "last-callback"}:
        return il[offset] == 0x28
    if label == "factory":
        return il[offset] == 0x2a
    return True


def check(folder, host, info):
    image = folder / "Pointers.dll"
    rows = invoke(folder, host, image, list(EXPECTED))
    expected = [success(name) for name in EXPECTED]
    if rows != expected:
        raise ValueError(f"Unexpected native results {[r for r in rows if r not in expected]}")
    rejected = {}
    errors = []
    for label, name, data, status, reason in variants(info, image.read_bytes()):
        copy = folder / (label + ".dll")
        copy.write_bytes(data)
        failure, recovery = invoke(folder, host, copy, [name, "Control"])
        if (failure[1:4] != ["invoke", str(status), ""] or recovery != success("Control")
                or not location(info, label, name, failure[4], reason)):
            errors.append((label, failure, recovery))
        rejected[label] = {"sha256": digest(copy), "status": failure[2], "diagnostic": failure[4]}
    if errors:
        raise ValueError(f"Unexpected rejection or recovery {errors}")
    if digest(image) != info["sha256"]:
        raise ValueError("Compiler output changed")
    print(folder.name, "passed", len(rows), "rejected", len(rejected), "recovered", len(rejected), flush=True)
    return {"mvid": info["mvid"], "sha256": info["sha256"], "architecture": info["architecture"],
            "passed": len(rows), "recovered": len(rejected), "rejections": rejected}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--new-run", action="store_true")
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=args.new_run)
    if args.new_run:
        root = Path(tempfile.mkdtemp(prefix="pointers-", dir=root))
    print("TASK-025 pointer evidence", root, flush=True)
    host = Path(shutil.copy2(args.host.resolve(strict=True), root))
    csc, sdk = compiler(root)
    summary = {"host_sha256": digest(host), "executor": "NovaCLR C ABI v1 interpreter", "sdk": sdk,
               "reference": "Microsoft .NET " + VERSION, "language": "C# 14"}
    for config in ("Release", "Debug"):
        stage = root / config
        stage.mkdir()
        info = reference(stage, csc, config)
        summary[config] = check(stage, host, info)
    if summary["Release"]["mvid"] == summary["Debug"]["mvid"] or digest(host) != summary["host_sha256"]:
        raise ValueError("Duplicate build or changed native host")
    (root / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
