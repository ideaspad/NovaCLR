"""Check local static defaults against Microsoft .NET 10.0.14 Windows x64.

Python 3.11, SDK 10.0.403, and dispatch_timing.cpp linked with NovaCLR.
For CTest, run with --native PROBE alone to generate, compare and remove
one private temporary directory. To preserve the evidence instead, run
python -B tests/compat/interfaces/static_defaults.py --out NEW --native PROBE
or use --replay NEW --native PROBE on saved inputs. Without --native only
the independent Microsoft controls run. Nonzero exit indicates a failure.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ENTRIES = (
    "Base", "Branch", "GenericBranch", "Overload", "Diamond", "Explicit", "Implicit", "Ordinary",
    "Rebound", "Value", "Superior", "Self", "Cycle", "Reverse", "Project", "Bound", "Override",
    "Abstract", "AbstractOwner", "ProtectedRoot", "ProtectedDefault", "ProtectedFinal",
    "ReadThenWrite", "DefaultWrite", "ExplicitWrite", "SameType", "Guard", "Argument",
)
INPUTS = (-2, 0, 2)
CONFIGS = ("release", "debug")
VARIANTS = ("legal", "conflict", "toggle")
INVALID = {
    "owner": ("Branch", 3, "invalid static MethodImpl"),
    "signature": ("Overload", 3, "invalid static MethodImpl"),
    "access": ("ProtectedRoot", 5, "inaccessible protected static interface slot"),
}


def generate(out, patch):
    dotnet = Path(shutil.which("dotnet") or "dotnet").resolve(strict=True)
    compiler = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    common = [dotnet, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
              "-deterministic+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    out.mkdir(parents=True)
    (out / "Host.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    host = [dotnet, "exec", "--runtimeconfig", out / "Host.runtimeconfig.json"]
    for target, source in (("Patch", patch), ("Variants", HERE / "static_default_variants.cs.in")):
        subprocess.run([*common, f"-out:{target}.dll", source], cwd=out, check=True, timeout=180)
    for config in CONFIGS:
        folder = out / config
        for name in (*VARIANTS, *INVALID):
            (folder / name).mkdir(parents=True)
        flag = "-optimize+" if config == "release" else "-optimize-"
        subprocess.run([*common, flag, "-out:legal/Defaults.dll", HERE / "static_defaults.cs.in"],
                       cwd=folder, check=True, timeout=180)
        with (folder / "il.tsv").open("xb") as log:
            subprocess.run([*host, out / "Patch.dll", *(f"{v}/Defaults.dll" for v in VARIANTS)],
                           cwd=folder, check=True, stdout=log, timeout=120)
        with (folder / "metadata.tsv").open("xb") as log:
            subprocess.run([*host, out / "Variants.dll", "legal/Defaults.dll"],
                           cwd=folder, check=True, stdout=log, timeout=120)
        for name in VARIANTS:
            leaf = folder / name
            result = subprocess.run([*host, "Defaults.dll"], cwd=leaf, check=True, capture_output=True,
                                    encoding="utf-8", timeout=120)
            if result.stderr.strip() != ("legal" if name == "legal" else "conflict"):
                raise ValueError(f"Wrong runtime assembly selection {leaf} {result.stderr}")
            (leaf / "reference.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")


def run_native(probe, leaf, names):
    result = subprocess.run([probe, leaf / "Defaults.dll", *names], capture_output=True,
                            encoding="utf-8", timeout=180)
    (leaf / "native.err").write_text(result.stderr, encoding="utf-8")
    (leaf / "native.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")
    actual = result.stdout.splitlines()
    keys = [f"{name}\t{x}" for name in names for x in INPUTS]
    if (result.returncode != int(any("\tE" in row for row in actual)) or
            [row.rpartition("\t")[0] for row in actual] != keys):
        raise ValueError(f"Native probe failed {leaf} exit={result.returncode}")
    return actual, result.stderr


def compare(out, probe):
    rows = differences = rejected = 0
    keys = [f"{name}\t{x}" for name in ENTRIES for x in INPUTS]
    for config in CONFIGS:
        folder = out / config
        controls = {}
        for name in VARIANTS:
            leaf = folder / name
            reference = (leaf / "reference.tsv").read_text(encoding="utf-8").splitlines()
            if [row.rpartition("\t")[0] for row in reference] != keys:
                raise ValueError(f"Missing or reordered reference entries {leaf}")
            values = {row.rpartition("\t")[0]: row.rpartition("\t")[2] for row in reference}
            controls[name] = values
            faults = {key for key, value in values.items() if value.startswith("E")}
            conflicts = {f"{entry}\t{x}" for entry in ("Branch", "GenericBranch") for x in INPUTS}
            if faults != (set() if name == "legal" else conflicts) or values["Guard\t0"] != "127":
                raise ValueError(f"Unexpected control behavior {leaf}")
            if name != "legal" and any(values[key] != "E6" for key in conflicts):
                raise ValueError(f"Unexpected ambiguity type {leaf}")
            if (values["ReadThenWrite\t-2"] != "-211" or values["ReadThenWrite\t0"] != "107" or
                    values["DefaultWrite\t0"] != "101" or values["ExplicitWrite\t0"] != "113"):
                raise ValueError(f"Missing distinct conversion outcomes {leaf}")
            rows += len(reference)
            if not probe:
                continue
            actual, errors = run_native(probe, leaf, ENTRIES)
            diff = [a + "\t" + b.rpartition("\t")[2] for a, b in zip(reference, actual, strict=True) if a != b]
            (leaf / "difference.tsv").write_text("".join(row + "\n" for row in diff), encoding="utf-8")
            if diff:
                print(config, name, len(diff), "first", diff[0])
            elif name != "legal":
                for caller in ("Offset", "Transform"):
                    reason = f"IL_0001: System.Runtime.AmbiguousImplementationException [Defaults.dll!Timing.{caller}]"
                    if errors.count(reason) != len(INPUTS):
                        raise ValueError(f"Wrong uncaught exception {leaf} {caller}")
            differences += len(diff)
        if controls["conflict"]["Argument\t0"] == controls["toggle"]["Argument\t0"]:
            raise ValueError(f"Missing timing controls {folder}")
        if not probe:
            continue
        for name, (entry, status, reason) in INVALID.items():
            leaf = folder / name
            actual, errors = run_native(probe, leaf, [entry, "Cycle"])
            expected = [f"{entry}\t{x}\tE{status}" for x in INPUTS]
            for x in INPUTS:
                key = f"Cycle\t{x}"
                expected.append(key + "\t" + controls["legal"][key])
            if actual != expected or errors.count(reason) != len(INPUTS):
                raise ValueError(f"Unexpected rejection or recovery {leaf}\n{errors}")
            rejected += len(INPUTS)
    print(f"reference={rows} native={rows if probe else 0} differences={differences} "
          f"rejections={rejected} recoveries={rejected}")
    return differences


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--patch", type=Path, default=HERE / "timing_patch.cs.in")
    args = parser.parse_args()
    probe = args.native.resolve(strict=True) if args.native else None
    if args.out or args.replay:
        out = (args.out or args.replay).resolve()
        if args.out:
            generate(out, args.patch.resolve(strict=True))
        failures = compare(out, probe)
    else:
        if not probe:
            parser.error("provide --native PROBE or a directory with --out or --replay")
        with tempfile.TemporaryDirectory(prefix="NovaCLR-static-defaults-") as folder:
            out = Path(folder) / "inputs"
            generate(out, args.patch.resolve(strict=True))
            failures = compare(out, probe)
    if failures:
        raise SystemExit(1)
