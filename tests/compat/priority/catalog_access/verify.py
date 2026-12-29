"""Exercise every .NET 10 catalog literal via managed reflection and a caught ldsfld."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
CATALOG = HERE.parents[3] / "src/vm/typed/literal_catalog.inc"
SHA = "d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434"
INPUTS = (0, 1, -1, -2**31, 2**31 - 1)


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inventory():
    data = CATALOG.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() == SHA, "unexpected catalog, review changes before replay")
    text = data.decode("ascii")
    assemblies = re.findall(r'^    "([^"]+), Flags=0",$', text, re.M)
    types = re.findall(r'^    \{(\d+), "([^"]+)", LiteralKind::(\w+), (\d+), (\d+)\},$', text, re.M)
    values = re.findall(r'^    \{"([^"]+)", 0x([a-f0-9]{8})u\},$', text, re.M)
    require((len(assemblies), len(types), len(values)) == (61, 502, 3997), "catalog dimensions")
    groups = {}
    identifier = 0
    previous = None
    for index, owner, kind, offset, count in types:
        require(identifier == int(offset) and kind in {"Character", "Int32Enum"}, "catalog offsets")
        for name, bits in values[identifier:identifier + int(count)]:
            if index != previous or len(groups[batch]) >= 64:
                batch = f"Catalog{len(groups):03d}"
                groups[batch] = []
                previous = index
            groups[batch].append((batch, f"{identifier:04d}", assemblies[int(index)], owner, name, kind, bits))
            identifier += 1
    require(identifier == len(values), "incomplete inventory")
    return groups


def lines(rows):
    return ("\n".join(rows) + "\n").encode("ascii")


def run(directory, label, *command):
    proc = subprocess.run(command, cwd=directory, capture_output=True, timeout=240)
    (directory / (label + ".out")).write_bytes(proc.stdout)
    (directory / (label + ".err")).write_bytes(proc.stderr)
    return proc


def prepare(out):
    out.mkdir(parents=True)
    groups = inventory()
    fields = lines("\t".join(row) for batch in groups.values() for row in batch)
    (out / "fields.tsv").write_bytes(fields)
    build = run(out, "build", "dotnet", "build", HERE / "Generator.csproj", "--artifacts-path", out,
                "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    build.check_returncode()
    oracle = run(out, "oracle", "dotnet", "--fx-version", "10.0.14", "bin/Generator/release/Generator.dll")
    oracle.check_returncode()
    require(oracle.stdout.decode().splitlines() == ["10.0.14 3997"], "unexpected reference version or count")
    require((out / "fields.tsv").read_bytes() == fields, "reference inventory changed")
    return groups

def plan(batch, fields, output):
    records = {}
    for line in output.splitlines():
        method, token, body, *values = line.split("\t")
        require(method not in records and len(values) == 5, "duplicate or incomplete reference")
        records[method] = (int(token, 16), bytes.fromhex(body), values)
    passed = []
    sites = []
    trace = []
    cases = []
    missing = []
    for i, (_, index, _, _, _, kind, bits) in enumerate(fields):
        if not any(prefix + index in records for prefix in "RLF"):
            missing.append(index)
            continue
        r, load, catch = (records.pop(prefix + index) for prefix in "RLF")
        token = 0x06000001 + 3 * i
        field = 0x0A000004 + i
        require((r[0], load[0], catch[0]) == (token, token + 1, token + 2), "MethodDef order changed")
        value = int(bits, 16)
        if value >= 2**31:
            value -= 2**32
        primitive = 0x01000006 if kind == "Character" else 0x01000005
        il = r[1]
        require(len(il) == 33 and il[0] == 0xd0 and il[4] == 1 and il[10] == 0x72 and il[14] == 0x70
                and il[5:10] == bytes.fromhex("280100000A") and il[15:26] == bytes.fromhex("6F0200000A6F0300000AA5")
                and il[26:] == primitive.to_bytes(4, "little") + bytes.fromhex("02612A")
                and r[2] == [str(value ^ x) for x in INPUTS], "unexpected reflection IL or result")
        require(load[1] == b"\x7e" + field.to_bytes(4, "little") + bytes.fromhex("02612A")
                and load[2] == ["MissingFieldException"] * 5, "expected real missing field load")
        expected = b"\x02\x28" + (token + 1).to_bytes(4, "little") + bytes.fromhex("26160ADE0526170ADE000602612A")
        require(catch[1] == expected and catch[2] == [str(1 ^ x) for x in INPUTS], "wrong catch site")
        for mode, values in (("R", r[2]), ("F", catch[2])):
            name = mode + index
            entry = f"{batch}::{name}"
            cases.append("\t".join([batch, name, *values]))
            passed.append(f"PASS {entry} 5")
            if mode == "R":
                calls = [f"{entry}\tIL_{at:04X}\t{op}\t{ref:08X}\t{entry}\t{token:08X}"
                         for at, op, ref in ((5, "28", 0x0A000001), (15, "6F", 0x0A000002), (20, "6F", 0x0A000003))]
            else:
                calls = [f"{entry}\tIL_0001\t28\t{token + 1:08X}\t{entry}\t{token + 2:08X}",
                         f"{batch}::L{index}\tIL_0000\t7E\t{field:08X}\t{entry}\t{token + 1:08X}"]
            sites.extend(calls)
            trace.extend(calls * len(INPUTS))
    require(not records, "unexpected reference methods")
    return cases, passed, sites, trace, missing


def execute(args):
    hosts = {key: getattr(args, key).resolve(strict=True) for key in ("plain", "native")}
    hashes = {key: digest(path) for key, path in hosts.items()}
    require(len(set(hashes.values())) == 2, "use distinct plain and traced hosts")
    out = args.output.resolve()
    print(f"Evidence {out}", flush=True)
    groups = prepare(out)
    failures = []
    counts = {key: Counter() for key in ("reference", "native", "plain")}
    report = {"runtime": "10.0.14", "catalog": SHA, "hosts": hashes, "counts": counts, "batches": {}}
    for batch, fields in groups.items():
        folder = out / batch
        oracle = folder / "oracle.tsv"
        dll = folder / (batch + ".dll")
        if not oracle.exists() or not dll.exists():
            failures.extend((batch, row[1], "reference", "assembly") for row in fields)
            continue
        cases, passed, sites, trace, missing = plan(batch, fields, oracle.read_text(encoding="ascii"))
        failures.extend((batch, index, "reference", "oracle") for index in missing)
        if not cases:
            continue
        counts["reference"].update(reflection=len(cases)//2, uncaught=len(cases)//2, caught=len(cases)//2)
        (folder / "cases.tsv").write_bytes(lines(cases))
        (folder / "sites.tsv").write_bytes(lines(sites))
        files = {p.name: digest(p) for p in (dll, oracle, folder / "cases.tsv", folder / "sites.tsv")}
        final = f"NovaCLR priority methods={len(cases)} rows={5 * len(cases)} exceptions=0"
        for label, host in hosts.items():
            options = ["raw.tsv"] if label == "native" else []
            result = run(folder, label, host, dll.name, "cases.tsv", *options)
            actual = result.stdout.decode("ascii", "replace").splitlines()
            entries = Counter(actual)
            for expected in passed:
                name = expected.split("::")[1].split()[0]
                if entries[expected] == 1:
                    counts[label]["reflection" if name.startswith("R") else "caught"] += 1
                else:
                    failures.append((batch, name[1:], label, name[0]))
            if result.returncode or result.stderr or actual != [*passed, final]:
                failures.append((batch, "*", label, "diagnostics"))
            for name, sha in files.items():
                require(digest(folder / name) == sha, f"input changed after {label}: {batch}/{name}")
            for suffix in (".out", ".err"):
                files[label + suffix] = digest(folder / (label + suffix))
        path = folder / "raw.tsv"
        raw = path.read_text(encoding="ascii").splitlines() if path.exists() else []
        if raw != trace:
            # Retain field identities even when just one entry drops a site.
            failures.append((batch, "*", "native", "trace"))
            expected_rows, actual_rows = Counter(trace), Counter(raw)
            for line in sorted(set(expected_rows) | set(actual_rows)):
                if expected_rows[line] != actual_rows[line]:
                    cells = line.split("\t")
                    if len(cells) == 6 and re.fullmatch(batch + r"::[RF]\d{4}", cells[4]):
                        failures.append((batch, cells[4][-4:], "native", "site_" + cells[1]))
        else:
            counts["native"]["trace_rows"] += len(trace)
        if path.exists():
            files[path.name] = digest(path)
        report["batches"][batch] = files
        if len(report["batches"]) % 10 == 0:
            print(f"Checked {len(report['batches'])}/{len(groups)} batches, issues={len(failures)}", flush=True)
    if (out / "reference-errors.tsv").stat().st_size or (out / "oracle.err").stat().st_size:
        failures.append(("*", "*", "reference", "diagnostics"))
    require(all(digest(hosts[label]) == sha for label, sha in hashes.items()), "host changed during replay")
    (out / "failures.tsv").write_bytes(b"".join(lines(["\t".join(row)]) for row in failures))
    report["issues"] = len(failures)
    report["files"] = {name: digest(out / name) for name in
                       ("fields.tsv", "reference-errors.tsv", "failures.tsv", "oracle.out", "oracle.err")}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="ascii")
    print(json.dumps(counts))
    if failures:
        raise SystemExit(f"{len(failures)} discrepancies; see failures.tsv and batch diagnostics")
    require(counts["native"]["trace_rows"] == 3997 * 25 and
            all(counts[key]["reflection"] == counts[key]["caught"] == 3997 for key in counts),
            "incomplete positive replay")
    print("PASS 3997 fields, 39970 rows per host, 99925 trace rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "plain"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--output", type=Path, help="fresh evidence directory, retained on failure")
    options = parser.parse_args()
    if options.output is None:
        options.output = Path(tempfile.mkdtemp(prefix="novaclr-catalog-")) / "run"
    execute(options)
