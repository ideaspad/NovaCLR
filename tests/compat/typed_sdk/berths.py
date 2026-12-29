"""TASK-049/052. Run a synthetic three-assembly tariff on two Windows SDK deliveries.

This fixture measures only the local sample. It gives no third-party product
compatibility evidence. Use trusted inputs and retain their pins independently.
Prepare uses .NET SDK 10.0.403 and Microsoft.NETCore.App 10.0.14 for reference
data. Run compiles the C11 and C++17 clients in an x64 MSVC Developer shell.
Verify checks the original SDK, reference and run evidence without a VM or MSVC.

Use a new directory outside the checkout for each output. In PowerShell, save
the common run and verify options in an array named $inputs.

  python -B berths.py prepare --output $ref
  $inputs = @('--reference', $ref, '--reference-sha256', $refPin,
              '--install', $install, '--library-sha256', $libPin,
              '--archive', $zip, '--archive-sha256', $zipPin,
              '--manifest-sha256', $manifestPin)
  python -B berths.py run @inputs --output $out
  python -B berths.py verify @inputs --report $out --summary-sha256 $reportPin

Keep the printed reference.json and summary.json digests for later use.
Exit codes are 0 for success, 1 for failed evidence and 2 for invalid usage.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import BadZipFile, ZipFile

import orders
from orders import matrix, run, sdk
from prepare_berths import IMAGES, SOURCE, VERSION, prepare, sources


CLIENT = SOURCE / "consumer.c"
HEADER = run.ROOT / "docs/contracts/novaclr.h"
ERRORS = (OSError, ValueError, KeyError, TypeError, RuntimeError, BadZipFile, subprocess.SubprocessError)
SUBJECT = "NovaCLR Windows x64 C ABI v1"
KIND = "synthetic C# 14 fixture"
GROUPS = ("install", "zip")
LANGUAGES = ("c11", "cpp17")


def pinned(path, expected):
    sdk.require(matrix.digest(path) == expected, f"input changed: {path.name}")


def read_record(path, pin):
    raw = path.read_bytes()
    sdk.require(sdk.digest(raw) == pin, f"input changed: {path.name}")
    value = json.loads(raw)
    sdk.require(isinstance(value, dict) and sdk.encode(value) == raw,
                f"expected canonical SDK JSON: {path.name}")
    return value


def read_reference(folder, pin):
    record = read_record(folder / "reference.json", pin)
    sdk.require(record["source_sha256"] == sources() and record["executor"] == "Microsoft .NET"
                and record["runtime"] == orders.RUNTIME and record["sdk"] == VERSION,
                "wrong reference provenance")
    sdk.require(isinstance(record["inputs_sha256"], dict)
                and set(record["inputs_sha256"]) == {*IMAGES, "requests.txt"}, "wrong managed inputs")
    for file, sha in record["inputs_sha256"].items():
        pinned(folder / file, sha)
    oracle = folder / "oracle.tsv"
    pinned(oracle, record["oracle_sha256"])
    rows = [line.split("\t") for line in oracle.read_text("ascii").splitlines()]
    sdk.require(type(record["rows"]) is int and len(rows) == record["rows"] == 30
                and all(len(row) == 3 and re.fullmatch(r"-?\d+ -?\d+ -?\d+", row[0]) for row in rows),
                "incomplete oracle")
    sdk.require([row[0] for row in rows] == (folder / "requests.txt").read_text("ascii").splitlines(),
                "wrong request order")
    sdk.require(rows[2][1] == "System.DivideByZeroException" and rows[4][1] == "System.OverflowException",
                "wrong exception references")
    for index, (request, quote, review) in enumerate(rows):
        numeric = [*request.split(), review]
        if index not in (2, 4):
            numeric.append(quote)
        sdk.require(all(str(int(v)) == v and -(2**31) <= int(v) < 2**31 for v in numeric),
                    "invalid integer in reference")
    return record, rows


def restore_archive(archive, archive_pin, manifest_pin, work):
    # Unlike orders.restored_sdk, consume the exact supplied ZIP bytes. The
    # separately built ordinary installation has its own independent pin.
    pinned(archive, archive_pin)
    restored = work / "restored"
    restored.mkdir()
    names = {*sdk.FILES, "manifest.json"}
    with ZipFile(archive) as package:
        sdk.require(set(package.namelist()) == names and len(package.infolist()) == len(names),
                    "wrong archive inventory")
        for file in sorted(names):
            path = restored / file
            path.parent.mkdir(parents=True, exist_ok=True)
            with package.open(file) as src, path.open("xb") as dst:
                shutil.copyfileobj(src, dst)
    files = orders.export_zip.snapshot(restored, manifest_pin)
    sdk.require(set(files) == names, "expected a format 3 base SDK")
    pinned(archive, archive_pin)
    return restored


QUOTE = "0x06000001 IL_0003"
FRONT = "[HarborDesk.dll!HarborDesk.Terminal.Quote]"
TARIFF = "[BerthTariffs.dll!BerthTariffs.Tariff.Cents]"
ORIGINS = {
    "System.DivideByZeroException": "0x06000002 IL_0008 [DockClock.dll!DockClock.Meter.BlocksOf]",
    "System.OverflowException": "0x06000001 IL_002A " + TARIFF,
}


def compare(stdout, stderr, rows):
    # Locations belong to the pinned C# 14 Release fixture. Check both the
    # application call and its fault origin, including the original MethodDef.
    lines = stdout.decode("ascii").splitlines()
    expected = ["divide-retry\t" + "\t".join(rows[i][1] for i in (0, 1, 3)),
                "overflow-retry\t" + "\t".join(rows[i][1] for i in (3, 5))]
    failures = []
    for index, (_, quote, _) in enumerate(rows):
        if quote in ORIGINS:
            text = f"{QUOTE}: {quote} {FRONT} origin={ORIGINS[quote]}"
            failures.append(text)
            quote = "invoke: " + text
        expected.append(f"quote\t{index}\t{quote}")
    expected.extend(f"review\t{i}\t{r[2]}" for i, r in enumerate(rows))
    sdk.require(len(lines) == len(expected), "unexpected result count")
    for i, (actual, wanted) in enumerate(zip(lines, expected), 1):
        sdk.require(actual == wanted, f"stdout line {i}: got {actual!r}, expected {wanted!r}")
    diagnostics = stderr.decode("ascii").splitlines()
    sdk.require(len(diagnostics) == 8, "wrong diagnostic count")
    for i, (label, location, method) in enumerate((
            ("without-tariff", QUOTE, FRONT),
            ("without-clock", "0x06000001 IL_0010", TARIFF))):
        scalar, batch = diagnostics[i * 2:i * 2 + 2]
        prefix = "missing-scalar\tinvoke: "
        sdk.require(scalar.startswith(prefix + location + ": ") and scalar.endswith(" " + method),
                    f"{label}: unresolved scalar caller changed")
        detail = scalar[len(prefix):]
        sdk.require(batch == f"{label}\tinvoke: row=0 {detail}", f"{label}: wrong first failure")
    sdk.require(diagnostics[4:] == [
        f"divide-retry\tinvoke: row=2 {failures[0]}", f"overflow-retry\tinvoke: row=1 {failures[1]}",
        f"scalar\tinvoke: {failures[0]}", f"scalar\tinvoke: {failures[1]}"],
        "wrong exception type, caller, origin or batch position")


def inputs(args, work):
    reference, rows = read_reference(args.reference, args.reference_sha256)
    pinned(args.install / sdk.LIB, args.library_sha256)
    restored = restore_archive(args.archive, args.archive_sha256, args.manifest_sha256, work)
    manifest = read_record(restored / "manifest.json", args.manifest_sha256)
    header = matrix.digest(HEADER)
    for prefix in (args.install, restored):
        pinned(prefix / sdk.HEADER, header)
    sdk.require(not (args.install / "manifest.json").exists(), "ordinary install expected")
    origins = {
        "install": {sdk.LIB: args.library_sha256, sdk.HEADER: header},
        "zip": {k: manifest["sha256"][k] for k in (sdk.HEADER, sdk.LIB)},
    }
    metadata = {
        "format": 1, "subject": SUBJECT, "fixture_kind": KIND, "backend": "interpreter",
        "release_approval": None, "reference": reference, "reference_sha256": args.reference_sha256,
        "consumer_sha256": matrix.digest(CLIENT), "origins": origins,
        "archive_sha256": args.archive_sha256, "manifest_sha256": args.manifest_sha256,
        "package_version": manifest["version"], "package_base_commit": manifest["base_commit"],
        "package_inputs_sha256": manifest["inputs_sha256"],
        "verifier_sha256": {p.name: matrix.digest(p) for p in
                            (Path(__file__), SOURCE.parent / "prepare_berths.py",
                             run.HERE / "orders.py", run.HERE / "run.py", Path(sdk.__file__),
                             Path(orders.export_zip.__file__))},
    }
    return metadata, rows, restored


def check_client(folder, client, group, lang, metadata, rows):
    sdk.require(client["accepted"] is True and type(client["returncode"]) is int
                and client["returncode"] == 0, "failed consumer")
    cpp = lang == "cpp17"
    file = "host.cpp" if cpp else "host.c"
    language = ["/TP", "/std:c++17", "/EHsc"] if cpp else ["/TC", "/std:c11"]
    flags = ["/nologo", *language, "/MD", "/W4", "/WX", "/utf-8", "/Iinclude", file,
             "/Fehost.exe", "/link", "/machine:x64", sdk.LIB]
    sdk.require(client["compiler_flags"] == flags, "changed compiler or linker flags")
    expected = {**metadata["origins"][group], file: metadata["consumer_sha256"]}
    sdk.require(client["inputs_sha256"] == expected, "wrong library, header or consumer")
    for name in ("package_sha256", "package_inputs_sha256", "package_base_commit"):
        key = "manifest_sha256" if name == "package_sha256" else name
        sdk.require(client[name] == (metadata[key] if group == "zip" else None), f"wrong {name}")
    # The actual executable's imports were checked by sdk.host_imports when
    # generated. Offline we validate its hash and the recorded dependency list.
    imports = client["imports"]
    rule = r"(advapi32|kernel32|msvcp140|vcruntime140(_1)?|ucrtbase|api-ms-win-crt-[a-z0-9-]+)\.dll"
    sdk.require(isinstance(imports, list) and imports == sorted(set(imports))
                and "kernel32.dll" in imports and all(re.fullmatch(rule, name) for name in imports),
                "wrong host imports")
    for name, key in (("host.exe", "host_sha256"), ("stdout.tsv", "stdout_sha256"),
                      ("diagnostics.tsv", "diagnostics_sha256")):
        pinned(folder / name, client[key])
    compare((folder / "stdout.tsv").read_bytes(), (folder / "diagnostics.tsv").read_bytes(), rows)


def check_report(folder, report, metadata, rows):
    sdk.require(report["accepted"] is True, "failed report")
    sdk.require(report.keys() == metadata.keys() | {"accepted", "toolchain", "clients"},
                "unexpected report fields")
    sdk.require(sdk.encode({k: report[k] for k in metadata}) == sdk.encode(metadata),
                "SDK origins, verifier or reference drift")
    versions = report["toolchain"]
    sdk.require(isinstance(versions, dict) and versions.keys() == {"VCToolsVersion", "WindowsSDKVersion"}
                and all(re.fullmatch(r"[0-9.]+", v) for v in versions.values()), "invalid toolchain")
    clients = report["clients"]
    sdk.require(isinstance(clients, dict) and set(clients) == {f"{g}-{lang}" for g in GROUPS for lang in LANGUAGES},
                "missing C11 or C++17 consumer")
    for label, client in clients.items():
        group, language = label.split("-")
        check_client(folder / label, client, group, language, metadata, rows)


def execute(label, args, prefix, package, cpp, inputs, rows, pin, out, report):
    target = out / label
    target.mkdir()
    flags = argparse.Namespace(install=None if package else prefix, package=prefix if package else None,
                               sha256=args.manifest_sha256 if package else None)
    expected = {sdk.HEADER: matrix.digest(HEADER), sdk.LIB: pin,
                "host.cpp" if cpp else "host.c": report["consumer_sha256"]}
    client = {"accepted": False}
    report["clients"][label] = client
    with tempfile.TemporaryDirectory(dir=target) as scratch:
        folder = Path(scratch)
        evidence = run.compile_consumer(flags, folder, CLIENT, cpp=cpp)
        client.update(evidence)
        sdk.require(evidence["inputs_sha256"] == expected, f"{label}: changed compile inputs")
        shutil.copyfile(folder / "host.exe", target / "host.exe")
    client["imports"] = sdk.host_imports(target)
    client["host_sha256"] = matrix.digest(target / "host.exe")
    with tempfile.TemporaryDirectory(dir=target) as scratch:
        folder = Path(scratch)
        pins = {**inputs, "host.exe": client["host_sha256"]}
        for file, sha in pins.items():
            origin = target if file == "host.exe" else args.reference
            shutil.copyfile(origin / file, folder / file)
            pinned(folder / file, sha)
        stdout, stderr = target / "stdout.tsv", target / "diagnostics.tsv"
        with stdout.open("xb") as normal, stderr.open("xb") as diagnostic:
            proc = subprocess.run([folder / "host.exe"], cwd=folder, env=run.host_environment(),
                                  stdout=normal, stderr=diagnostic, timeout=120)
        client.update(returncode=proc.returncode, stdout_sha256=matrix.digest(stdout),
                      diagnostics_sha256=matrix.digest(stderr))
        sdk.require(proc.returncode == 0, f"{label}: client exited {proc.returncode}, see diagnostics.tsv")
        sdk.require({p.name for p in folder.iterdir()} == pins.keys(), "unexpected host files")
        for file, sha in pins.items():
            pinned(folder / file, sha)
        compare(stdout.read_bytes(), stderr.read_bytes(), rows)
    client["accepted"] = True
    print(label, "matched", len(rows), "quote and review requests", flush=True)


def replay(args):
    out = args.output.resolve()
    for source in (args.reference, args.install, run.ROOT, SOURCE):
        sdk.require(not out.is_relative_to(source.resolve()), "choose an output outside the inputs and checkout")
    out.mkdir(parents=True)
    report = {"accepted": False, "clients": {}}
    try:
        with tempfile.TemporaryDirectory(dir=out) as scratch:
            metadata, rows, restored = inputs(args, Path(scratch))
            report.update(metadata, toolchain=sdk.toolchain())
            failures = []
            for group, prefix in (("install", args.install), ("zip", restored)):
                pin = metadata["origins"][group][sdk.LIB]
                for language in LANGUAGES:
                    label = f"{group}-{language}"
                    try:
                        execute(label, args, prefix, group == "zip", language == "cpp17",
                                metadata["reference"]["inputs_sha256"], rows, pin, out, report)
                    except ERRORS as error:
                        failures.append(label)
                        print(label, error, file=sys.stderr, flush=True)
                pinned(prefix / sdk.LIB, pin)
                pinned(prefix / sdk.HEADER, metadata["origins"][group][sdk.HEADER])
            sdk.require(not failures, f"failed consumers: {failures}")
            pinned(args.archive, args.archive_sha256)
            read_reference(args.reference, args.reference_sha256)
            check_report(out, {**report, "accepted": True}, metadata, rows)
            report["accepted"] = True
    finally:
        raw = sdk.encode(report)
        (out / "summary.json").write_bytes(raw)
        print("summary.json", sdk.digest(raw), flush=True)


def verify(args):
    path = args.report / "summary.json"
    report = read_record(path, args.summary_sha256)
    with tempfile.TemporaryDirectory() as temp:
        metadata, rows, _ = inputs(args, Path(temp))
        check_report(args.report, report, metadata, rows)
    pinned(path, args.summary_sha256)
    print("Synthetic tariff verified, 4 clients, 30 requests per client")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("prepare", help="build .NET reference inputs once")
    build.add_argument("--output", type=Path, required=True)
    run_clients = commands.add_parser("run", help="compile the C and C++ clients and run both deliveries")
    run_clients.add_argument("--output", type=Path, required=True)
    audit = commands.add_parser("verify", help="recheck a pinned report offline")
    audit.add_argument("--report", type=Path, required=True)
    audit.add_argument("--summary-sha256", required=True)
    for cmd in (run_clients, audit):
        cmd.add_argument("--reference", type=Path, required=True, help="trusted .NET reference folder")
        cmd.add_argument("--reference-sha256", required=True, help="reference.json SHA-256")
        cmd.add_argument("--install", type=Path, required=True, help="CMake Release install root")
        cmd.add_argument("--library-sha256", required=True, help="ordinary novaclr.lib SHA-256")
        cmd.add_argument("--archive", type=Path, required=True, help="original format 3 SDK ZIP")
        cmd.add_argument("--archive-sha256", required=True, help="ZIP SHA-256")
        cmd.add_argument("--manifest-sha256", required=True, help="packaged manifest.json SHA-256")
    args = parser.parse_args()
    try:
        if args.command == "prepare":
            prepare(args.output.resolve())
        elif args.command == "run":
            replay(args)
        else:
            verify(args)
    except ERRORS as error:
        print(f"Synthetic tariff {args.command} failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
