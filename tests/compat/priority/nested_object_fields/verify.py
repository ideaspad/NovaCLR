"""Compare nested object[] slots, copies and weak targets with .NET 10.0.14."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SDK, PATCH = "10.0.403", "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
MASKS = {"Returned": 11, "Copy": 13, "Borrow": 17, "Release": 19,
         "Covariant": 23, "NullThenWrite": 29, "TwoSlots": 31}


def run(work, *args, log, tiered="1", reject=False):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_TieredCompilation=tiered, DOTNET_CLI_TELEMETRY_OPTOUT="1")
    proc = subprocess.run(args, cwd=work, env=env, capture_output=True, timeout=180)
    (work / log).write_bytes(proc.stdout + proc.stderr)
    if proc.returncode != (1 if reject else 0) or (proc.stderr and not reject):
        raise RuntimeError(f"unexpected process result {proc.returncode}, see {work / log}")
    return proc.stdout.decode("utf-8").splitlines(), proc.stderr.decode("utf-8").splitlines()


def prepare(work):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk" / SDK / "Roslyn" / "bincore" / "csc.dll"
    refs = dotnet.parent / "packs" / "Microsoft.NETCore.App.Ref" / PATCH / "ref" / "net10.0"
    libraries = ["System.Runtime", "System.Console", "System.Linq", "System.Reflection",
                 "System.Collections", "System.IO", "System.Runtime.Extensions"]
    dll = work / "NestedFields.dll"
    run(work, dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
        "-optimize+", "-debug-", "-warnaserror+", "-target:exe", f"-out:{dll}",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libraries), HERE / "Cases.cs", HERE / "Program.cs",
        log="compile.log")
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    expected = ["\t".join(["NestedFields", name, *(str(x ^ mask) for x in INPUTS)])
                for name, mask in MASKS.items()]
    for tier in ("0", "1"):
        rows, _ = run(work, dotnet, "--fx-version", PATCH, dll, tiered=tier, log=f"oracle-{tier}.log")
        if rows != expected:
            raise ValueError(f"unexpected .NET observations {rows}")
    table = work / "cases.tsv"
    table.write_text("\n".join(rows) + "\n", encoding="ascii")
    digest = hashlib.sha256(dll.read_bytes()).hexdigest()
    print(f".NET {PATCH} C# 14 rows={len(rows) * len(INPUTS)} SHA256={digest}")
    return dll, table, (work / "sites.txt").read_text(encoding="utf-8-sig").splitlines()


def audit(trace, sites):
    items, collect, _, write, *_ = sites
    hits = Counter()
    for line in trace.read_text(encoding="utf-8").splitlines():
        _, _, op, token, entry, _ = line.split("\t")
        hits[entry, op, token] += 1
    # Count operations on the actual Leaf.Items FieldDef and GC.Collect()
    # MemberRef. Covariant additionally performs a generation-0 collection.
    for name, loads, addresses, stores, collections in (
        ("Returned", 2, 0, 1, 1), ("Copy", 6, 0, 2, 2), ("Borrow", 3, 1, 1, 2),
        ("Release", 2, 0, 2, 2), ("Covariant", 2, 0, 1, 1),
        ("NullThenWrite", 2, 1, 0, 2), ("TwoSlots", 1, 1, 0, 2),
    ):
        entry = f"NestedFields::{name}"
        for op, token, count in (("7B", items, loads), ("7C", items, addresses), ("7D", items, stores),
                                 ("28", collect, collections), ("28", write, addresses)):
            if hits[entry, op, token] != count * len(INPUTS):
                raise ValueError(f"unexpected {entry} opcode {op} token {token} in {trace}")


def rejected_borrows(work, dll, table, sites, hosts):
    _, _, method, write, numbers, single, encoded = sites
    image = dll.read_bytes()
    body = bytes.fromhex(encoded)
    call = b"\x28" + bytes.fromhex(write)[::-1]
    if image.count(body) != 1 or body.count(call) != 1:
        raise ValueError("cannot isolate the Write call in TwoSlots")
    offset = body.index(call)
    at = image.index(body) + offset + 1
    rows = table.read_text(encoding="ascii").splitlines()
    rejected = work / "reject.tsv"
    rejected.write_text(rows[-1] + "\n" + rows[0] + "\n", encoding="ascii")
    expected = ["PASS NestedFields::Returned 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
    for name, target in (("Numbers", numbers), ("Object", single)):
        invalid = work / f"Wrong{name}.dll"
        invalid.write_bytes(image[:at] + bytes.fromhex(target)[::-1] + image[at + 4:])
        for host in hosts:
            label = f"{host.stem}-{name}"
            result, errors = run(work, host, invalid, rejected, log=f"{label}.log", reject=True)
            if result != expected or len(errors) != len(INPUTS) * 2:
                raise ValueError(f"unexpected rejection or failed recovery in {label}")
            for index, value in enumerate(INPUTS):
                mismatch = (f"NestedFields::TwoSlots input={value} expected={value ^ MASKS['TwoSlots']} "
                            "actual=-2147483648 status=3")
                where = f"invoke: 0x{method} IL_{offset:04X}: operand type mismatch "
                if errors[index * 2] != mismatch or not errors[index * 2 + 1].strip().startswith(where):
                    raise ValueError(f"unexpected diagnostic in {label} for {value}")
            print(label, "rejected 5 mismatched borrows and recovered 5 calls")


def verify(work, plain, native):
    dll, table, sites = prepare(work)
    if plain is None:
        return
    if plain.samefile(native):
        raise ValueError("use separate ordinary and trace hosts")
    before = dll.read_bytes(), table.read_bytes()
    trace = work / "trace.tsv"
    expected = [f"PASS NestedFields::{name} {len(INPUTS)}" for name in MASKS]
    expected.append(f"NovaCLR priority methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)} exceptions=0")
    for host, options in ((plain, []), (native, [trace])):
        result, _ = run(work, host, dll, table, *options, log=f"{host.stem}.log")
        if result != expected:
            raise ValueError(f"unexpected response from {host}: {result}")
        print(host.name, result[-1])
    audit(trace, sites)
    rejected_borrows(work, dll, table, sites, (plain, native))
    if before != (dll.read_bytes(), table.read_bytes()):
        raise ValueError("oracle inputs changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path, help="compat_priority trace host")
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="fresh evidence directory")
    args = parser.parse_args()
    if args.reference_only:
        if args.plain or args.native:
            parser.error("--reference-only excludes host paths")
    elif not args.plain or not args.native:
        parser.error("provide --plain and --native, or --reference-only")
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-nested-fields-"))
    try:
        verify(directory, args.plain and args.plain.resolve(strict=True),
               args.native and args.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not args.output:
        shutil.rmtree(directory)
