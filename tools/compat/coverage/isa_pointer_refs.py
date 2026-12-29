"""Direct null-pointer ISA calls, including AVX2 scale validation with acceleration disabled."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import sys

import isa_refs
import priority
from assign import PACK_VERSION, ROOT, SDK, digest, require

HARDWARE = isa_refs.HARDWARE
sys.path.insert(0, str(HARDWARE))
try:
    import isa_pointer
finally:
    sys.path.pop(0)

SUITE = "isa_pointer_refs"
LABEL = "compat_priority_isa_pointer_refs"
ARCHIVE = priority.ARCHIVE / "isa-pointer-refs.json"
COUNT = 1756
INVENTORY = HARDWARE / "isa_pointer29.csv"
WORKLIST = "c08478c994922799af2825ecdcab44d3174c6becdd951eb2a55e41284f03bb7f"
ARTIFACTS = {
    "image": "8831ff3fb35f279d1ea7fcf7f074fa26573e7211ff706d2b9d8830800ac49ec1",
    "reference": "fda664e4dee3fdd0eeb6aeed5f66d8ac550e0324fe02806201f9a183740753df",
    "members": "80e6faec794b5d398f4c515013fdef100e7709b8d685fcdf2096d288ad2c7af6",
    "calls": "46a79a6fb00a67633c5475714c2960abd36ade8240e11757d5445066b675f2c3",
}
REJECTION = {
    "reject/Isa.dll": "f82de160d9aa1ed7d9730d425c574a65f5e1ec00f92fa314cdaa8bf3188ffb23",
    "reject/plain.err": "3b59f7cb9fb24888e1c8fd78c7d858dfe4a118e029c8b77f26093129ce3e6f1f",
    "reject/traced.err": "3b59f7cb9fb24888e1c8fd78c7d858dfe4a118e029c8b77f26093129ce3e6f1f",
    "reject/raw.tsv": hashlib.sha256(b"").hexdigest(),
}


def inventory():
    data = INVENTORY.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() == WORKLIST, "ISA pointer inventory drift")
    rows = list(csv.DictReader(data.decode("utf8").splitlines()))
    require(len(rows) == COUNT and sum(map(isa_pointer.gather, rows)) == 48, "unexpected Gather count")
    return rows


def inputs():
    files = [INVENTORY, *(HARDWARE / name for name in ("isa_pointer.py", "isa.py", "isa_direct.py", "catalog.py")),
             priority.FIXTURE / "consumer.c", priority.HERE / "Calls.cs",
             priority.HERE.parent / "surface/Surface.csproj", priority.HERE.parent / "surface/Signatures.cs",
             priority.ARCHIVE / "FamilyCases.cs"]
    return {path.relative_to(ROOT).as_posix(): digest(path) for path in files}


def check_record(report):
    require(report["rejections"] == REJECTION, "nonzero pointer rejection mismatch")
    return isa_refs.validate_record(report, inventory(), inputs(), ARTIFACTS, COUNT)


def archived(path=ARCHIVE):
    return check_record(json.loads(path.read_bytes()))


def build(folder):
    rows = inventory()
    isa_pointer.reference(folder, rows)
    artifacts = {"image": digest(folder / "priority/Isa.dll"), "reference": digest(folder / "reference.out"),
                 "members": digest(folder / "members.csv"), "calls": digest(folder / "calls.out")}
    require(artifacts == ARTIFACTS, "ISA pointer probe or SRM drift")
    return rows


def select(declarations, calls, rows):
    isa_refs.check_sites(rows, declarations, count=COUNT, members=ARTIFACTS["members"])
    selected, _ = priority.join(calls, rows, [r["entry"] for r in rows])
    require(len(selected) == COUNT, "missing distinct pointer ISA calls")
    return [dict(row, suite=SUITE) for row in selected]


def rebuild(work, reader, path=ARCHIVE):
    rows = archived(path)
    folder = work / SUITE
    declarations = build(folder)
    # The two ISA DLLs have the same file and method names. Keep the original
    # 7258-method image and the pointer suite in distinct SRM work directories.
    inspect = folder / "inspect"
    inspect.mkdir()
    calls = priority.inspect(folder / "priority/Isa.dll", inspect, reader.resolve())
    return select(declarations, calls, rows)


def capture(output, plain, native):
    sources = inputs()
    hosts = {"plain": digest(plain), "native": digest(native)}
    output.mkdir(parents=True)
    folder = output / SUITE
    declarations = build(folder)
    isa_pointer.collect(folder, declarations, plain, native)
    trace = priority.read_trace(folder / "run/trace.tsv")
    with (folder / "calls.out").open(encoding="utf8") as stream:
        calls = [r for r in map(json.loads, stream) if r["suite"] == "priority"]
    _, stamps = priority.join(calls, trace, [r["entry"] for r in trace])
    rows = [dict(zip((*priority.TRACE, "binding"), stamp, strict=True)) for stamp in stamps]
    select(declarations, calls, rows)
    results = {name: isa_refs.lines_hash((folder / "run" / file).read_text(encoding="ascii").splitlines())
               for name, file in [("plain", "plain.out"), ("traced", "traced.out"), ("raw", "raw.tsv")]}
    require(hosts == {"plain": digest(plain), "native": digest(native)}, "pointer ISA hosts changed")
    report = {"sdk": SDK, "runtime": PACK_VERSION, "reference_environment": {"DOTNET_EnableHWIntrinsic": "0"},
              "inputs": sources, "artifacts": ARTIFACTS, "results": results,
              "rejections": {name: digest(folder / name) for name in REJECTION}, "sites": rows, **hosts}
    check_record(report)
    path = output / ARCHIVE.name
    with path.open("x", encoding="utf8", newline="\n") as stream:
        json.dump(report, stream, sort_keys=True, separators=(",", ":"))
        stream.write("\n")
    archived(path)
    print(f"ISA pointer exception paths verified: {COUNT} direct calls, {priority.SAMPLES * COUNT} inputs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("plain", "native", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    args = parser.parse_args()
    capture(args.out.resolve(), args.plain.resolve(), args.native.resolve())
