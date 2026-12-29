"""Check local generic field/property scopes against .NET 10 and reject two malformed metadata variants."""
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
    "Local", "Multi", "InheritedField", "InheritedProperty", "StaticMembers", "Unique",
    "Members", "Identities", "Simple", "Control", "ParentChain", "Rebound", "SameWidth",
    "NamedArgument", "Details", "Indirect", "VectorArgument", "DeclaringMetadata", "VectorMember",
    "VectorParent", "Healthy",
)
INVALID = {
    "WrongSlot": ("Local", "IL_0030", "invalid reflected declaring variable"),
    "Cycle": ("InheritedField", "IL_0000", "cyclic inheritance"),
}


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def run(work, log, *command, code=0):
    environment = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(command, cwd=work, env=environment, capture_output=True,
                            encoding="utf-8", errors="replace", timeout=300)
    text = result.stdout + result.stderr
    (work / log).write_text(text, encoding="utf-8")
    require(result.returncode == code, f"{command} exited {result.returncode}\n{text}")
    return result.stdout.splitlines(), result.stderr


def reference(work):
    run(work, "build.log", "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "-m:1", "--nologo", "-p:NuGetAudit=false")
    folder = work / "bin/Oracle/release"
    shutil.copyfile(folder / "MemberScopes.dll", work / "MemberScopes.dll")
    rows, version = run(work, "reference.log", "dotnet", "--fx-version", "10.0.14", folder / "Oracle.dll")
    require(version.strip() == "10.0.14", f"Unexpected reference runtime {version}")
    require([line.split("\t")[:2] for line in rows] == [["MemberScopes", name] for name in ENTRIES],
            f"Missing entry or unexpected execution order {rows}")
    require(all(len(row.split("\t")) == len(INPUTS) + 2 for row in rows), "Missing reference results")
    (work / "cases.tsv").write_text("\n".join(rows) + "\n", encoding="ascii")
    return rows


def trace(path, mode, rejected):
    events = []
    calls = Counter()
    entries = set()
    pending = None
    for row in path.read_text(encoding="ascii").splitlines():
        caller, offset, opcode, target, entry, token = row.split("\t")
        require(caller == entry and entry.startswith("MemberScopes::") and token.startswith("06"), row)
        name = entry.removeprefix("MemberScopes::")
        if int(opcode, 16) > 0xffff:
            require(pending == (caller, offset, token),
                    f"Unpaired audit event {row}")
            pending = None
            continue
        require(pending is None, f"Missing audit event at {pending}")
        if mode == "audit" and target.startswith("0A"):
            pending = caller, offset, token
        if rejected:
            require(name in (rejected, "Healthy"), row)
        if name == rejected:
            require(rejected != "InheritedField" and int(offset[3:], 16) <= 0x30,
                    f"Invalid input continued to execute {row}")
        events.append(row)
        entries.add(name)
        if opcode == "28" and target.startswith("06"):
            calls[name] += 1
    require(pending is None, f"Missing audit event at {pending}")
    wanted = set(ENTRIES) if not rejected else {"Healthy"} | ({"Local"} if rejected == "Local" else set())
    require(entries == wanted, f"Unexpected entries {entries}")
    require(calls["Healthy"] == 10, "Expected two Mix calls per healthy invocation")
    if rejected:
        require(calls[rejected] == 0, "Invalid input reached the result accumulator")
    else:
        require(all(calls[key] >= len(INPUTS) and calls[key] % len(INPUTS) == 0 for key in ENTRIES),
                f"Incomplete user IL trace {calls}")
    return events


def exercise(work, hosts, rows, image):
    records = dict(zip(ENTRIES, rows, strict=True))
    rejected = None
    cases = work / "cases.tsv"
    positive = ENTRIES
    if image in INVALID:
        rejected, site, reason = INVALID[image]
        cases = work / f"{image}.tsv"
        cases.write_text(records[rejected] + "\n" + records["Healthy"] + "\n", encoding="ascii")
        positive = ("Healthy",)
        original = (work / "MemberScopes.dll").read_bytes()
        changed = (work / f"{image}.dll").read_bytes()
        require(len(changed) == len(original) and sum(x != y for x, y in zip(original, changed)) == 1,
                f"Expected exactly one changed metadata byte in {image}")
    count = len(positive) + int(bool(rejected))
    expected = [f"PASS MemberScopes::{name} {len(INPUTS)}" for name in positive]
    expected.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    traces = {}
    for mode, host in hosts.items():
        raw = work / f"{image}-{mode}-raw.tsv"
        args = [] if mode == "plain" else [raw.name]
        lines, errors = run(work, f"{image}-{mode}.log", host, image + ".dll", cases.name, *args,
                            code=int(bool(rejected)))
        require(lines == expected, f"Unexpected {mode} {image} results {lines}\n{errors}")
        if rejected:
            details = errors.splitlines()
            require(len(details) == 2 * len(INPUTS), errors)
            for position, value in enumerate(INPUTS):
                reference_value = records[rejected].split("\t")[position + 2]
                label = f"MemberScopes::{rejected} input={value} expected={reference_value}"
                suffix = f" {site}: {reason} [MemberScopes.dll!MemberScopes.{rejected}]"
                require(details[2 * position] == label + " actual=-2147483648 status=3" and
                        details[2 * position + 1].endswith(suffix), errors)
        else:
            require(not errors, errors)
        if mode != "plain":
            traces[mode] = trace(raw, mode, rejected)
    if "audit" in traces:
        require(traces["trace"] == traces["audit"], f"Instrumented host mismatch in {image}")


def verify(work, hosts):
    rows = reference(work)
    for image in ("MemberScopes", *INVALID):
        exercise(work, hosts, rows, image)
    print(f"{len(hosts)} hosts each passed {len(ENTRIES) * len(INPUTS)} comparisons, "
          f"{len(INVALID) * len(INPUTS)} rejections and {len(INVALID) * len(INPUTS)} recoveries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path, help="New directory to retain images, reference and traces")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(strict=True), "trace": args.native.resolve(strict=True)}
    if args.audit:
        hosts["audit"] = args.audit.resolve(strict=True)
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-member-scopes-"))
    try:
        verify(folder, hosts)
    except BaseException:
        print("Retained inputs", folder)
        raise
    if not args.output:
        shutil.rmtree(folder)
