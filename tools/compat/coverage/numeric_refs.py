"""Check numeric operator and Object override MemberRefs in a deterministic CLI assembly."""

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from assign import PACK_VERSION, SDK, digest, require
from protected import invoke
import priority
import replay


MODULE = "NumericRefs"
SUITE = "numeric_refs"
LABEL = "compat_priority_numeric_refs"
COUNT = 29
ENTRIES = 41
ARCHIVE = priority.ARCHIVE / "numeric-refs.json"
SOURCE = priority.ARCHIVE / SUITE
RUNTIME = "System.Runtime"
NUMERICS = "System.Runtime.Numerics"
COMPARER = "System.Numerics.TotalOrderIeee754Comparer`1"
IDENTITY = ", Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"


def inputs():
    return {"oracle": replay.source_digest("coverage/" + SUITE),
            "consumer": digest(priority.FIXTURE / "consumer.c")}


def reference(folder):
    return {name: digest(folder / name) for name in ("NumericRefs.dll", "cases.tsv")}


def prepare(folder):
    folder.mkdir()
    (folder / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    (folder / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    for name in ("Oracle.csproj", "Program.cs"):
        shutil.copyfile(SOURCE / name, folder / name)
    invoke(folder, "build", "Oracle.csproj", "-m:1", "-c", "Release", "-o", "out",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", folder / "NuGet.Config")
    result = invoke(folder, "exec", "--fx-version", PACK_VERSION, folder / "out/Oracle.dll")
    require(result.strip() == PACK_VERSION, "wrong numeric reference runtime")
    entries = []
    for line in (folder / "cases.tsv").read_text(encoding="utf-8").splitlines():
        owner, name, *values = line.split("\t")
        require(len(values) == priority.SAMPLES and all(-(2**31) <= int(v) < 2**31 for v in values),
                "invalid numeric oracle")
        entries.append(owner + "::" + name)
    require(entries == sorted({row["entry"] for row in EXPECTED}), "incomplete numeric reference")
    return reference(folder)


def layout():
    # Check each wrapper independently of the emitted metadata. Constructors,
    # conversions, length getters and repeated hashes remain visible in the
    # trace even though the index receives only one site per declaration.
    rows, targets = [], set()
    wrappers = 0

    def wrapper(name):
        nonlocal wrappers
        wrappers += 1
        caller = "DirectNumericCases::" + name

        def call(offset, member, owner, method, signature, target=False):
            assembly = NUMERICS if owner in ("System.Numerics.BigInteger", "System.Numerics.Complex") else RUNTIME
            inst = f"valuetype [System.Runtime]{COMPARER}<Double>" if owner == COMPARER else ""
            binding = priority.binding(assembly + IDENTITY, owner, method, signature, inst)
            row = dict(entry=caller, caller=caller, method=f"06{wrappers:06X}", token=f"0A{member:06X}",
                       opcode="6F" if method == "get_Length" else "28", site=f"IL_{offset:04X}", binding=binding)
            rows.append(row)
            if target:
                targets.add((row["method"], row["site"]))
        return call

    ops = ("Equality", "Inequality", "LessThan", "LessThanOrEqual", "GreaterThan", "GreaterThanOrEqual")
    for kind, first, offset in (("Single", 1, 7), ("Double", 7, 11)):
        for token, op in enumerate(ops, first):
            for case in ("Zero", "NaN"):
                call = wrapper(kind + op + case)
                call(offset, token, "System." + kind, "op_" + op,
                     f"cc=00 arity=0 required=2 ({kind},{kind})->Boolean", True)

    signatures = {"GetHashCode": "cc=20 arity=0 required=0 ()->Int32",
                  "ToString": "cc=20 arity=0 required=0 ()->String",
                  "Equals": "cc=20 arity=0 required=1 (Object)->Boolean"}
    for kind, token in (("Half", 13), ("Int128", 19), ("UInt128", 23), ("BigInteger", 27), ("Complex", 31)):
        half = kind == "Half"
        assembly = NUMERICS if kind in ("BigInteger", "Complex") else RUNTIME
        owner = ("System.Numerics." if assembly == NUMERICS else "System.") + kind
        source = "Single" if half else "UInt32" if kind == "UInt128" else "Int32"
        for op, sig in signatures.items():
            call = wrapper(kind + op)
            call(2 if half else 1, token, owner, "op_Explicit" if half else "op_Implicit",
                 f"cc=00 arity=0 required=1 ({source})->valuetype [{assembly}]{owner}")
            offset = 10 if half else 9
            member = {"GetHashCode": 1, "ToString": 2 if half else 3, "Equals": 3 if half else 2}[op]
            call(offset + (6 if op == "Equals" else 0), token + member, owner, op, sig, True)
            if op == "ToString":
                call(offset + 5, 17 if half else 18, "System.String", "get_Length", signatures["GetHashCode"])
            elif op == "GetHashCode" and not half:
                call(offset + 7, token + 1, owner, op, sig)
    call = wrapper("TotalOrderGetHashCode")
    call(10, 35, COMPARER, "GetHashCode", signatures["GetHashCode"], True)
    call(17, 35, COMPARER, "GetHashCode", signatures["GetHashCode"])
    call = wrapper("TotalOrderEquals")
    call(16, 36, COMPARER, "Equals", signatures["Equals"], True)
    require(wrappers == len(targets) == ENTRIES and len(rows) == 66, "bad numeric layout")
    return sorted(rows, key=lambda r: (r["entry"], r["site"])), targets


EXPECTED, TARGETS = layout()


def is_target(row):
    return (row["method"], row["site"]) in TARGETS


def check_rows(rows):
    priority.check_trace(rows, {r["entry"] for r in EXPECTED})
    require(rows == EXPECTED, "numeric caller, token, site or binding drift")
    grouped = defaultdict(list)
    for row in rows:
        grouped[row["entry"]].append("\t".join(row[k] for k in priority.TRACE) + "\n")
    raw = hashlib.sha256()
    for entry in sorted(grouped):
        raw.update("".join(grouped[entry]).encode("ascii") * priority.SAMPLES)
    require(len({r["binding"] for r in rows if is_target(r)}) == COUNT, "wrong numeric declaration count")
    return raw.hexdigest()


def archived(path=ARCHIVE):
    data = json.loads(path.read_bytes())
    require(data["sdk"] == SDK and data["runtime"] == PACK_VERSION and data["inputs"] == inputs(),
            "numeric source or runtime drift")
    require(set(data["reference"]) == {"NumericRefs.dll", "cases.tsv"}, "numeric reference files")
    for stamp in (data["native"], data["plain"], *data["reference"].values()):
        require(re.fullmatch("[0-9a-f]{64}", stamp) and stamp != "0"*64, "invalid numeric digest")
    require(data["native"] != data["plain"] and data["raw"] == check_rows(data["sites"]),
            "numeric host or raw trace mismatch")
    return data


def bindings(path=ARCHIVE):
    return priority.bindings(r for r in archived(path)["sites"] if is_target(r))


def select(calls, rows):
    selected, stamps = priority.join(calls, rows, {r["entry"] for r in EXPECTED})
    bound = [dict(zip((*priority.TRACE, "binding"), row, strict=True)) for row in stamps]
    check_rows(bound)
    targets = {}
    for call in selected:
        if is_target(call):
            key = tuple(call[k] for k in ("identity", "type", "name", "signature", "instantiation"))
            targets.setdefault(key, dict(call, suite=SUITE))
    require(len(targets) == COUNT, "wrong numeric target set")
    return list(targets.values()), bound


def rebuild(work, reader, path=ARCHIVE):
    data = archived(path)
    folder = work / SUITE / "priority"
    folder.parent.mkdir()
    require(prepare(folder) == data["reference"], "numeric module or oracle changed")
    lines = invoke(work, "exec", "--fx-version", PACK_VERSION, reader, folder / "NumericRefs.dll")
    calls = [r for r in map(json.loads, lines.splitlines()) if r["suite"] == "priority"]
    return select(calls, data["sites"])[0]


def capture(native, plain, out):
    out.mkdir(parents=True)
    folder = out / "priority"
    prior = inputs()
    files = prepare(folder)
    traced, control = out / "compat_priority.exe", out / "priority_plain.exe"
    shutil.copyfile(native, traced)
    shutil.copyfile(plain, control)
    require(digest(traced) != digest(control), "same numeric host twice")
    expected = [f"PASS {entry} {priority.SAMPLES}" for entry in sorted({r["entry"] for r in EXPECTED})]
    expected.append(f"NovaCLR priority methods={ENTRIES} rows={ENTRIES * priority.SAMPLES} exceptions=0")
    for host, args in ((traced, ["raw.tsv"]), (control, [])):
        result = subprocess.run([host, "NumericRefs.dll", "cases.tsv", *args], cwd=folder,
                                capture_output=True, timeout=240)
        (out / (host.stem + ".log")).write_bytes(result.stdout + result.stderr)
        require(not result.returncode and not result.stderr and result.stdout.decode().splitlines() == expected,
                f"numeric host failed: {host}")
    raw = folder / "raw.tsv"
    rows = [dict(zip(priority.TRACE, line.split("\t"), strict=True))
            for line in sorted(set(raw.read_text(encoding="ascii").splitlines()))]
    calls = priority.inspect(folder / "NumericRefs.dll", out / "reader")
    _, bound = select(calls, rows)
    require(files == reference(folder) and prior == inputs(), "numeric input changed during capture")
    data = {"sdk": SDK, "runtime": PACK_VERSION, "inputs": prior, "reference": files,
            "native": digest(traced), "plain": digest(control), "raw": digest(raw), "sites": bound}
    target = out / ARCHIVE.name
    target.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n", encoding="utf-8", newline="\n")
    archived(target)
    print("NumericRefs.dll SHA256", files["NumericRefs.dll"])
    print(expected[-1], "numeric declarations", COUNT)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        capture(options.native.resolve(strict=True), options.plain.resolve(strict=True), options.output.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="numericrefs-") as tmp:
            capture(options.native.resolve(strict=True), options.plain.resolve(strict=True), Path(tmp) / "run")
