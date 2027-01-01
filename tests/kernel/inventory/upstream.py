"""Run unmodified upstream test methods in separate CoreCLR and NovaCLR processes."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import collect  # noqa: E402
from collect import HERE, digest, public, require, verify_runtime, write  # noqa: E402


BASE = "https://raw.githubusercontent.com/dotnet/runtime/v10.0.14/src/tests/JIT/"
SAMPLE_LOCK = "0ba7957fd84cb8ad2b5d4f0dd87459e5a19e40fd7918b93c71fbfae692453e72"
FILES = {
    "xunit.nupkg": (
        "https://api.nuget.org/v3-flatcontainer/xunit.extensibility.core/2.9.3/xunit.extensibility.core.2.9.3.nupkg",
        "99ca555fe9b447b1747aff426819db6a2f60b6ee0655caa28c4b91a9ef3d0f48"),
    "DownwardsLoopMultiplyExecutedExitingBlock.cs": (
        BASE + "opt/Loops/DownwardsLoopMultiplyExecutedExitingBlock.cs",
        "94354eef6caf0571ad885b0aad52fbef1891b3f363fcef9c38e51de7132575c7"),
    "Runtime_61908.cs": (BASE + "Regression/JitBlue/Runtime_61908/Runtime_61908.cs",
                         "3da92f315ac34b0bcbefa7c5f41d2b5f77c3b786e2ca60f104c692c7cb99e73b"),
    "Runtime_66269.cs": (BASE + "Regression/JitBlue/Runtime_66269/Runtime_66269.cs",
                         "8592c9a60bee26d0ee83a07f23d4079c409f26e312948583b3ed0678d6a7a9b0"),
    "Runtime_88451.cs": (BASE + "Regression/JitBlue/Runtime_88451/Runtime_88451.cs",
                         "10dc01ad5ea3dfbe9cf4cccf14017cf968ae4f1a10800927e02c1810e1bdd75b"),
}
METHODS = (
    ("DownwardsLoopMultiplyExecutedExiting", "ExitFromNestedLoop"),
    ("DownwardsLoopMultiplyExecutedExiting", "ExitFromNestedIrreducibleLoop"),
    ("Runtime_61908", "TestEntryPoint"),
    ("Runtime_66269", "TestEntryPoint"),
    ("Runtime_88451", "TestEntryPoint"),
)


def selection(expanded):
    if not expanded:
        return FILES, [("Upstream.dll", list(FILES)[1:], METHODS)], []
    files = {"xunit.nupkg": FILES["xunit.nupkg"]}
    units, excluded = [], []
    path = HERE / "selection.csv"
    require(hashlib.sha256(path.read_text(encoding="utf-8").encode()).hexdigest() == SAMPLE_LOCK,
            "expanded sample inputs differ from the reviewed list")
    with path.open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source, strict=True):
            name = Path(row["source"]).name
            if row["methods"] == "VOID":
                excluded.append(row["source"])
                continue
            require(name not in files, f"duplicate file: {name}")
            files[name] = BASE + row["source"], row["sha256"]
            methods = [(row["type"], method) for method in row["methods"].split("|")]
            units.append((Path(name).stem + ".dll", [name], methods))
    require(len(excluded) == 20 and len(units) == 23 and sum(len(u[2]) for u in units) == 24,
            "expanded sample drift")
    return files, units, excluded


def inputs(work, cache, files):
    for name, (url, expected) in files.items():
        if cache:
            shutil.copyfile(cache / name, work / name)
        else:
            subprocess.run(["curl.exe", "-fsSL", "--retry", "2", "--max-time", "45", "-o", name, url],
                           cwd=work, timeout=150, check=True)
        require(digest(work / name) == expected, f"unexpected upstream input: {name}")
    with zipfile.ZipFile(work / "xunit.nupkg") as package:
        (work / "xunit.core.dll").write_bytes(package.read("lib/netstandard1.1/xunit.core.dll"))


def copy_package(fx, work):
    # Select only managed runtime assets, in the order used by manifest.ps1.
    # Keep these DLLs outside the reference application's probing directory.
    deps = (fx / "Microsoft.NETCore.App.deps.json").read_bytes()
    require(hashlib.sha256(deps).hexdigest() ==
            "1509e84125dd847890f372df0e2cfd77904b1e3cb3c0a13e2da827f0f2d7ccb5", "unexpected framework manifest")
    target = json.loads(deps)["targets"][".NETCoreApp,Version=v10.0/win-x64"]
    files = sorted(target["Microsoft.NETCore.App.Runtime.win-x64/10.0.14"]["runtime"])
    require(len(files) == 172, "unexpected managed assembly count")
    (work / "framework").mkdir()
    package = hashlib.sha256()
    for name in files:
        data = (fx / name).read_bytes()
        package.update(hashlib.sha256(data).hexdigest().encode("ascii"))
        (work / "framework" / name).write_bytes(data)
    require(package.hexdigest() == "4846b51ce16a091a137776d943b42914d3a68c85af1ad225614559ca016ac6a9",
            "unexpected managed package content")
    return ["framework/" + name for name in files]


def package_controls(work, extra):
    # b00719 directly uses System.Console. Keep the application IL fixed and
    # vary only the files supplied through the framework entry point.
    args = [work / "consumer.exe", "b00719.dll", "Test_b00719", "TestEntryPoint"]
    console = "framework/System.Console.dll"
    remaining = [name for name in extra if name != console]
    observations = {}

    def reject(label, files, status, stage):
        trial = subprocess.run([*args, *files], cwd=work, capture_output=True,
                               text=True, encoding="utf-8", timeout=30)
        diagnostic = trial.stderr.strip()
        require(trial.returncode == (8 if status == 8 else 3) and not trial.stdout and
                diagnostic.startswith(f"status={status} stage={stage} ") and
                " effects=0 steps=0 " in diagnostic, f"unexpected {label} result: {diagnostic}")
        observations[label] = diagnostic

    reject("omitted", remaining, 6, 8)
    reject("duplicate", [*remaining, "framework/System.Runtime.dll"], 6, 4)
    with tempfile.TemporaryDirectory(dir=work) as directory:
        copy = Path(directory) / "System.Console.dll"
        data = bytearray((work / console).read_bytes())
        data[-1] ^= 1
        copy.write_bytes(data)
        reject("changed", [*remaining, copy], 8, 4)
    return observations


def run(work, install, cache, framework, expanded, framework_package=False, root=None):
    global public, verify_runtime
    compat_root = Path(root).resolve() if root is not None else collect.ROOT
    if public is None or verify_runtime is None or collect._compat_root != compat_root:
        public, _, verify_runtime, _, _ = collect.load_compat(compat_root)
    work.mkdir()
    files, units, excluded = selection(expanded)
    inputs(work, cache, files)
    require(shutil.which("dotnet"), "dotnet missing")
    sdk = Path(shutil.which("dotnet")).resolve().parent
    refs = public.inputs(public.default_pack())[0]
    fx = sdk / "shared/Microsoft.NETCore.App" / public.VERSION
    runtime = verify_runtime(fx)
    extra = copy_package(fx, work) if framework_package else []
    if framework:
        for name in ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"):
            shutil.copyfile(fx / name, work / name)
            extra.append(name)
    (work / "global.json").write_text(json.dumps(
        {"sdk": {"version": public.SDK, "rollForward": "disable"}}), encoding="utf-8")
    require(public.invoke(work, "--version") == public.SDK, "wrong SDK")
    compiler = sdk / "sdk" / public.SDK / "Roslyn/bincore/csc.dll"
    options = [compiler, "-noconfig", "-nologo", "-nostdlib+", "-deterministic+",
               "-optimize+", "-langversion:14", "-r:" + str(refs / "System.Runtime.dll")]
    additional = []
    if expanded:
        additional = ["-unsafe+"] + ["-r:" + str(refs / (name + ".dll")) for name in (
            "System.Runtime.Intrinsics", "System.Console", "System.Collections", "System.Linq",
            "System.Numerics.Vectors", "System.Memory")]
    for filename, sources, _ in units:
        public.invoke(work, *options, "-target:library", "-out:" + filename, "-r:xunit.core.dll",
                      *additional, *sources)
    public.invoke(work, *options, "-out:Reference.dll", "-r:" + str(refs / "System.Console.dll"),
                  HERE / "Reference.cs")
    write(work / "Reference.runtimeconfig.json",
          {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": public.VERSION}}})
    library = install / "lib/novaclr.lib"
    header = install / "include/novaclr/api.h"
    candidate = {"library": digest(library), "header": digest(header)}
    subprocess.run(["cl.exe", "/nologo", "/TC", "/std:c11", "/W4", "/WX", "/O2", "/MD",
                    "/utf-8", "/I", install / "include", HERE / "upstream.c",
                    "/Fe:consumer.exe", "/link", library, "bcrypt.lib"], cwd=work, timeout=60, check=True)
    require(candidate == {"library": digest(library), "header": digest(header)}, "SDK changed")
    report = {"inputs": files, "sdk": public.SDK, "patch": public.VERSION, "target": "win-x64",
              "candidate": candidate, "corelib_reference": runtime["coreLibSha256"],
              "selection": SAMPLE_LOCK if expanded else None,
              "framework": {name: digest(work / name) for name in extra}, "void_not_run": excluded,
              "consumer": digest(work / "consumer.exe"), "cases": []}
    if not expanded:
        report["dll"] = digest(work / "Upstream.dll")
    elif framework_package:
        report["package_controls"] = package_controls(work, extra)
    for filename, _, methods in units:
        compare(work, work / filename, methods, extra, report)
    require(report["framework"] == {name: digest(work / name) for name in extra}, "framework changed")
    return 0 if all(row["status"] == "MATCH" for row in report["cases"]) else 3


def compare(work, dll, methods, extra, report):
    fingerprint = digest(dll)
    for owner, name in methods:
        oracle = public.invoke(work, "Reference.dll", dll.name, owner, name)
        require(oracle.splitlines()[-1:] == ["100"], f"upstream oracle drift: {owner}.{name}")
        trial = subprocess.run([work / "consumer.exe", dll.name, owner, name, *extra], cwd=work,
                               capture_output=True, text=True, encoding="utf-8", timeout=30)
        require(digest(dll) == fingerprint, "input changed")
        require(trial.returncode in (0, 3, 8), f"consumer failed: {trial.returncode} {trial.stderr}")
        if trial.returncode:
            status = "UNSUPPORTED" if trial.returncode == 8 else "FAILED"
        else:
            status = "MATCH" if trial.stdout.strip() == oracle else "DIFF"
        report["cases"].append(dict(type=owner, method=name, signature="i32()", status=status,
                                    assembly=dll.name, dll=fingerprint,
                                    expected=oracle, observed=trial.stdout.strip(),
                                    diagnostic=trial.stderr.strip(), exit_code=trial.returncode))
        write(work / "comparison.json", report)
        print(owner, name, status, trial.stderr.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", required=True, type=Path, help="Release SDK installation root")
    parser.add_argument("--out", required=True, type=Path, help="new output directory")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--cache", type=Path, help="local copies of the pinned inputs")
    source.add_argument("--fetch", action="store_true", help="download pinned files to the new output")
    packages = parser.add_mutually_exclusive_group()
    packages.add_argument("--framework", action="store_true", help="require R3 and load three framework DLLs")
    packages.add_argument("--framework-package", action="store_true",
                          help="explicitly send all 172 pinned managed runtime DLLs via load_framework")
    parser.add_argument("--expanded", action="store_true", help="independent assemblies from selection.csv")
    parser.add_argument("--root", type=Path, default=collect.ROOT,
                        help="source root containing tools/compat and tests/compat")
    args = parser.parse_args()
    return run(args.out.resolve(), args.install.resolve(), args.cache, args.framework,
               args.expanded, args.framework_package, root=args.root.resolve())


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.SubprocessError, zipfile.BadZipFile) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"Upstream comparison failed: {error}")
