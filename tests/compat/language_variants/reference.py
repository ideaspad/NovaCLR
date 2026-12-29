"""Build and independently check the trusted C# 14 suite variants for verify.py."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess


HERE = Path(__file__).resolve().parent
ORACLE = HERE.parent / "csharp14"
CONFIGS = ("Release", "Debug")
VARIANTS = ("original", "renamed", "changed", "combined")
ORIGINAL = {name: int(value) for name, value in
            (line.split("\t") for line in (ORACLE / "expected.tsv").read_text(encoding="utf-8").splitlines())}
RENAMED = {name: f"Branch{i:02d}" for i, name in enumerate(ORIGINAL)}
HELPERS = {"NumberExtensions": "ScaleRules", "Score": "Balance", "Sample": "Reading",
           "Gauge": "Meter", "Counter": "Tally", "Source": "Relay", "Digit": "Part"}

# Hand-derived values, independent of the DLL under test and of the C11 host.
CHANGED = {
    "ExtensionProperty": -6 * 3, "ExtensionMethod": 18 - 7,
    "ExtensionStatic": -9 * 5, "ExtensionOperator": 4 * 10 + 1,
    "NullAssignment": 10 + 1 - 9, "NullIndex": 20 - 13 + 2, "UnboundNameof": 84,
    "SpanReadOnly": -2, "SpanInference": -3, "SpanWritable": 51 + 1, "SpanEmpty": 73,
    "LambdaModifiers": 5 * 10 + 3, "FieldProperty": 0 * 10 + 7 * 2,
    "PartialConstructor": 5 - 16, "PartialEvent": 100 + 10 + 2,
    "CompoundAssignment": 1 - 7 * 2, "Increment": 8 * 10 + 6,
}
EDITS = {
    "Extensions": [("x * 2;", "x * 3;"), ("9.Twice", "(-6).Twice"),
                   ("8.Shift(5)", "18.Shift(-7)"), ("Unit => 7", "Unit => -9"),
                   ("x * 6;", "x * 5;"), ("Value = 2 } + 7", "Value = 4 } + 1")],
    "Conditional": [("side.Next() + 8", "side.Next() - 9"), ("{ 4 }", "{ -13 }")],
    "Names": [("? 14 :", "? 84 :")],
    "Spans": [("{ 11 }", "{ -2 }"), ("{ 12 }", "{ -3 }"), ("{ 30 }", "{ 51 }"),
              ("return 41;", "return 73;")],
    "Lambdas": [("3, delta = 10, limit = 8", "5, delta = -2, limit = 9")],
    "Properties": [("Level = 6", "Level = -11"), ("Level = -1;", "Level = 7;")],
    "Constructor": [("new Sample(8)", "new Sample(-16)")],
    "Event": [("source.Changed -=", "source.Raise();\n        source.Changed -=")],
    "Operators": [("score += 4", "score += -7"), ("Value = 2 }", "Value = 5 }")],
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def transform(source, edits, renamed):
    for old, new in edits:
        if source.count(old) != 1:
            raise ValueError(f"Review source change near {old!r}")
        source = source.replace(old, new)
    if renamed:
        names = {**RENAMED, **HELPERS}
        source = re.sub(r"\b\w+\b", lambda match: names.get(match[0], match[0]), source)
    return source


def prepare(out):
    if ORIGINAL.keys() != CHANGED.keys() or any(ORIGINAL[k] == v for k, v in CHANGED.items()):
        raise ValueError("Each method must have two distinct independent expectations")
    if {f.stem for f in (ORACLE / "suite").glob("*.cs")} != EDITS.keys():
        raise ValueError("Review coverage of all C# files")
    folders = []
    for variant in VARIANTS:
        work = out / variant
        for sub in ("suite", "driver"):
            shutil.copytree(ORACLE / sub, work / sub, ignore=shutil.ignore_patterns("bin", "obj"))
        rename = variant in ("renamed", "combined")
        change = variant in ("changed", "combined")
        if rename or change:
            for path in (work / "suite").glob("*.cs"):
                edits = EDITS[path.stem] if change else []
                source = transform(path.read_text(encoding="utf-8"), edits, rename)
                path.write_text(source, encoding="utf-8", newline="\n")
        if rename:
            # Roslyn receives the partial declaration before all helper types.
            (work / "suite/Names.cs").rename(work / "suite/00Names.cs")
        folders.append(f'<Folder Name="/{variant}/">'
                       f'<Project Path="{variant}/suite/CSharp14.csproj" />'
                       f'<Project Path="{variant}/driver/Reference.csproj" /></Folder>')
    (out / "Variants.slnx").write_text(
        "<Solution>" + "".join(folders) + "</Solution>", encoding="utf-8")


def inspect_reference(report, image, variant):
    if digest(image) != report["sha256"].lower() or not report["runtime"].startswith(".NET 10."):
        raise ValueError("Unexpected Microsoft reference runtime or DLL digest")
    expected = CHANGED if variant in ("changed", "combined") else ORIGINAL
    names = RENAMED if variant in ("renamed", "combined") else {name: name for name in ORIGINAL}
    if report["results"] != {names[key]: value for key, value in expected.items()}:
        raise ValueError(f"Microsoft reference mismatch in {variant}: {report['results']}")
    entries = {}
    for method in report["methods"]:
        match = re.fullmatch(r"Int32 (\w+)\(\)", method["method"])
        if method["type"] != "Language14" or not match or match[1] not in names.values():
            continue
        token = method["token"]
        if not 0x06000000 < token <= 0x06FFFFFF or match[1] in entries or not method["il"]:
            raise ValueError("Invalid entry metadata")
        entries[match[1]] = token
    if len(set(entries.values())) != len(names):
        raise ValueError("Missing or duplicate case tokens")
    return {key: (name, entries[name], expected[key]) for key, name in names.items()}


def generate(out):
    prepare(out)
    # Windows uppercases keys when os.environ is copied to an ordinary dict.
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    env.update(DOTNET_NOLOGO="1")
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=out, env=env,
                                  timeout=30, text=True).strip()
    if not sdk.startswith("10."):
        raise RuntimeError("Requires .NET 10 SDK")
    print("Microsoft reference SDK", sdk, flush=True)
    all_cases = {}
    identities = set()
    for config in CONFIGS:
        subprocess.run(["dotnet", "build", "Variants.slnx", "-c", config, "-v:q",
                        "-p:NuGetAudit=false", "-maxcpucount:3"],
                       cwd=out, env=env, check=True, timeout=180)
        for variant in VARIANTS:
            folder = out / variant / config
            folder.mkdir()
            bins = out / variant / "driver/bin" / config / "net10.0"
            image = folder / "CSharp14.dll"
            shutil.copyfile(bins / image.name, image)
            raw = folder / "reference.json"
            with raw.open("xb") as output:
                subprocess.run(["dotnet", "Reference.dll"], cwd=bins, env=env,
                               stdout=output, check=True, timeout=45)
            report = json.loads(raw.read_text(encoding="utf-8"))
            entries = inspect_reference(report, image, variant)
            if report["mvid"] in identities:
                raise ValueError("Duplicate assembly MVID")
            identities.add(report["mvid"])
            if variant in ("renamed", "combined"):
                original = all_cases[config, "original"]
                if any(values[1] == original[key][1] for key, values in entries.items()):
                    raise ValueError(f"{variant}: overload order did not move all entry tokens")
            all_cases[config, variant] = entries
            print(config, variant, digest(image), "reference OK", flush=True)
    return sdk, all_cases


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    target = parser.parse_args().output.resolve()
    target.mkdir(parents=True)
    generate(target)
