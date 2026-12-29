"""Build a clean reference DLL, then exercise mutations only through novaclr.h."""

import argparse
from hashlib import sha256
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


CASES = {
    "not_ctor": ("Build", 0),
    "bad_store": ("Build", 7),
    "bad_load": ("Build", 12),
    "bad_return": ("Build", 5),
    "bad_branch": ("Choose", 1),
    "wrong_class_join": ("Choose", 16),
    "value_ref_join": ("Choose", 11),
    "getter_return": ("Property", 1),
    "wide_mismatch": ("Build", 5),
    "wide_readonly": ("Build", 7),
    "wide_alignment": ("Build", 5),
    "wide_index": ("Wide", 0),
    "wide_escape": ("Wide", 2),
}


def run(work, logfile, *args):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en-US"
    result = subprocess.run(args, cwd=work, env=env, timeout=100, check=False,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace")
    (work / logfile).write_text(result.stdout, encoding="utf-8")
    print(result.stdout, end="", flush=True)
    result.check_returncode()
    return result.stdout


def prepare(work):
    for project in ("fixture", "generator"):
        source = Path(__file__).resolve().parent / project
        (work / project).mkdir()
        for file in source.glob("*.cs*"):
            if file.suffix in {".cs", ".csproj"}:
                shutil.copyfile(file, work / project / file.name)
    if not run(work, "version.txt", "dotnet", "--version").strip().startswith("10."):
        raise RuntimeError("The fixture requires .NET SDK 10")
    run(work, "build.log", "dotnet", "build", "generator/Generator.csproj",
        "-c", "Release", "--nologo", "-p:NuGetAudit=false", "-p:Platform=AnyCPU")
    output = Path("generator/bin/Release/net10.0")
    manifest = run(work, "manifest.tsv", "dotnet", output / "Generator.dll")
    clean = output / "TypedFixture.dll"
    data = (work / clean).read_bytes()
    print("TypedFixture.dll sha256", sha256(data).hexdigest(), flush=True)
    arguments = [str(clean)]
    lines = manifest.splitlines()
    if len(lines) != len(CASES):
        raise RuntimeError(f"Expected exactly {len(CASES)} variants")
    seen = {data}
    for line, (variant, (method, offset)) in zip(lines, CASES.items()):
        name, entry, location, culprit = line.split("\t")
        target = "Cell.get_Adjusted" if variant == "getter_return" else "TypedCases." + method
        if method == "Wide":
            target = "TypedCases.WideSlot"
        if name != variant or entry != method or culprit != target or not re.fullmatch(
                rf"0x06[0-9A-F]{{6}} IL_{offset:04X}", location):
            raise RuntimeError(f"Unexpected variant or location {line!r}")
        path = name + ".dll"
        mutated = (work / path).read_bytes()
        if len(mutated) != len(data) or mutated in seen:
            raise RuntimeError(f"Unexpected image for {name}")
        seen.add(mutated)
        arguments.extend((path, method, location, target))
    return arguments


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    host = parser.parse_args().host.resolve(strict=True)
    work = Path(tempfile.mkdtemp(prefix="novaclr-typed-negative-"))
    try:
        args = prepare(work)
        report = run(work, "host.log", host, *args)
        if "TASK-026/027 public typed rejection and recovery OK" not in report:
            raise RuntimeError("Missing native completion marker")
    except BaseException:
        print("Retained evidence in", work, flush=True)
        raise
    shutil.rmtree(work)


if __name__ == "__main__":
    main()
