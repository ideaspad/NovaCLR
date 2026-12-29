"""TASK-049/052. A synthetic C11 print kiosk using the public Windows x64 ABI.

Prepare the managed libraries and .NET observations once. Run the C11 host on
a trusted ordinary CMake installation. The host gets no expected values.
Verify rechecks retained evidence without executing either environment.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

import run
from run import matrix, sdk


HERE = Path(__file__).resolve().parent / "print_meter"
HEADER = run.ROOT / "docs/contracts/novaclr.h"
SOURCE = HERE / "consumer.c"
SDK, RUNTIME = "10.0.403", "10.0.14"
PROFILES = ("basic", "color")
SHIFTS = ("basic", "color", "basic")


def source_hashes():
    return {name: matrix.digest(HERE / name) for name in ("PrintMeter.cs", "Reference.cs")}


def prepare(out):
    exe = shutil.which("dotnet")
    sdk.require(exe and not out.is_relative_to(run.ROOT), "use .NET 10 and an external output")
    out.mkdir(parents=True)
    root = Path(exe).parent
    csc = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = root / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    options = ["-nologo", "-noconfig", "-nostdlib+", "-langversion:14.0", "-deterministic+",
               "-warnaserror+", "-optimize+", "-platform:anycpu", "-reference:" + str(ref / "System.Runtime.dll")]
    sources = source_hashes()
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": {
        "name": "Microsoft.NETCore.App", "version": RUNTIME}}}
    jobs = None
    observations = {}
    for profile in PROFILES:
        folder = out / profile
        folder.mkdir()
        shutil.copyfile(HERE / "PrintMeter.cs", folder / "PrintMeter.cs")
        define = ["-define:COLOR"] if profile == "color" else []
        sdk.run(folder, exe, csc, *options, *define, "-target:library", "-out:PrintMeter.dll",
                "PrintMeter.cs", timeout=180)
        sdk.require(matrix.digest(folder / "PrintMeter.cs") == sources["PrintMeter.cs"], "component source changed")
        shutil.copyfile(folder / "PrintMeter.dll", out / (profile + ".dll"))
        if profile == "basic":
            shutil.copyfile(HERE / "Reference.cs", folder / "Reference.cs")
            sdk.run(folder, exe, csc, *options, "-target:exe", "-reference:PrintMeter.dll",
                    "-reference:" + str(ref / "System.Console.dll"), "-out:Reference.dll",
                    "Reference.cs", timeout=180)
            sdk.require(matrix.digest(folder / "Reference.cs") == sources["Reference.cs"], "oracle source changed")
        else:
            # Both versions must bind to the exact same application binary.
            shutil.copyfile(out / "basic/Reference.dll", folder / "Reference.dll")
        (folder / "Reference.runtimeconfig.json").write_bytes(sdk.encode(config))
        rows = sdk.run(folder, exe, "--fx-version", RUNTIME, "Reference.dll").splitlines()
        sdk.require(len(rows) == 8 and rows[0] == RUNTIME, "unexpected .NET observations")
        sdk.require(jobs is None or jobs == rows[1:7], "inconsistent requests")
        jobs = rows[1:7]
        observations[profile] = rows[-1]
    sdk.require(source_hashes() == sources and len(set(observations.values())) == 2, "component variation lost")
    (out / "jobs.txt").write_text("\n".join(jobs) + "\n", encoding="ascii", newline="\n")
    raw = sdk.encode({
        "executor": "Microsoft .NET", "sdk": SDK, "runtime": RUNTIME, "source_sha256": sources,
        "compiler_sha256": matrix.digest(csc), "oracle_sha256": matrix.digest(out / "basic/Reference.dll"),
        "inputs_sha256": {f: matrix.digest(out / f) for f in ("basic.dll", "color.dll", "jobs.txt")},
        "observations": observations,
    })
    (out / "reference.json").write_bytes(raw)
    print("reference.json", sdk.digest(raw))


def pinned(path, expected):
    raw = path.read_bytes()
    sdk.require(sdk.digest(raw) == expected, f"{path.name} digest mismatch")
    obj = json.loads(raw)
    sdk.require(raw == sdk.encode(obj), f"{path.name} is not canonical")
    return obj


def read_reference(folder, expected):
    ref = pinned(folder / "reference.json", expected)
    sdk.require((ref["executor"], ref["sdk"], ref["runtime"]) == ("Microsoft .NET", SDK, RUNTIME)
                and ref["source_sha256"] == source_hashes(), "wrong reference or managed source")
    inputs = ref["inputs_sha256"]
    sdk.require(inputs == {f: matrix.digest(folder / f) for f in ("basic.dll", "color.dll", "jobs.txt")}
                and inputs["basic.dll"] != inputs["color.dll"], "changed or aliased inputs")
    observations = ref["observations"]
    sdk.require(set(observations) == set(PROFILES) and len(set(observations.values())) == 2,
                "incomplete reference observations")
    for profile in PROFILES:
        component = folder / profile
        sdk.require(matrix.digest(component / "PrintMeter.dll") == inputs[profile + ".dll"]
                    and matrix.digest(component / "Reference.dll") == ref["oracle_sha256"],
                    f"{profile} assembly mismatch")
        sdk.require(re.fullmatch(r"0(?:\t[1-9][0-9]*){6}", observations[profile]),
                    f"{profile} observation format")
    return ref


def compare(rows, diagnostic, observations):
    expected = [f"{i}\t{profile}.dll\t{observations[profile]}" for i, profile in enumerate(SHIFTS)]
    sdk.require(rows.splitlines() == expected, "print balances differ from .NET")
    stale = [("old-image", 2), ("old-method", 2), ("old-batch", 2), ("old-context", 2), ("old-destroy", 2)]
    fixed = [("busy", 8), ("bad-image", 3), ("bad-signature", 4), ("batch", 6),
             ("scalar", 6), ("closed", 2), ("duplicate-close", 2)]
    phases = [(str(i), phase, str(status)) for i in range(len(SHIFTS))
              for phase, status in stale * i + fixed]
    lines = diagnostic.splitlines()
    sdk.require(len(lines) == len(phases), "incomplete diagnostic sequence")
    for expected_phase, line in zip(phases, lines):
        fields = line.split("\t", 3)
        sdk.require(len(fields) == 4 and tuple(fields[:3]) == expected_phase and fields[3].strip(),
                    f"wrong diagnostic for {expected_phase}")
        _, phase, status, detail = fields
        if status == "6":
            sdk.require("System.OverflowException" in detail and "PrintMeter.dll!Kiosk.Quota.Charge" in detail
                        and re.search(r"IL_[0-9a-fA-F]+", detail), "wrong overflow location")
        sdk.require(("row=1 " in detail if phase == "batch" else "row=" not in detail), "wrong batch row")


def library_files(args):
    if args.install:
        return ("cmake-install", args.install / "include/novaclr.h", args.install / "lib/novaclr.lib")
    return ("frozen-comparison", HEADER, args.frozen_lib)


def identity(args):
    kind, header, lib = library_files(args)
    sdk.require(matrix.digest(header) == matrix.digest(HEADER), "header does not match checkout")
    sdk.require(matrix.digest(lib) == args.library_sha256, "library digest mismatch")
    return {"sdk_origin": kind, "header_sha256": matrix.digest(header), "library_sha256": args.library_sha256,
            "consumer_sha256": matrix.digest(SOURCE), "reference_sha256": args.reference_sha256,
            "scenario": "synthetic-print-kiosk", "host": "windows-x64-c11", "profiles": list(SHIFTS)}


def compile_host(args, work, ident):
    install = args.install
    if not install:
        # Use a separate directory so the same compiler helper consumes only
        # the chosen public header and frozen library, never an existing SDK.
        install = work / "frozen"
        for name, path in ((sdk.HEADER, HEADER), (sdk.LIB, args.frozen_lib)):
            (install / name).parent.mkdir(parents=True)
            shutil.copyfile(path, install / name)
    build = run.compile_consumer(argparse.Namespace(install=install, package=None, sha256=None),
                                 work, SOURCE)
    sdk.require(build["inputs_sha256"] == {sdk.HEADER: ident["header_sha256"],
                sdk.LIB: ident["library_sha256"], "host.c": ident["consumer_sha256"]},
                "different C11 inputs copied to build")
    return {"compiler_flags": build["compiler_flags"], "imports": sdk.host_imports(work),
            "toolchain": sdk.toolchain()}


def run_host(args, ref, ident):
    out = args.output
    sdk.require(not out.is_relative_to(run.ROOT) and not out.is_relative_to(args.reference),
                "use fresh output outside source and reference")
    _, _, library = library_files(args)
    sdk.require(not out.is_relative_to(args.install or library.parent), "output within SDK")
    out.mkdir(parents=True)
    with tempfile.TemporaryDirectory(dir=out) as temp:
        build = compile_host(args, Path(temp), ident)
        shutil.copyfile(Path(temp) / "host.exe", out / "host.exe")
    with tempfile.TemporaryDirectory(dir=out) as temp:
        work = Path(temp)
        inputs = {**ref["inputs_sha256"], "host.exe": matrix.digest(out / "host.exe")}
        for name in inputs:
            shutil.copyfile((out if name == "host.exe" else args.reference) / name, work / name)
        def check_inputs():
            sdk.require({p.name: matrix.digest(p) for p in work.iterdir()} == inputs,
                        "isolated host inputs changed")
        check_inputs()
        result = subprocess.run([str(work / "host.exe")], cwd=work, capture_output=True,
                                env=run.host_environment(), timeout=60)
        (out / "rows.tsv").write_bytes(result.stdout)
        (out / "diagnostics.tsv").write_bytes(result.stderr)
        sdk.require(result.returncode == 0, f"host returned {result.returncode}, inspect {out}/diagnostics.tsv")
        check_inputs()
    return build


def evidence(args, ref, ident, build):
    out = args.output
    compare((out / "rows.tsv").read_text(encoding="utf-8"),
            (out / "diagnostics.tsv").read_text(encoding="utf-8"), ref["observations"])
    sdk.require("/TC" in build["compiler_flags"] and "/std:c11" in build["compiler_flags"]
                and "kernel32.dll" in build["imports"], "missing C11 build evidence")
    return {**ident, "build": build, "inputs_sha256": ref["inputs_sha256"],
            "outputs_sha256": {f: matrix.digest(out / f) for f in ("host.exe", "rows.tsv", "diagnostics.tsv")}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for mode in ("prepare", "run", "verify"):
        sub = commands.add_parser(mode)
        sub.add_argument("--output", required=True, type=Path)
        if mode == "prepare":
            continue
        sub.add_argument("--reference", required=True, type=Path)
        sub.add_argument("--reference-sha256", required=True)
        location = sub.add_mutually_exclusive_group(required=True)
        location.add_argument("--install", type=Path)
        location.add_argument("--frozen-lib", type=Path)
        sub.add_argument("--library-sha256", required=True)
        if mode == "verify":
            sub.add_argument("--summary-sha256", required=True)
    args = parser.parse_args()
    for key, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, key, value.resolve())
    if args.command == "prepare":
        return prepare(args.output)
    ref = read_reference(args.reference, args.reference_sha256)
    ident = identity(args)
    path = args.output / "summary.json"
    if args.command == "run":
        build = run_host(args, ref, ident)
        sdk.require(identity(args) == ident and read_reference(args.reference, args.reference_sha256) == ref,
                    "inputs changed during run")
        raw = sdk.encode(evidence(args, ref, ident, build))
        with path.open("xb") as stream:
            stream.write(raw)
        print(ident["sdk_origin"], "summary.json", sdk.digest(raw))
    else:
        report = pinned(path, args.summary_sha256)
        sdk.require(report == evidence(args, ref, ident, report["build"]), "retained evidence mismatch")
        print("verified", ident["sdk_origin"], args.summary_sha256)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError, RuntimeError) as exc:
        sys.exit(f"print_meter: {exc}")
