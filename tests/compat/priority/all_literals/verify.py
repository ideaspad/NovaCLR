"""Compare all public literal declarations with .NET 10.0.14, retaining partial results."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SURFACE = runpy.run_path(str(HERE.parents[3] / "tools/compat/surface/run.py"))
INVENTORY = "6a2e6fe3b897e762c93bd67517ee41b645e1f4057d344e38833fa96d488bd8d7"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(out, label, *args, host=False):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=out, env=env, capture_output=True, timeout=300)
    (out / (label + ".out")).write_bytes(result.stdout)
    (out / (label + ".err")).write_bytes(result.stderr)
    if not host and (result.returncode != 0 or result.stderr):
        raise RuntimeError(f"unexpected {label} output, see {out}")
    return result


def prepare(out, pack):
    refs, _, _ = SURFACE["inputs"](pack.resolve())
    for source in ("Generator.csproj", "Inventory.cs", "Emitter.cs", "Program.cs"):
        shutil.copyfile(HERE / source, out / source)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SURFACE["SDK"], "rollForward": "disable"}}))
    (out / "NuGet.Config").write_text("<configuration><packageSources><clear /></packageSources></configuration>")
    run(out, "build", "dotnet", "build", "Generator.csproj", "-c", "Release", "--nologo", "-o", "app",
        "--configfile", "NuGet.Config", "-m:1", "-p:NuGetAudit=false")
    run(out, "reference", "dotnet", "--fx-version", SURFACE["VERSION"], "app/Generator.dll", refs)
    data = (out / "inventory.tsv").read_bytes().replace(b"\r\n", b"\n")
    rows = [row.split("\t") for row in data.decode("utf-8").splitlines()]
    if hashlib.sha256(data).hexdigest() != INVENTORY or len({tuple(r[:3]) for r in rows}) != 5577:
        raise ValueError("reference inventory changed")
    return rows


def call_sites(il, primitive):
    # Decode instruction boundaries. Operand bytes can also contain 28 or 6F.
    calls = []
    at = 0
    while at < len(il):
        op = il[at]
        start = at
        at += 1
        if op in (0x28, 0x6F):
            token = int.from_bytes(il[at:at + 4], "little")
            if token >> 24 != 10:
                raise ValueError("expected a MemberRef")
            calls.append((start, op, token & 0xffffff))
            at += 4
        elif op in (0xD0, 0x72, 0x74, 0xA5, 0x20):
            at += 4
        elif op == 0x1F:
            at += 1
        elif op == 0x21:
            at += 8
        elif op == 0xFE and il[at] == 1:
            at += 1
        elif op not in (0x02, 0x2A, 0x60, 0x61, 0x62) and not 0x14 <= op <= 0x1E:
            raise ValueError(f"unexpected opcode {op:02X} at {start}")
    expected = []
    for member in (3, 4, 5, 6, 7, 7, 8, 8):
        expected.extend([1, 2, member])
        if member < 7:
            continue
        if expected.count(member) == 2:
            if primitive != "NullReference":
                expected.extend([9, 1, 10])
        elif primitive in ("String", "Single", "Double"):
            expected.append({"String": 11, "Single": 12, "Double": 13}[primitive])
    if at != len(il) or il[-3:] != b"\x02\x61\x2a" or [(op, rid) for _, op, rid in calls] != [
            (0x6F if 2 <= rid <= 9 else 0x28, rid) for rid in expected]:
        raise ValueError("unexpected reflection or identity calls")
    return calls


def vectors(batch, rows, oracle):
    cases, traces = [], {}
    for i, (row, line) in enumerate(zip(rows, oracle, strict=True)):
        method, token, body, *values = line.split("\t")
        if method != f"F{i:03}" or token != f"{0x06000001 + i:08X}" or list(map(int, values)) != [
                x ^ 255 for x in INPUTS]:
            raise ValueError(f"reference failed at {batch} {method}")
        cases.append("\t".join([batch, method, *values]))
        entry = f"{batch}::{method}"
        calls = call_sites(bytes.fromhex(body), row[3])
        traces[entry] = [f"{entry}\tIL_{at:04X}\t{op:02X}\t0A{rid:06X}\t{entry}\t{token}"
                         for at, op, rid in calls] * len(INPUTS)
    return ("\n".join(cases) + "\n").encode("ascii"), traces


def execute(out, hosts, batch, rows, loads):
    dll = out / (batch + ".dll")
    oracle = out / (batch + ".oracle.tsv")
    image = digest(dll)
    cases, traces = vectors(batch, rows, oracle.read_text(encoding="ascii").splitlines())
    vector = out / (batch + ".tsv")
    vector.write_bytes(cases)
    raw = out / (batch + ".raw.tsv")
    passed = {}
    for label, host in hosts.items():
        result = run(out, batch + "." + label, host, *loads, dll.name, vector.name,
                     *([raw.name] if label == "native" else []), host=True)
        output = result.stdout.decode().splitlines()
        accepted = {entry for entry in traces if f"PASS {entry} 5" in output}
        expected = [f"PASS {entry} 5" for entry in traces if entry in accepted]
        exceptions = sum(b" status=6" in line for line in result.stderr.splitlines())
        expected.append(f"NovaCLR priority methods={len(rows)} rows={5 * len(rows)} exceptions={exceptions}")
        incomplete = len(accepted) != len(rows)
        if (result.returncode != int(incomplete) or bool(result.stderr) != incomplete or output != expected or
                digest(dll) != image or vector.read_bytes() != cases):
            raise ValueError(f"unexpected {batch} {label} host protocol or input change")
        passed[label] = accepted
    actual = raw.read_text(encoding="ascii").splitlines()
    if any(line.partition("\t")[0] not in traces for line in actual):
        raise ValueError(f"unknown entry in {batch} trace")
    if [line for line in actual if line.partition("\t")[0] in passed["native"]] != [
            line for entry, expected in traces.items() if entry in passed["native"] for line in expected]:
        raise ValueError(f"unexpected successful trace in {batch}")
    failures = []
    for entry, row in zip(traces, rows, strict=True):
        failed = [label for label in hosts if entry not in passed[label]]
        if failed:
            failures.append("\t".join([entry, ",".join(failed), *row]))
    return failures, {**{label: len(items) for label, items in passed.items()}, "trace_rows": len(actual),
                      "verified_trace_rows": sum(len(traces[name]) for name in passed["native"]),
                      "dll": image, "oracle": digest(oracle), "trace": digest(raw)}


def verify(args):
    hosts = {"native": args.native.resolve(strict=True), "plain": args.plain.resolve(strict=True)}
    hashes = {name: digest(host) for name, host in hosts.items()}
    if len(set(hashes.values())) != 2:
        raise ValueError("expected distinct traced and control hosts")
    out = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="all-literals-"))
    if args.output:
        out.mkdir(parents=True)
    print("Evidence", out, flush=True)
    # A full scan can span a rebuild. Keep each run bound to a single pair.
    for label, source in hosts.items():
        local = out / (label + ".exe")
        shutil.copyfile(source, local)
        if digest(local) != hashes[label]:
            raise ValueError("host changed during capture")
        hosts[label] = local
    framework = runpy.run_path(str(HERE.parent / "literals/verify.py"))["framework"]
    dependencies = framework(args.runtime)
    loads = [part for image in dependencies for part in ("--load", image)]
    inventory = prepare(out, args.pack or SURFACE["default_pack"]())
    report = {"fields": len(inventory), "reference_runtime": SURFACE["VERSION"], "sdk": SURFACE["SDK"],
              "pack_sha256": SURFACE["PACK_HASH"], "inventory_sha256_lf": INVENTORY, "hosts": hashes,
              "dependencies": {p.name: digest(p) for p in dependencies},
              "primitive_counts": Counter(row[3] for row in inventory),
              "enum_fields": sum(bool(row[4]) for row in inventory),
              "foreign_enum_fields": sum(bool(row[4]) and row[4] != row[1] for row in inventory),
              "direct_credits_added": 0, "batches": {}}
    missing = []
    for index, start in enumerate(range(0, len(inventory), 96)):
        batch = f"Fields{index:03}"
        subset = inventory[start:start + 96]
        # Only floating-point reflection batches call the managed BitConverter wrappers.
        floating = any(row[3] in ("Single", "Double") for row in subset)
        failed, stats = execute(out, hosts, batch, subset, loads if floating else [])
        missing.extend(failed)
        report["batches"][batch] = stats
        print(batch, "passed", len(subset) - len(failed), "of", len(subset), flush=True)
    report["verified_fields"] = len(inventory) - len(missing)
    report["invocations_per_host"] = len(inventory) * len(INPUTS)
    report["verified_trace_rows"] = sum(batch["verified_trace_rows"] for batch in report["batches"].values())
    (out / "missing.tsv").write_text("".join(line + "\n" for line in missing), encoding="utf-8")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("Verified fields", report["verified_fields"], "missing", len(missing), flush=True)
    if missing:
        raise SystemExit(1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "plain"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--runtime", type=Path, help="directory with pinned .NET 10.0.14 implementation DLLs")
    parser.add_argument("--pack", type=Path, help="Microsoft.NETCore.App.Ref/10.0.14")
    parser.add_argument("--output", type=Path, help="new directory to retain evidence")
    verify(parser.parse_args())
