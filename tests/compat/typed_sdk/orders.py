"""Compare a user assembly on the CMake install, pinned base SDK and its ZIP."""

import argparse
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

import run
from run import matrix, sdk
import export_zip

sys.path.insert(0, str(run.ROOT / "tests/host"))
import verify_install


SOURCE = run.HERE / "orders"
IMAGE = "Orders.dll"
RUNTIME = "10.0.14"


def sources():
    return {name: matrix.digest(SOURCE / name) for name in ("Orders.csproj", "Program.cs")}


def prepare(work, out):
    for name in sources():
        shutil.copyfile(SOURCE / name, work / name)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>",
        encoding="utf-8")
    version = sdk.run(work, "dotnet", "--version").strip()
    sdk.require(version.startswith("10."), "need .NET 10 SDK")
    sdk.run(work, "dotnet", "build", "-c", "Release", "-p:Platform=AnyCPU",
            "-p:NuGetAudit=false", "--disable-build-servers", "-v:q", timeout=900)
    dll = work / "bin/Release/net10.0" / IMAGE
    lines = sdk.run(work, "dotnet", "--fx-version", RUNTIME, dll).splitlines()
    sdk.require(lines and lines[0] == RUNTIME, "unexpected .NET reference runtime")
    check_rows(lines[1:])
    shutil.copyfile(dll, out / IMAGE)
    rows = out / "oracle.txt"
    rows.write_text("\n".join(lines[1:]) + "\n", encoding="ascii", newline="\n")
    record = {"sdk": version, "runtime": RUNTIME, "source_sha256": sources(),
              "image_sha256": matrix.digest(dll), "oracle_sha256": matrix.digest(rows)}
    (out / "reference.json").write_bytes(sdk.encode(record))
    print(f"Orders .NET {RUNTIME} reference {record['image_sha256']}")


def check_rows(rows):
    sdk.require(len(rows) == 9 and rows[1] == "row=1 System.OverflowException"
                and rows[5] == "row=2 System.DivideByZeroException", "unexpected reference rows")
    for i, row in enumerate(rows):
        if i not in (1, 5):
            sdk.require(str(int(row)) == row and -(2**31) <= int(row) < 2**31, "invalid i32")


def restored_sdk(args, work, installed):
    files = export_zip.snapshot(args.package, args.sha256)
    sdk.require("base/manifest.json" not in files, "use a format 3 base package")
    for name, digest in installed.items():
        sdk.require(sdk.digest(files[name]) == digest, f"installation and SDK differ: {name}")
    data = export_zip.archive(files)
    restored = work / "restored"
    # Only extract our own archive built from the validated, fixed file list.
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        archive.extractall(restored)
    sdk.require(export_zip.snapshot(restored, args.sha256) == files, "changed ZIP contents")
    return restored, sdk.digest(data)


def replay(args, work, out):
    image = args.reference / IMAGE
    oracle = args.reference / "oracle.txt"
    reference = json.loads((args.reference / "reference.json").read_bytes())
    sdk.require(reference["source_sha256"] == sources() and reference["runtime"] == RUNTIME
                and reference["image_sha256"] == matrix.digest(image)
                and reference["oracle_sha256"] == matrix.digest(oracle), "changed reference inputs")
    expected = oracle.read_text(encoding="ascii").splitlines()
    check_rows(expected)
    prefix = args.install.resolve()
    installed = {name: matrix.digest(prefix / name) for name in (sdk.LIB, sdk.HEADER)}
    report = {"subject": "NovaCLR Windows x64 C ABI v1", "reference": reference,
              "installed_sha256": installed, "consumer_sha256": matrix.digest(SOURCE / "consumer.c"),
              "toolchain": sdk.toolchain(), "hosts": {}}
    packages = {}
    if args.package:
        restored, report["zip_sha256"] = restored_sdk(args, work, installed)
        packages = {"package": args.package, "zip": restored}
        report["package_sha256"] = args.sha256

    def check(executable, label):
        isolated = work / label
        isolated.mkdir()
        exe = isolated / "host.exe"
        shutil.copyfile(executable, exe)
        shutil.copyfile(image, isolated / IMAGE)
        sdk.require(matrix.digest(isolated / IMAGE) == reference["image_sha256"], "changed image")
        imports = sdk.host_imports(isolated)
        output = sdk.run(isolated, exe, IMAGE, env=run.host_environment())
        raw = out / f"{label}.txt"
        raw.write_bytes(output.encode("ascii"))
        sdk.require(output.splitlines() == expected, f"{label} disagrees with .NET")
        report["hosts"][label] = {"host_sha256": matrix.digest(exe), "imports": imports,
                                  "output_sha256": matrix.digest(raw)}

    build = verify_install.configure_consumers(work, "msvc", "Release", prefix, orders=True)
    verify_install.run(work, "cmake", "--build", build, "--target", "orders_c", "orders_cpp",
                       "--parallel", "1", timeout=600)
    for language in ("c", "cpp"):
        check(build / f"orders_{language}.exe", f"install-{language}")
        for name, package in packages.items():
            label = f"{name}-{language}"
            folder = work / f"build-{label}"
            folder.mkdir()
            source = argparse.Namespace(install=None, package=package, sha256=args.sha256)
            run.compile_consumer(source, folder, SOURCE / "consumer.c", cpp=language == "cpp")
            check(folder / "host.exe", label)
    for name, digest in installed.items():
        sdk.require(matrix.digest(prefix / name) == digest, f"installation changed: {name}")
    (out / "summary.json").write_bytes(sdk.encode(report))
    print(f"TASK-052 Orders {len(report['hosts'])} hosts matched {len(expected)} rows each")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="action", required=True)
    for mode in ("prepare", "replay"):
        cmd = modes.add_parser(mode)
        cmd.add_argument("--output", type=Path, required=True, help="new report directory")
        if mode == "replay":
            cmd.add_argument("--reference", type=Path, required=True, help="trusted prepare output")
            cmd.add_argument("--install", type=Path, required=True, help="trusted Release prefix")
            cmd.add_argument("--package", type=Path, help="also test a matching base SDK and its ZIP")
            cmd.add_argument("--sha256", help="independent manifest digest for --package")
    args = parser.parse_args()
    out = args.output.resolve()
    if args.action == "replay":
        run.check_source_arguments(parser, args)
        for folder in (args.reference, args.install, args.package):
            if folder and out.is_relative_to(folder.resolve()):
                parser.error("choose --output outside the input directories")
    if Path(tempfile.gettempdir()).resolve().is_relative_to(run.ROOT):
        parser.error("choose TEMP outside the checkout")
    try:
        out.mkdir(parents=True)
        with tempfile.TemporaryDirectory(prefix="NCLR Orders ") as temp:
            if args.action == "prepare":
                prepare(Path(temp), out)
            else:
                replay(args, Path(temp), out)
    except (OSError, RuntimeError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as exc:
        print(f"Orders verification failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
