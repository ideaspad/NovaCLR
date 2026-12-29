"""Compile real .NET 10 inputs and compare a plain host with an instrumented interpreter."""
import argparse
import hashlib
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *args):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, env=env, capture_output=True, timeout=600)
    if result.returncode:
        sys.stderr.buffer.write(result.stderr)
        sys.stdout.buffer.write(result.stdout)
        raise RuntimeError(f"{args[0]} returned {result.returncode}")
    return result.stdout.decode("utf-8").splitlines()


def prepare(work):
    run(work, "dotnet", "build", HERE / "oracle/Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    output = work / "bin/Oracle/release"
    dll = work / "Priority.dll"
    shutil.copyfile(output / dll.name, dll)
    line, = run(work, "dotnet", "--fx-version", "10.0.14", output / "Oracle.dll")
    version, count = line.split()
    if version != "10.0.14" or int(count) < 1 or (output / dll.name).read_bytes() != dll.read_bytes():
        raise ValueError("unexpected reference")
    print("Priority.dll SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    return int(count)


def image_digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def traces(work, entries, application, frameworks):
    """Project application IL without losing framework visits or service events."""
    points, managed, services = {}, {}, {}
    if application in frameworks:
        raise ValueError("application image also registered as a framework")
    with (work / "raw-images.tsv").open(encoding="utf-8") as stream, \
            (work / "raw.tsv").open("x", encoding="utf-8", newline="\n") as raw:
        for line in stream:
            row, image = line.rstrip("\n").rsplit("\t", 1)
            caller, site, op, token, entry, method = row.split("\t")
            if (image != application and image not in frameworks) or entry not in entries or not caller:
                raise ValueError(f"unknown trace origin: {line}")
            if not (re.fullmatch(r"06[0-9A-F]{6}", method) and re.fullmatch(r"IL_[0-9A-F]{4,8}", site)
                    and re.fullmatch(r"[0-9A-F]{8}", token)):
                raise ValueError(f"invalid trace site: {line}")
            # One IL instruction can also issue a service event. Check the two
            # independently against the physical caller image and actual site.
            key = (image, entry, method, site)
            if re.fullmatch("1[0-9A-F]{4}", op):
                group = services
            elif op in {"28", "6F", "73", "7B", "7C", "7D", "7E", "7F", "80"} and \
                    token[:2] in {"04", "06", "0A", "2B"}:
                group = points if image == application else managed
            else:
                raise ValueError(f"invalid trace opcode or token: {line}")
            if group.setdefault(key, row) != row:
                raise ValueError(f"inconsistent trace: {line}")
            print(row, file=raw)
    if not points:
        raise ValueError("missing application trace")
    columns = "caller\tsite\topcode\ttoken\tentry\tmethod"
    for file, group in (("trace.tsv", points), ("framework.tsv", managed), ("services.tsv", services)):
        with (work / file).open("x", encoding="utf-8", newline="\n") as stream:
            print(columns if group is points else columns + "\tcaller_image", file=stream)
            for key in sorted(group):
                print(group[key] if group is points else group[key] + "\t" + key[0], file=stream)


def framework_inputs(dependency=None):
    """Use the same ordered win-x64 images as the paired SDK capture."""
    sys.path.insert(0, str(HERE.parent / "typed_sdk"))
    try:
        from priority_framework import PRIORITY
    finally:
        sys.path.pop(0)
    if dependency is None:
        dotnet = Path(shutil.which("dotnet")).resolve()
        dependency = dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14/Microsoft.VisualBasic.Core.dll"
    dependency = dependency.resolve(strict=True)
    dependencies = []
    for name, expected in PRIORITY["win-x64"].items():
        path = dependency if not dependencies else dependency.with_name(name).resolve(strict=True)
        if image_digest(path) != expected:
            raise ValueError("framework input win-x64/" + name)
        dependencies.append(path)
    return dependencies


def verify(work, traced, plain, verifier=None, dependency=None):
    count = prepare(work)
    dependencies = framework_inputs(dependency)
    images = {path: image_digest(path) for path in (work / "Priority.dll", *dependencies)}
    if len(set(images.values())) != len(dependencies) + 1:
        raise ValueError("duplicate caller image")
    if verifier:
        print(*run(work, verifier, "--priority", "Priority.dll", *dependencies), sep="\n")
    entries = []
    for row in (work / "cases.tsv").read_text(encoding="utf-8").splitlines():
        owner, method, *values = row.split("\t")
        if len(values) != 5 or not all(-(2**31) <= int(v) < 2**31 for v in values):
            raise ValueError("invalid reference row")
        entries.append(owner + "::" + method)
    entry_names = set(entries)
    if len(entry_names) != count or len(entries) != count:
        raise ValueError("duplicate or incomplete entry list")
    expected = ["PASS " + name + " 5" for name in entries]
    expected.append(f"NovaCLR priority methods={count} rows={count * 5} exceptions=0")
    args = [part for image in dependencies for part in ("--load", image)] + ["Priority.dll", "cases.tsv"]
    lines = run(work, traced, "--trace-images", *args, "raw-images.tsv")
    if lines != expected or (plain and run(work, plain, *args) != lines):
        raise ValueError(f"host output mismatch: {lines[-3:]}")
    if any(image_digest(path) != expected for path, expected in images.items()):
        raise ValueError("input image changed during verification")
    traces(work, entry_names, images[work / "Priority.dll"], {images[path] for path in dependencies})
    print(*lines, sep="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--verifier", type=Path)
    parser.add_argument("--dependency", type=Path)
    options = parser.parse_args()
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-priority-")).resolve()
    try:
        verify(folder, options.native.resolve(strict=True),
               options.plain.resolve(strict=True) if options.plain else None,
               options.verifier.resolve(strict=True) if options.verifier else None, options.dependency)
    except BaseException:
        print("Retained inputs:", folder, file=sys.stderr)
        raise
    if not options.output:
        shutil.rmtree(folder)
