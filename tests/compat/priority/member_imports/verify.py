"""Compare metadata identities and hidden properties across two registered user libraries."""
import argparse
from collections import Counter
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
ENTRIES = (
    "Inherited", "Direct", "Identity", "Accessors", "Hidden", "Ambiguous", "Flags", "Protection",
    "Order", "Chain", "PlainParent", "Names", "Modules", "Enumerate", "ClosedIdentity", "SeparateNames",
    "SameName", "NamedFields", "Definitions", "Views", "Healthy",
)
IMAGES = ("MemberClient", "Left", "Right")
RECOVERY = ("Accessors", "Healthy")
INVALID = {
    "WrongSlot": ("Inherited", 3, "IL_0025", "invalid imported declaring variable"),
    "WrongVersion": ("Direct", 4, "IL_0007", "assembly: missing identity"),
    "Constrained": ("Hidden", 5, "IL_0007", "generic special constraint failed"),
    "Missing": ("Direct", 5, "IL_0007", "unsupported typed slot"),
}


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def run(work, log, *args, code=0):
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=300,
                            encoding="utf-8", errors="replace")
    text = result.stdout + result.stderr
    (work / log).write_text(text, encoding="utf-8")
    require(result.returncode == code, f"{args} exited {result.returncode}, expected {code}\n{text}")
    return result.stdout.splitlines(), result.stderr.splitlines()


def reference(work):
    run(work, "build.log", "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    folder = work / "bin/Oracle/release"
    for image in IMAGES:
        shutil.copyfile(folder / (image + ".dll"), work / (image + ".dll"))
    rows, version = run(work, "reference.log", "dotnet", "--fx-version", "10.0.14", folder / "Oracle.dll")
    require(version == ["10.0.14"], f"Unexpected reference runtime {version}")
    require([line.split("\t")[:2] for line in rows] == [["MemberImports", key] for key in ENTRIES],
            "Missing reference entry or unexpected execution order")
    require(all(len(line.split("\t")) == len(INPUTS) + 2 for line in rows), "Incomplete reference values")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return rows


def trace(path, mode, accepted, rejected):
    events = []
    calls = Counter()
    entries = set()
    pending = None
    for row in path.read_text(encoding="ascii").splitlines():
        caller, offset, opcode, target, entry, token = row.split("\t")
        require(caller == entry and caller.startswith("MemberImports::") and token.startswith("06"), row)
        name = caller.removeprefix("MemberImports::")
        if int(opcode, 16) > 0xffff:
            require(pending == (caller, offset, token), f"Unpaired audit record {row}")
            pending = None
            continue
        require(pending is None, f"Missing audit event at {pending}")
        if mode == "audit" and target.startswith("0A"):
            pending = caller, offset, token
        if name == rejected:
            require(name == "Inherited" and int(offset[3:], 16) <= int(INVALID["WrongSlot"][2][3:], 16),
                    f"Rejected request continued executing {row}")
        events.append(row)
        entries.add(name)
        if opcode == "28" and target.startswith("06"):
            calls[name] += 1
    require(pending is None, f"Missing audit event at {pending}")
    wanted = set(accepted) | ({"Inherited"} if rejected == "Inherited" else set())
    require(entries == wanted and calls[rejected] == 0, f"Wrong entries or post-rejection calls {entries}")
    require(calls["Healthy"] == 2 * len(INPUTS), f"Missing recovery calls {calls}")
    require(all(calls[k] >= len(INPUTS) and calls[k] % len(INPUTS) == 0 for k in accepted), calls)
    return events


def exercise(work, hosts, rows, sample):
    records = dict(zip(ENTRIES, rows, strict=True))
    cases = work / "cases.tsv"
    accepted = ENTRIES
    rejected = None
    if sample in INVALID:
        rejected, status, site, reason = INVALID[sample]
        cases = work / (sample + ".tsv")
        accepted = RECOVERY
        cases.write_text("".join(records[k] + "\n" for k in (rejected, *accepted)), encoding="ascii")
        if sample != "Missing":
            source = (work / "Left.dll").read_bytes()
            copy = (work / (sample + ".dll")).read_bytes()
            require(len(copy) == len(source) and sum(x != y for x, y in zip(copy, source)) == 1,
                    f"{sample} must change exactly one byte")
    count = len(accepted) + int(bool(rejected))
    expected = [f"PASS MemberImports::{name} {len(INPUTS)}" for name in accepted]
    expected.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    libraries = ("Right",) if sample == "Missing" else (sample, "Right")
    if sample == "Reverse":
        libraries = ("Right", "Left")
    deps = [arg for library in libraries for arg in ("--load", library + ".dll")]
    streams = {}
    for mode, host in hosts.items():
        prefix = f"{sample}-{mode}"
        raw = work / f"{prefix}-raw.tsv"
        args = [] if mode == "plain" else [raw.name]
        lines, errors = run(work, prefix + ".log", host, *deps, "MemberClient.dll", cases.name, *args,
                            code=int(bool(rejected)))
        require(lines == expected, f"Unexpected {prefix} results {lines}\n{errors}")
        if rejected:
            require(len(errors) == 2 * len(INPUTS), errors)
            for i, value in enumerate(INPUTS):
                expected_value = records[rejected].split("\t")[i + 2]
                label = f"MemberImports::{rejected} input={value} expected={expected_value}"
                suffix = f" {site}: {reason} [MemberClient.dll!MemberImports.{rejected}]"
                require(errors[2 * i] == label + f" actual=-2147483648 status={status}" and
                        errors[2 * i + 1].endswith(suffix), errors)
        else:
            require(not errors, errors)
        if mode != "plain":
            streams[mode] = trace(raw, mode, accepted, rejected)
    if "audit" in streams:
        require(streams["trace"] == streams["audit"], f"Trace mismatch for {sample}")
    return streams


def check(work, hosts, rows):
    forward = exercise(work, hosts, rows, "Left")
    reverse = exercise(work, hosts, rows, "Reverse")
    require(forward == reverse, "Load order affected the IL stream")
    for name in INVALID:
        exercise(work, hosts, rows, name)
    print(f"{len(hosts)} hosts each passed {2 * len(ENTRIES) * len(INPUTS)} comparisons, "
          f"{len(INVALID) * len(INPUTS)} rejections and {len(INVALID) * len(INPUTS) * len(RECOVERY)} recoveries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path, help="New directory for images, oracle, raw traces and diagnostics")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(strict=True), "trace": args.native.resolve(strict=True)}
    if args.audit:
        hosts["audit"] = args.audit.resolve(strict=True)
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-member-imports-"))
    try:
        check(folder, hosts, reference(folder))
    except BaseException:
        print("Retained inputs", folder)
        raise
    if not args.output:
        shutil.rmtree(folder)
