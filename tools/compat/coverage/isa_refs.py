"""Index direct ISA calls observed in the software-platform exception suite.

The portable oracle witnesses only the managed exception path. It makes no
claim about acceleration, register contents or arithmetic on a supported ISA.
"""
import argparse
import csv
import hashlib
import io
import json
from pathlib import Path
import re
import sys

import priority
from assign import PACK_VERSION, ROOT, SDK, digest, require

HARDWARE = priority.FIXTURE / "hardware"
sys.path.insert(0, str(HARDWARE))
try:
    import isa_direct
finally:
    sys.path.pop(0)

SUITE = "isa_refs"
LABEL = "compat_priority_isa_refs"
ARCHIVE = priority.ARCHIVE / "isa-refs.json"
COUNT = 7258
IMAGE = "0ee4714cc954d760d8bd75b30f75605ad555213d85e3d40ef9a2582c7df81e12"
CASES = "df3fa3699d5b594640daf4b894b8fe4ccc3e6cce4c63d8d2ac463129afe8715e"
MEMBERS = "009bb2d0b381a412d1de66ea31d7d14eef08d61f0d77aaed080d5644e57b00fb"


def inputs():
    files = [HARDWARE / name for name in ("isa_direct.py", "isa.py", "isa26.csv")]
    files.extend([priority.FIXTURE / "consumer.c", priority.HERE / "Calls.cs",
                  priority.HERE.parent / "surface/Surface.csproj",
                  priority.HERE.parent / "surface/Signatures.cs", priority.ARCHIVE / "FamilyCases.cs"])
    return {path.relative_to(ROOT).as_posix(): digest(path) for path in files}


def artifact_hashes(folder):
    require(digest(folder / isa_direct.IMAGE) == IMAGE and digest(folder / isa_direct.CASES) == CASES
            and digest(folder / "members.csv") == MEMBERS, "ISA image, reference or declaration drift")
    return {"image": IMAGE, "reference": CASES, "members": MEMBERS}


def lines_hash(rows):
    return hashlib.sha256(("\n".join(rows) + "\n").encode("ascii")).hexdigest()


def check_sites(rows, declarations, *, count=COUNT, members=MEMBERS):
    require(len(rows) == len(declarations) == count, "incomplete ISA declarations")
    # Reconstruct the locked SRM table even when only the archive is available.
    # A coherently edited trace and summary cannot move the call to a new site.
    table = io.StringIO()
    fields = ("method_token", "site", "member_ref", "probe")
    keys = [key for key in declarations[0] if key not in fields]
    writer = csv.DictWriter(table, fieldnames=keys + list(fields), lineterminator="\n")
    writer.writeheader()
    sites, seen = [], set()
    for i, (row, member) in enumerate(zip(rows, declarations, strict=True)):
        caller = f"IsaCases::M{i:04d}"
        require(row["caller"] == row["entry"] == caller and row["opcode"] == "28" and
                re.fullmatch("0A[0-9A-F]{6}", row["token"]) and row["token"] not in seen,
                "unexpected ISA MemberRef, opcode or caller")
        seen.add(row["token"])
        if "method_token" in member:
            require((member["method_token"], member["site"], member["member_ref"]) ==
                    (row["method"], row["site"], row["token"]), "ISA call not at decoded site")
        require(row["binding"] == priority.binding(member["assembly_identity"], member["type"],
                                                   member["name"], member["signature"], ""),
                "ISA declaration mismatch")
        writer.writerow(dict(member, method_token=row["method"], site=row["site"],
                             member_ref=row["token"], probe=caller.split("::")[1]))
        sites.append("\t".join(row[k] for k in priority.TRACE))
    require(hashlib.sha256(table.getvalue().encode("utf8")).hexdigest() == members,
            "ISA metadata location changed")
    priority.check_trace(rows, {r["caller"] for r in rows})
    return sites


def check_record(report):
    return validate_record(report, isa_direct.inventory(), inputs(),
                           {"image": IMAGE, "reference": CASES, "members": MEMBERS}, COUNT)


def validate_record(report, inventory, sources, artifacts, count):
    require(report["sdk"] == SDK and report["runtime"] == PACK_VERSION and
            report["reference_environment"] == {"DOTNET_EnableHWIntrinsic": "0"} and
            report["artifacts"] == artifacts and report["inputs"] == sources, "ISA input or environment drift")
    require(report["native"] != report["plain"] and all(
        re.fullmatch("[0-9a-f]{64}", report[k]) and report[k] != "0" * 64 for k in ("native", "plain")),
        "invalid ISA host identities")
    rows = report["sites"]
    trace = check_sites(rows, inventory, count=count, members=artifacts["members"])
    passes = [f'PASS {row["entry"]} 5' for row in rows]
    passes.append(f"NovaCLR priority methods={count} rows={count * priority.SAMPLES} exceptions=0")
    require(report["results"] == {"plain": lines_hash(passes), "traced": lines_hash(passes),
                                  "raw": lines_hash(line for line in trace for _ in range(priority.SAMPLES))},
            "incomplete ISA execution")
    return rows


def archived(path=ARCHIVE):
    return check_record(json.loads(path.read_bytes()))


def select(folder, calls, rows):
    artifact_hashes(folder)
    with (folder / "members.csv").open(encoding="utf8", newline="") as stream:
        check_sites(rows, list(csv.DictReader(stream)))
    selected, _ = priority.join(calls, rows, [r["entry"] for r in rows])
    require(len(selected) == COUNT, "missing distinct ISA calls")
    return [dict(row, suite=SUITE) for row in selected]


def rebuild(work, reader, path=ARCHIVE):
    rows = archived(path)
    folder = work / SUITE
    isa_direct.build(folder)
    calls = priority.inspect(folder / isa_direct.IMAGE, work, reader)
    return select(folder, calls, rows)


def capture(folder, plain, native, output):
    source = inputs()
    hosts = {"plain": digest(plain), "native": digest(native)}
    run = output / "run"
    # Always run the actual hosts. A reference log alone must never produce an archive.
    require(not output.exists(), "ISA output exists")
    isa_direct.collect(folder, run, plain, native)
    trace = priority.read_trace(run / "trace.tsv")
    with (folder / "calls.out").open(encoding="utf8") as stream:
        calls = [r for r in map(json.loads, stream) if r["suite"] == "priority"]
    _, stamps = priority.join(calls, trace, [r["entry"] for r in trace])
    rows = [dict(zip((*priority.TRACE, "binding"), stamp, strict=True)) for stamp in stamps]
    select(folder, calls, rows)
    results = {name: lines_hash((run / file).read_text(encoding="ascii").splitlines())
               for name, file in [("plain", "plain.out"), ("traced", "traced.out"), ("raw", "raw.tsv")]}
    require(hosts == {"plain": digest(plain), "native": digest(native)}, "ISA hosts changed")
    report = {"sdk": SDK, "runtime": PACK_VERSION, "reference_environment": {"DOTNET_EnableHWIntrinsic": "0"},
              "inputs": source, "artifacts": artifact_hashes(folder), "results": results,
              "sites": rows, **hosts}
    check_record(report)
    with (output / ARCHIVE.name).open("x", encoding="utf8", newline="\n") as stream:
        json.dump(report, stream, sort_keys=True, separators=(",", ":"))
        stream.write("\n")
    archived(output / ARCHIVE.name)
    print(f"ISA software exception paths verified: {COUNT} direct calls, {priority.SAMPLES * COUNT} inputs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("folder", "plain", "native", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    args = parser.parse_args()
    capture(args.folder.resolve(), args.plain.resolve(), args.native.resolve(),
            args.out.resolve())
