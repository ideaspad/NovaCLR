"""Compare closed static interface MethodSpecs on Windows x64, .NET 10.0.14.

Use Python 3.11 and SDK 10.0.403. From the checkout root, build
dispatch_timing.cpp against the current NovaCLR library, then run
python -B tests/compat/interfaces/static_method_slots.py --out NEW --native PROBE
or pass --replay NEW --native PROBE to reuse the independent .NET run.
Omitting --native only verifies the Microsoft controls. A mismatch exits 1.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ENTRIES = (
    "Default", "Inherited", "Winner", "Owners", "Overloads", "Explicit", "Identity", "Projected",
    "Concrete", "Single", "NonGeneric", "Narrow", "Remap", "Flipped", "Constant", "Intermediate",
    "Ordinary", "Duplicate", "Guard", "Argument", "Pair", "Right", "Left", "Statement", "Cleanup", "Filter", "Indirect",
    "Nested", "Propagate", "Alternate", "OverloadGuard",
)
INPUTS = (-2, 0, 2)
CONFIGS = ("debug", "release")
VARIANTS = ("legal", "conflict", "toggle", "twin")
INVALID = {
    "owner": ("Remap", 3, "undeclared static default parent"),
    "signedness": ("Identity", 3, "invalid generic MethodImpl"),
    "arity": ("Identity", 3, "invalid generic MethodImpl"),
    "constraint": ("Identity", 5, "generic special constraint failed"),
    "open": ("Single", 3, "missing static MethodSpec"),
}


def generate(out, patch):
    root = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True).parent
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    build = ["dotnet", compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
             "-deterministic+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    out.mkdir(parents=True)
    (out / "Host.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    dotnet = ["dotnet", "exec", "--runtimeconfig", out / "Host.runtimeconfig.json"]
    subprocess.run([*build, "-out:Patch.dll", patch], cwd=out, check=True, timeout=180)
    subprocess.run([*build, "-out:Variants.dll", HERE / "static_slot_variants.cs.in"],
                   cwd=out, check=True, timeout=180)
    for config in CONFIGS:
        folder = out / config
        for variant in (*VARIANTS, *INVALID):
            (folder / variant).mkdir(parents=True)
        flag = "-optimize+" if config == "release" else "-optimize-"
        subprocess.run([*build, flag, "-out:legal/Slots.dll", HERE / "static_method_slots.cs.in"],
                       cwd=folder, check=True, timeout=180)
        with (folder / "il.tsv").open("xb") as log:
            subprocess.run([*dotnet, out / "Patch.dll", "legal/Slots.dll", "conflict/Slots.dll", "toggle/Slots.dll"],
                           cwd=folder, check=True, timeout=60, stdout=log)
        with (folder / "variants.tsv").open("xb") as log:
            subprocess.run([*dotnet, out / "Variants.dll", "legal/Slots.dll"],
                           cwd=folder, check=True, timeout=60, stdout=log)
        for variant in VARIANTS:
            leaf = folder / variant
            result = subprocess.run([*dotnet, "Slots.dll"], cwd=leaf, check=True, capture_output=True,
                                    encoding="utf-8", timeout=120)
            if result.stderr.strip() != ("conflict" if variant == "toggle" else variant):
                raise ValueError(f"Unexpected runtime assembly selection {leaf} {result.stderr}")
            (leaf / "reference.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")


def compare(out, native):
    failures = rows = 0
    keys = [f"{entry}\t{value}" for entry in ENTRIES for value in INPUTS]
    for config in CONFIGS:
        for variant in VARIANTS:
            leaf = out / config / variant
            expected = (leaf / "reference.tsv").read_text(encoding="utf-8").splitlines()
            if [row.rpartition("\t")[0] for row in expected] != keys:
                raise ValueError(f"Missing or reordered reference entries in {leaf}")
            values = dict(zip(keys, (row.rpartition("\t")[2] for row in expected), strict=True))
            debug = (config == "debug") != (variant == "toggle")
            conflict = variant in {"conflict", "toggle"}
            if (values["Guard\t0"] != "17" or
                    values["Duplicate\t0"] != "127" or
                    values["Duplicate\t2"] != ("131" if variant == "twin" else "19") or
                    (not conflict and any("\tE" in row for row in expected)) or
                    (conflict and (
                        values["Argument\t0"] != ("-2001" if debug else "-1000") or
                        values["Guard\t2"] != "103" or
                        any(values[f"Propagate\t{x}"] != "E6" for x in INPUTS)))):
                raise ValueError(f"Missing .NET control behavior in {leaf}")
            rows += len(expected)
            if not native:
                continue
            result = subprocess.run([native, leaf / "Slots.dll", *ENTRIES], capture_output=True,
                                    encoding="utf-8", timeout=180)
            (leaf / "native.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")
            (leaf / "native.err").write_text(result.stderr, encoding="utf-8")
            actual = result.stdout.splitlines()
            if (result.returncode != int(any("\tE" in row for row in actual)) or
                    [row.rpartition("\t")[0] for row in actual] != keys):
                raise ValueError(f"Native probe failed {leaf} exit={result.returncode}")
            diff = [a + "\t" + b.rpartition("\t")[2] for a, b in zip(expected, actual, strict=True) if a != b]
            if not diff and conflict:
                diagnostic = "IL_0001: System.Runtime.AmbiguousImplementationException [Slots.dll!Timing.Go]"
                if result.stderr.count(diagnostic) != len(INPUTS):
                    raise ValueError(f"Wrong uncaught exception type in {leaf}")
            (leaf / "difference.tsv").write_text("".join(row + "\n" for row in diff), encoding="utf-8")
            if diff:
                print(config, variant, len(diff), "first", diff[0])
            failures += len(diff)
    checked = 0
    if native:
        for config in CONFIGS:
            reference = (out / config / "legal/reference.tsv").read_text(encoding="utf-8").splitlines()
            for variant, (entry, status, reason) in INVALID.items():
                leaf = out / config / variant
                # The public probe checks the untouched output sentinel on
                # every error. Execute a legal entry on the same image next.
                result = subprocess.run([native, leaf / "Slots.dll", entry, "Default"],
                                        capture_output=True, encoding="utf-8", timeout=180)
                (leaf / "native.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")
                (leaf / "native.err").write_text(result.stderr, encoding="utf-8")
                expected = [f"{entry}\t{x}\tE{status}" for x in INPUTS] + reference[:len(INPUTS)]
                if (result.returncode != 1 or result.stdout.splitlines() != expected or
                        result.stderr.count(reason) != len(INPUTS)):
                    raise ValueError(f"Unexpected rejection or recovery {leaf} {result.stderr}")
                checked += len(INPUTS)
    print(f"reference={rows} native={rows if native else 0} differences={failures} "
          f"rejections={checked} recoveries={checked}")
    return failures


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--patch", type=Path, default=HERE / "timing_patch.cs.in")
    args = parser.parse_args()
    if not args.out and not args.replay:
        if not args.native:
            parser.error("provide --native PROBE or a directory with --out or --replay")
        with tempfile.TemporaryDirectory(prefix="NovaCLR-static_method_slots-") as folder:
            out = Path(folder) / "inputs"
            generate(out, args.patch.resolve(strict=True))
            failures = compare(out, args.native.resolve(strict=True))
        raise SystemExit(1 if failures else 0)
    if args.out:
        generate(args.out.resolve(), args.patch.resolve(strict=True))
    if compare((args.out or args.replay).resolve(), args.native.resolve(strict=True) if args.native else None):
        raise SystemExit(1)
