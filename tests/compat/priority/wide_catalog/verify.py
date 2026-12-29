"""Check the 64-bit reference catalog, reflection and ldsfld on both NovaCLR hosts."""
import argparse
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
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def run(out, label, *command):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(command, cwd=out, env=env, capture_output=True, timeout=240)
    (out / (label + ".out")).write_bytes(result.stdout)
    (out / (label + ".err")).write_bytes(result.stderr)
    if result.returncode or result.stderr:
        raise RuntimeError(f"{label} exited {result.returncode} or emitted diagnostics in {out}")
    return result.stdout.decode("utf-8").splitlines()


def expected_trace(image, name, token):
    entry = f"{image}::{name}"
    end = f"\t{entry}\t{token}"
    if image == "WideLoads":
        index = int(name[1:])
        load = 0x06000001 + 2 * index
        return [f"{entry}\tIL_0001\t28\t{load:08X}" + end,
                f"{image}::Load{index:02}\tIL_0000\t7E\t{0x0A000004 + index:08X}\t{entry}\t{load:08X}"]
    if name == "Control":
        return [entry + "\tIL_0000\t7E\t0A000049" + end]
    return [entry + row + end for row in ("\tIL_0005\t28\t0A000001", "\tIL_000F\t6F\t0A000002",
                                           "\tIL_0014\t6F\t0A000003")]


def cases(image, oracle, fields):
    caught = image == "WideLoads"
    names = [f"{prefix}{i:02}" for i in range(69) for prefix in ("F" if caught else "LH")]
    if not caught:
        names += ["LocalRaw", "Control"]
    trace, rows, passed = [], [], []
    for n, (name, line) in enumerate(zip(names, oracle, strict=True), 1):
        method, token, body, *values = line.split("\t")
        if name != method or token != f"{0x06000000 + n * (2 if caught else 1):08X}":
            raise ValueError(f"method identity changed at {name}")
        if caught:
            word = 1  # only the caller's MissingFieldException handler stores one
        elif name in ("LocalRaw", "Control"):
            word = 73 if name == "LocalRaw" else 0
        else:
            il = bytes.fromhex(body)
            suffix = (b"\x1f\x20\x64" if name.startswith("H") else b"") + b"\x69\x02\x61\x2a"
            if il[:30:5] != b"\xd0\x28\x72\x6f\x6f\xa5" or il[30:] != suffix:
                raise ValueError(f"expected genuine reflection and unbox.any at {name}")
            bits = int(fields[int(name[1:])][4])
            word = (bits >> (32 if name.startswith("H") else 0)) & 0xffffffff
            if word >= 2**31:
                word -= 2**32
        if [int(v) for v in values] != [word ^ x for x in INPUTS]:
            raise ValueError(f".NET does not match the reference metadata at {name}")
        rows.append("\t".join([image, name, *values]))
        passed.append(f"PASS {image}::{name} 5")
        trace.extend(expected_trace(image, name, token) * 5)
    passed.append(f"NovaCLR priority methods={len(names)} rows={5 * len(names)} exceptions=0")
    return ("\n".join(rows) + "\n").encode("ascii"), passed, trace


def verify(args):
    out = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="wide-catalog-"))
    if args.output:
        out.mkdir(parents=True)
    print(f"Evidence directory {out}", flush=True)
    refs, _, _ = SURFACE["inputs"]((args.pack or SURFACE["default_pack"]()).resolve())
    hosts = {"native": args.native.resolve(strict=True), "plain": args.plain.resolve(strict=True)}
    if hosts["native"].samefile(hosts["plain"]):
        raise ValueError("Expected two distinct hosts")
    for name in ("WideCatalog.csproj", "Program.cs", "ReferenceFields.cs"):
        shutil.copyfile(HERE / name, out / name)
    (out / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SURFACE["SDK"], "rollForward": "disable"}}),
                                     encoding="utf-8")
    run(out, "build", "dotnet", "build", "WideCatalog.csproj", "-c", "Release", "--nologo",
        "-o", "app", "--configfile", "NuGet.Config", "-m:1", "-p:NuGetAudit=false")
    dotnet = ["dotnet", "--fx-version", SURFACE["VERSION"], "app/WideCatalog.dll"]
    run(out, "manifest", *dotnet, "--manifest", refs, "expected.tsv")
    manifest = out / "expected.tsv"
    fields = [row.split("\t") for row in manifest.read_text(encoding="utf-8").splitlines()]
    if len(fields) != 69 or len({tuple(row[:3]) for row in fields}) != 69:
        raise ValueError("Expected 69 unique literal fields")
    report = {"sdk": SURFACE["SDK"], "runtime": SURFACE["VERSION"], "pack_sha256": SURFACE["PACK_HASH"],
              "fields": len(fields), "direct_credits_added": 0,
              "hosts": {label: digest(host) for label, host in hosts.items()}}
    for image in ("WideAccess", "WideLoads"):
        options = ["--caught"] if image == "WideLoads" else []
        oracle = run(out, image + "-oracle", *dotnet, manifest, *options)
        data, expected, trace = cases(image, oracle, fields)
        dll, vector = out / (image + ".dll"), out / (image + ".tsv")
        before = digest(dll)
        vector.write_bytes(data)
        raw = out / (image + "-trace.tsv")
        for label, host in hosts.items():
            extra = [raw.name] if label == "native" else []
            actual = run(out, image + "-" + label, host, dll.name, vector.name, *extra)
            if actual != expected or digest(dll) != before or data != vector.read_bytes():
                raise ValueError(f"unexpected {image} results or input changes on {label}")
        if raw.read_text(encoding="ascii").splitlines() != trace:
            raise ValueError(f"unexpected {image} execution trace")
        report[image] = {"methods": len(oracle), "rows_per_host": len(oracle) * 5, "trace_rows": len(trace)}
        print(f"{image} PASS both hosts, {len(oracle) * 5} rows each")
    report["artifacts"] = {f.name: digest(f) for f in sorted(out.iterdir()) if f.is_file()}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for label in ("native", "plain"):
        parser.add_argument("--" + label, type=Path, required=True)
    parser.add_argument("--pack", type=Path, help="Microsoft.NETCore.App.Ref/10.0.14 directory")
    parser.add_argument("--output", type=Path, help="fresh evidence directory")
    verify(parser.parse_args())
