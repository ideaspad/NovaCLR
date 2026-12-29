"""Audit reflective literal reads and missing-storage controls separately from direct calls."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import evidence
from assign import PACK_VERSION, SDK, digest, require, write_csv
import preflight
import priority
import protected

HERE = Path(__file__).resolve().parent
PROBE = priority.FIXTURE / "literal_access"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
MODULES = {"reflection": "LiteralAccess", "loads": "LiteralLoads"}
FILES = ("cases.tsv", "sites.tsv", "raw.tsv", "oracle.out", "native.out", "plain.out")


def sources():
    return {name: digest(PROBE / name) for name in
            ("fields.tsv", "Program.cs", "Generator.csproj", "verify.py", "accept.py")}


def artifacts(folder):
    return {f"{part}/{file}": digest(folder / part / file)
            for part, module in MODULES.items() for file in (*FILES, module + ".dll")}


def capture(native, plain, out):
    out.mkdir(parents=True)
    traced, control = out / "compat_priority.exe", out / "priority_plain.exe"
    shutil.copyfile(native, traced)
    shutil.copyfile(plain, control)
    require(digest(traced) != digest(control), "duplicate literal host")
    before = sources()
    (out / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    run = out / "run"
    with (out / "run.log").open("xb") as log:
        subprocess.run([sys.executable, "-B", PROBE / "verify.py", "--native", traced,
                        "--plain", control, "--output", run], cwd=out, stdout=log,
                       stderr=subprocess.STDOUT, timeout=480, check=True)
    require(before == sources(), "literal sources changed during replay")
    record = {"sdk": SDK, "runtime": PACK_VERSION, "sources": before, "files": artifacts(run),
              "native": digest(traced), "plain": digest(control), "log": digest(out / "run.log")}
    (out / "capture.json").write_text(json.dumps(record, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8", newline="\n")


def inspect(folder):
    with tempfile.TemporaryDirectory(prefix="novaclr-fields-") as tmp:
        work = Path(tmp)
        for path in (HERE / "LiteralFields.cs", HERE.parent / "surface/Signatures.cs",
                     HERE.parent / "surface/Surface.csproj"):
            shutil.copyfile(path, work / path.name)
        (work / "global.json").write_text(
            json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
        (work / "NuGet.Config").write_text(
            "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
        protected.invoke(work, "build", "Surface.csproj", "-m:1", "-c", "Release", "-o", "out",
                         "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
        refs, _, _ = protected.inputs(protected.default_pack())
        lines = protected.invoke(work, "exec", "--fx-version", PACK_VERSION, work / "out/Surface.dll",
                                 refs, *(folder / part / (module + ".dll") for part, module in MODULES.items()))
        return list(map(json.loads, lines.splitlines()))


def read_lines(path):
    return path.read_text(encoding="ascii").splitlines()


def site(caller, offset, opcode, token, entry, method):
    return f"{caller}\tIL_{offset:04X}\t{opcode}\t{token}\t{entry}\t{0x06000000 + method:08X}"


def cases(folder):
    rows = {}
    for line in read_lines(folder / "cases.tsv"):
        owner, method, *values = line.split("\t")
        key = owner + "::" + method
        require(key not in rows and len(values) == len(INPUTS), "invalid case set")
        rows[key] = tuple(map(int, values))
    return rows


def expected_sites(index, member):
    rid = index * 2 + 1
    user = f"LiteralAccess::R{index:02}"
    load = f"LiteralLoads::Load{index:02}"
    wrapper = f"LiteralLoads::F{index:02}"
    reflection = [site(user, offset, op, f"{0x0A000000 + m:08X}", user, rid)
                  for offset, op, m in ((5, "28", 1), (15, "6F", 2), (20, "6F", 3))]
    loads = [site(wrapper, 1, "28", f"{0x06000000 + rid:08X}", wrapper, rid + 1),
             site(load, 0, "7E", member, wrapper, rid)]
    return reflection, loads


def check_runs(folder, decoded):
    require(len(decoded) == 46, "incomplete field inventory")
    for part in MODULES:
        path = folder / part
        rows = cases(path)
        declared = read_lines(path / "sites.tsv")
        raw = read_lines(path / "raw.tsv")
        actual = {}
        for line in raw:
            row = line.split("\t")
            require(len(row) == 6 and row[4] in rows, "invalid literal trace")
            actual.setdefault(row[4], []).append(line)
        require(len(rows) == (48 if part == "reflection" else 46) and
                len(declared) == (142 if part == "reflection" else 92) and
                len(set(declared)) == len(declared) and
                Counter(raw) == Counter({r: 5 for r in declared}), "incomplete literal replay")
        for i, field in enumerate(decoded):
            reflection, loads = expected_sites(i, field["member"])
            expected = reflection if part == "reflection" else loads
            entry = expected[0].split("\t")[4]
            value = field["value"] if part == "reflection" else 1
            require(rows.get(entry) == tuple(value ^ x for x in INPUTS), "wrong literal result")
            require(actual.get(entry) == expected * len(INPUTS), "literal call sequence changed")
        if part == "reflection":
            for name, value in (("LocalRaw", 73), ("Control", 0)):
                require(rows.get("LiteralAccess::" + name) == tuple(value ^ x for x in INPUTS),
                        "invalid positive control")


def key(row):
    return tuple(row[k] for k in evidence.KEY)


def check_remainder(path, direct, verified):
    # csv.DictReader returns [] for both a missing header and a valid empty
    # result. Read the header explicitly before accepting a zero-row report.
    header = ["task", "specialty", "scope", "evidence", *evidence.KEY]
    public_fields = {key(r): r["task"] for r in direct
                     if r["scope"] == "public" and r["kind"] == "field"}
    require(len({key(r) for r in direct}) == len(direct), "duplicate direct gap")
    require(len(verified) == 46 and all(public_fields.get(k) == task for k, task in verified.items()),
            "literal missing from direct gaps")
    expected = [[r[k] for k in header] for r in direct if key(r) not in verified]
    with path.open(encoding="utf-8", newline="") as stream:
        rows = csv.reader(stream, strict=True)
        require(next(rows, None) == header, "invalid remainder header")
        require(list(rows) == expected, "incorrect literal remainder")
    return len(expected)


def audit(replay, gate, surface, out):
    info = json.loads((replay / "capture.json").read_bytes())
    main, _ = priority.archived()
    folder = replay / "run"
    require(info["sdk"] == SDK and info["runtime"] == PACK_VERSION and
            info["sources"] == sources() and info["files"] == artifacts(folder) and
            info["log"] == digest(replay / "run.log"), "literal replay drift")
    for label, binary in (("native", "compat_priority.exe"), ("plain", "priority_plain.exe")):
        require(info[label] == main[label + "_sha256"] == digest(replay / binary), "different host")
    decoded = inspect(folder)
    check_runs(folder, decoded)
    public, _ = evidence.inventory(surface / "surface.jsonl", False)
    report = json.loads((gate / "summary.json").read_bytes())
    require(report["evidence_sha256"] == digest(evidence.CONTRACT / "evidence.csv") and
            report["missing_members_sha256"] == digest(gate / "members.csv"), "different direct index")
    direct = preflight.read_rows(gate / "TASK-024-033.csv")
    require(len(direct) == len({key(r) for r in direct}) == report["priority_without_managed_index"]
            and direct == [r for r in preflight.read_rows(gate / "members.csv")
                           if "TASK-024" <= r["task"] <= "TASK-033"], "inconsistent priority worklist")
    expected = {key(r) for r in direct if r["scope"] == "public" and r["kind"] == "field"
                and public[key(r)][3] & 0x40}
    declared = [line.split("\t") for line in read_lines(PROBE / "fields.tsv")]
    matched, counts = set(), Counter()
    records = []
    for i, (field, row) in enumerate(zip(decoded, declared, strict=True)):
        k = field["identity"], field["type"], "field", field["name"], field["signature"]
        require(k in expected and k not in matched and public[k][3] == 0x8056 and
                row == [public[k][0], k[0], k[1], k[3], k[4]], "constant identity mismatch")
        matched.add(k)
        counts[row[0]] += 1
        rid = 0x06000001 + 2 * i
        records.append([row[0], *k, field["token"], field["value"], f"LiteralAccess::R{i:02}",
                        f"{rid:08X}", "IL_0014", "0A000003", 5, f"LiteralLoads::F{i:02}",
                        f"{rid+1:08X}", f"LiteralLoads::Load{i:02}", f"{rid:08X}", "IL_0000",
                        field["member"], "System.MissingFieldException", 5])
    require(matched == expected and counts == {"TASK-024": 18, "TASK-032": 11, "TASK-033": 17},
            "incomplete literal observations")
    remaining = [r for r in direct if key(r) not in matched]
    out.mkdir(parents=True)
    write_csv(out / "literal-fields.csv",
              ["task", *evidence.KEY, "field_def", "value", "reflection", "read_method",
               "read_site", "read_member", "reads", "entry", "entry_method", "load", "load_method",
               "load_site", "load_member", "exception", "caught"], records)
    write_csv(out / "remaining.csv", list(direct[0]), [list(r.values()) for r in remaining])
    verified = {key(r): r["task"] for r in preflight.read_rows(out / "literal-fields.csv")}
    require(set(verified) == matched, "literal output identity mismatch")
    other_count = check_remainder(out / "remaining.csv", direct, verified)
    summary = {
        "scope": "reflection reads and missing-storage controls only",
        "direct_priority_gaps": len(direct), "verified_literals": len(matched), "by_task": dict(counts),
        "other_priority_gaps": other_count, "direct_credit": 0,
        "reflection_inputs": 230, "caught_load_inputs": 230,
        "preflight_sha256": digest(gate / "summary.json"), "capture": info,
        "fields_sha256": digest(out / "literal-fields.csv"), "remaining_sha256": digest(out / "remaining.csv"),
    }
    (out / "summary.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8", newline="\n")
    print(f"Direct gaps {len(direct)}, verified literals {len(matched)}, remaining {len(remaining)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, options in (("capture", ("native", "plain", "out")),
                          ("audit", ("replay", "gate", "surface", "out"))):
        sub = commands.add_parser(name)
        for arg in options:
            sub.add_argument("--" + arg, type=Path, required=True)
    args = vars(parser.parse_args())
    action = capture if args.pop("command") == "capture" else audit
    try:
        action(**{k: v.resolve() for k, v in args.items()})
    except (OSError, KeyError, ValueError, TypeError, subprocess.SubprocessError) as exc:
        sys.exit(f"Literal evidence rejected: {exc}")
