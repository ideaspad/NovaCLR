"""Compile the historical syntax ladder with SDK Roslyn and run Microsoft .NET 10."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess


HERE = Path(__file__).resolve().parent
CONFIGS = ("Release", "Debug")
# Values derived by hand. No output from either executor is used as a baseline.
# Each diagnostic belongs to the immediately preceding language version.
FEATURES = {
    "7.3": ("CS8320", 4 * 10 + 8, -7 * 10 - 3),
    "8.0": ("CS8370", 3 + 10, -4 * 2),
    "9.0": ("CS8400", 3 + 2, -7 - 2),
    "10.0": ("CS8773", 9 * 3 - 2, -5 * 3 - 2),
    "11.0": ("CS8936", 32 // 8, (2**32 - 8) // 8),
    "12.0": ("CS9058", 12 * 2 + 2, -6 * 2 + 2),
    "13.0": ("CS8703", 4 + 11, 4 - 13),
    "14.0": ("CS1513", 8 * 4, -3 * 4),
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def suffix(version):
    return version.replace(".", "")


def expected(version):
    entries = {"InRange": 22, "OutOfRange": -43, "GroupPositive": 13, "GroupNegative": -19}
    for current, (_, positive, negative) in FEATURES.items():
        entries["Positive" + suffix(current)] = positive
        entries["Negative" + suffix(current)] = negative
        if current == "9.0":
            entries["Upper90"] = 8 - 2
        if current == version:
            return entries
    raise ValueError(f"Unknown version {version}")


def compile_suite(out, compiler, version):
    previous = "7.2"
    sources = ["Common.cs"]
    for current in FEATURES:
        source = f"V{suffix(current)}.cs"
        sources.append(source)
        if current == version:
            break
        previous = current
    work = out / version
    work.mkdir()
    sources = [str(out / "suite" / name) for name in sources]
    args = [*compiler, "-target:library", "-out:History.dll"]
    # Isolate the newly introduced syntax so unrelated parse failures cannot
    # satisfy a downgrade check. Never run a rejected compiler artifact.
    failed = subprocess.run([*args, "-langversion:" + previous, sources[-1]], cwd=work,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
    (work / "downgrade.log").write_bytes(failed.stdout)
    codes = re.findall(r"error (CS\d+):", failed.stdout.decode("utf-8"))
    if (failed.returncode != 1 or (work / "History.dll").exists()
            or FEATURES[version][0] not in codes):
        raise ValueError(f"Unexpected downgrade result at {work / 'downgrade.log'}")
    for config in CONFIGS:
        folder = work / config
        folder.mkdir()
        options = ["-optimize+"] if config == "Release" else ["-optimize-", "-debug:portable"]
        command = [*args, "-langversion:" + version, *options, *sources]
        (folder / "compile.json").write_text(json.dumps(command, indent=2), encoding="utf-8")
        with (folder / "compile.log").open("xb") as stream:
            subprocess.run(command, cwd=folder, stdout=stream, stderr=subprocess.STDOUT,
                           check=True, timeout=60)
    return {"language": version, "rejected_at": previous, "codes": sorted(set(codes))}


def build_driver(out, compiler):
    # Compile the existing driver once against the first actual assembly.
    # Each invocation loads History.dll in its own process from that DLL's folder.
    shutil.copyfile(HERE.parent / "csharp14/driver/Program.cs", out / "Program.cs")
    (out / "Usings.cs").write_text(
        "global using System;\nglobal using System.Collections.Generic;\n"
        "global using System.IO;\nglobal using System.Linq;\n", encoding="utf-8")
    subprocess.run([*compiler, "-target:exe", "-out:Reference.dll", "-langversion:14.0",
                    "-nullable:enable", "-r:7.3/Release/History.dll", "Usings.cs", "Program.cs"],
                   cwd=out, check=True, timeout=60)
    runtime = {"runtimeOptions": {"tfm": "net10.0", "framework": {
        "name": "Microsoft.NETCore.App", "version": "10.0.0"}}}
    (out / "Reference.runtimeconfig.json").write_text(json.dumps(runtime), encoding="utf-8")


def inspect_report(report, sha, version):
    if (report["sha256"].lower() != sha or not report["runtime"].startswith(".NET 10.")
            or not report["assembly"].startswith("History, ")
            or report["results"] != expected(version)):
        raise ValueError(f"Microsoft .NET reference mismatch for {version}: {report['results']}")
    tokens = {}
    for method in report["methods"]:
        match = re.fullmatch(r"Int32 (\w+)\(\)", method["method"])
        if method["type"] != "Language14" or not match or match[1] not in report["results"]:
            continue
        token = method["token"]
        if not 0x06000000 < token <= 0x06FFFFFF or match[1] in tokens or not method["il"]:
            raise ValueError("Invalid entry metadata")
        tokens[match[1]] = token
    if tokens.keys() != report["results"].keys() or len(set(tokens.values())) != len(tokens):
        raise ValueError("Missing or duplicate MethodDef tokens")
    return tokens


def check_lowering(report, version):
    group, = [method for method in report["methods"] if method["type"] == "Language14"
              and method["method"] == "Int32 ConvertGroup(Int32)"]
    references = group["references"]
    operations = [ref["opcode"] for ref in references]
    cached = int(version.split(".")[0]) >= 11
    expected_ops = ["ldftn", "newobj", "callvirt"]
    if cached:
        expected_ops = ["ldsfld", "ldftn", "newobj", "stsfld", "callvirt"]
        fields = [ref["token"] for ref in references if ref["opcode"] in ("ldsfld", "stsfld")]
        if len(fields) != 2 or fields[0] != fields[1]:
            raise ValueError("Method group cache read and write must use the same field")
    if operations != expected_ops or not any(ref["opcode"] == "ldftn"
                                             and ref["target"] == "Int32 Adjust(Int32)" for ref in references):
        raise ValueError(f"Unexpected C# {version} method group lowering: {references}")
    return operations


def generate(out):
    dotnet = Path(shutil.which("dotnet")).resolve()
    sdk = subprocess.check_output([dotnet, "--version"], cwd=out, text=True, timeout=30).strip()
    if not sdk.startswith("10.0."):
        raise RuntimeError(f"Expected .NET 10 SDK, got {sdk}")
    csc = dotnet.parent / "sdk" / sdk / "Roslyn/bincore/csc.dll"
    packs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref"
    pack = max((p for p in packs.glob("10.0.*") if p.name.split(".")[-1].isdigit()),
               key=lambda p: int(p.name.split(".")[-1]))
    refs = out / "references.rsp"
    refs.write_text("".join(f'-r:"{p}"\n' for p in sorted((pack / "ref/net10.0").glob("*.dll"))),
                    encoding="utf-8")
    compiler = [str(dotnet), str(csc), "-noconfig", "-nostdlib", "-nologo", "-deterministic",
                "-warnaserror", "-utf8output", "-preferreduilang:en-US", "@" + str(refs)]
    shutil.copytree(HERE / "suite", out / "suite")
    sources = {path.name: digest(path) for path in sorted((out / "suite").glob("*.cs"))}
    if set(sources) != {"Common.cs", *(f"V{suffix(v)}.cs" for v in FEATURES)}:
        raise ValueError("Check the historical source inventory")
    with ThreadPoolExecutor(max_workers=2) as pool:
        downgrades = list(pool.map(lambda v: compile_suite(out, compiler, v), FEATURES))
    build_driver(out, compiler)
    metadata = {"sdk": sdk, "reference_pack": pack.name, "driver_sha256": digest(out / "Program.cs"),
                "source_sha256": sources, "downgrades": downgrades}
    (out / "build.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    seen = set()
    reports = {}
    for version in FEATURES:
        for config in CONFIGS:
            folder = out / version / config
            for name in ("Reference.dll", "Reference.runtimeconfig.json"):
                shutil.copyfile(out / name, folder / name)
            raw = folder / "reference.json"
            with raw.open("xb") as stream:
                subprocess.run([dotnet, "Reference.dll"], cwd=folder, stdout=stream,
                               check=True, timeout=60)
            report = json.loads(raw.read_text(encoding="utf-8"))
            tokens = inspect_report(report, digest(folder / "History.dll"), version)
            check_lowering(report, version)
            if report["mvid"] in seen:
                raise ValueError(f"Repeated MVID in {folder}")
            seen.add(report["mvid"])
            reports[version, config] = report, tokens
            print(version, config, "Microsoft .NET OK", len(tokens), flush=True)
    return metadata, reports


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    target = parser.parse_args().output.resolve()
    target.mkdir(parents=True)
    generate(target)
