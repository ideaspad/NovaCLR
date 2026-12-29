"""Generate independent .NET 10.0.14 Windows x64 static interface timing controls.

Python 3.11 and .NET SDK 10.0.403. Run from the checkout root:
python -B tests/compat/interfaces/dispatch_timing.py --out NEW
Build dispatch_timing.cpp with the scalar library and docs/contracts on
the include path. Pass --native PROBE to compare the exact same files,
or --replay NEW --native PROBE to rerun the comparison on retained inputs.
Returned values encode the observed exception and the counter visible to
the outer caller. Generation never modifies an existing assembly.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HEAD = """
using System;
using System.Runtime;
using System.Runtime.CompilerServices;
public interface IRoot<T>
{
    static virtual int Apply(int value) => 300 + value;
    static virtual int Pair(int a, int b) => 300 + a - b;
}
public interface ILeft : IRoot<int>
{
    static int IRoot<int>.Apply(int value) => 100 + value;
    static int IRoot<int>.Pair(int a, int b) => 100 + a - b;
}
public interface IRight : IRoot<int>
{
    static int IRoot<int>.Apply(int value) => 200 + value;
    static int IRoot<int>.Pair(int a, int b) => 200 + a - b;
}
public interface IMarker { }
public struct Choice : ILeft, IMarker { }
public static class Timing
{
    static int trace;
    [MethodImpl(MethodImplOptions.NoInlining)]
    static int Touch(int x) { trace = trace * 10 + 1; return 12 / x; }
    [MethodImpl(MethodImplOptions.NoInlining)]
    static int Forward<T>(int y) where T : struct, IRoot<int> => T.Apply(y);
    static int Inline<T>(int y) where T : struct, IRoot<int> => T.Apply(y);
"""

CASES = {
    "Argument": "return T.Apply(Touch(x));",
    "Division": "return T.Apply(12 / x);",
    "Statement": "int y = Touch(x); trace += 20; return T.Apply(y);",
    "Before": "trace = 2; return T.Apply(Touch(x));",
    "Guard": "trace = 2; if (x == 0) return 7; return T.Apply(Touch(x));",
    "Join": "int y = Touch(x); if (y < 0) trace += 20; else trace += 30; return T.Apply(y);",
    "Bypass": "int y = Touch(x); if (y < 0) return 17; trace += 40; return T.Apply(y);",
    "Indirect": "return Forward<T>(Touch(x));",
    "Inlineable": "return Inline<T>(Touch(x));",
    "LocalCatch": ("try { return T.Apply(Touch(x)); } "
                   "catch (AmbiguousImplementationException) { trace += 50; return 9; }"),
    "PairCalls": "return T.Pair(Touch(x), Touch(x + 2));",
    "PairRight": "return T.Pair(12 / x, Touch(x + 2));",
    "PairLeft": "return T.Pair(Touch(x + 2), 12 / x);",
    "PairSplit": "return T.Pair(Touch(x), x > 0 ? 1 : Touch(x + 2));",
    "PriorStack": "return Touch(x) + T.Apply(Touch(x + 2));",
    "PriorDivide": "return 12 / x + T.Apply(Touch(x + 2));",
    "Branch": "return T.Apply(x > 0 ? 1 : Touch(x));",
    "Nested": "return T.Apply(T.Apply(Touch(x)));",
    "Finally": "try { return T.Apply(Touch(x)); } finally { trace += 70; }",
    "AfterTry": "int y; try { y = Touch(x); } finally { trace += 70; } return T.Apply(y);",
    "Filter": ("try { return T.Apply(Touch(x)); } "
               "catch (AmbiguousImplementationException) when (trace == 1) { return 8; }"),
    "IndirectCatch": ("try { return Forward<T>(Touch(x)); } "
                      "catch (AmbiguousImplementationException) { trace += 50; return 9; }"),
}
INPUTS = (-2, 0, 2)

# Captured on Microsoft.NETCore.App 10.0.14 Windows x64. Keep the control,
# conflicting optimized and conflicting debug rows separate. Each triple
# is in INPUTS order. The native probe receives no expected values.
OBSERVED = {
    "Argument":   ((94001, -2001, 106001), (-1000, -1000, -1000), (-1001, -2001, -1001)),
    "Division":   ((94000, -2000, 106000), (-1000, -1000, -1000), (-1000, -1000, -1000)),
    "Statement":  ((94021, -2001, 106021), (-1021, -2001, -1021), (-1021, -2001, -1021)),
    "Before":     ((94021, -2021, 106021), (-1002, -1002, -1002), (-1021, -2021, -1021)),
    "Guard":      ((94021,  7002, 106021), (-1002,  7002, -1002), (-1021,  7002, -1021)),
    "Join":       ((94021, -2001, 106031), (-1021, -2001, -1031), (-1021, -2001, -1031)),
    "Bypass":     ((17001, -2001, 106041), (17001, -2001, -1041), (17001, -2001, -1041)),
    "Indirect":   ((94001, -2001, 106001), (-1001, -2001, -1001), (-1001, -2001, -1001)),
    "Inlineable": ((94001, -2001, 106001), (-1001, -2001, -1001), (-1001, -2001, -1001)),
    "LocalCatch": ((94001, -2001, 106001), ( 9050,  9050,  9050), ( 9051, -2001,  9051)),
    "PairCalls":  ((-2011, -2001, 103011), (-1001, -2001, -1001), (-2011, -2001, -1011)),
    "PairRight":  ((-2001, -2000, 103001), (-1000, -2000, -1000), (-2001, -2000, -1001)),
    "PairLeft":   ((-2001, -2001,  97001), (-1000, -1000, -1000), (-2001, -1001, -1001)),
    "PairSplit":  ((-2011, -2001, 105001), (-2011, -2001, -1001), (-2011, -2001, -1001)),
    "PriorStack": ((-2011, -2001, 109011), (-1001, -2001, -1001), (-2011, -2001, -1011)),
    "PriorDivide": ((-2001, -2000, 109001), (-1000, -2000, -1000), (-2001, -2000, -1001)),
    "Branch":     ((94001, -2001, 101000), (-1001, -2001, -1000), (-1001, -2001, -1000)),
    "Nested":     ((194001, -2001, 206001), (-1000, -1000, -1000), (-1001, -2001, -1001)),
    "Finally":    ((94071, -2071, 106071), (-1070, -1070, -1070), (-1071, -2071, -1071)),
    "AfterTry":   ((94071, -2071, 106071), (-1071, -2071, -1071), (-1071, -2071, -1071)),
    "Filter":     ((94001, -2001, 106001), (-1000, -1000, -1000), (8001, -2001, 8001)),
    "IndirectCatch": ((94001, -2001, 106001), (9051, -2001, 9051), (9051, -2001, 9051)),
}


def source():
    code = [HEAD]
    main = ["    public static void Main()", "    {",
            '        Console.Error.WriteLine(typeof(IRight).IsAssignableFrom(typeof(Choice)) ? "conflict" : "legal");']
    for name, body in CASES.items():
        code.append(f"""
    [MethodImpl(MethodImplOptions.NoInlining)]
    static int {name}Body<T>(int x) where T : struct, IRoot<int> {{ {body} }}
    public static int {name}(int x)
    {{
        trace = 0;
        try {{ int result = {name}Body<Choice>(x); return 1000 * result + trace; }}
        catch (AmbiguousImplementationException) {{ return -1000 - trace; }}
        catch (DivideByZeroException) {{ return -2000 - trace; }}
    }}
""")
        for value in INPUTS:
            main.append(f'        Console.WriteLine("{name}\\t{value}\\t" + {name}({value}));')
    return "\n".join([*code, *main, "    }", "}", ""])


def build(out):
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet is required")
    root = Path(dotnet).resolve().parent
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    common = [dotnet, compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
              "-deterministic+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    out.mkdir(parents=True)
    (out / "Host.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    (out / "Timing.cs").write_text(source(), encoding="utf-8")
    patch = Path(__file__).resolve().with_name("timing_patch.cs.in")
    subprocess.run([*common, "-out:Patch.dll", patch], cwd=out, check=True, timeout=180)
    runtime = [dotnet, "exec", "--runtimeconfig", out / "Host.runtimeconfig.json"]
    for build, flag in (("debug", "-optimize-"), ("release", "-optimize+")):
        folder = out / build
        for variant in ("legal", "conflict", "toggle"):
            (folder / variant).mkdir(parents=True)
        subprocess.run([*common, flag, "-out:Legal.dll", out / "Timing.cs"],
                       cwd=folder / "legal", check=True, timeout=180)
        with (folder / "il.tsv").open("xb") as log:
            subprocess.run([*runtime, out / "Patch.dll", "legal/Legal.dll", "conflict/Legal.dll", "toggle/Legal.dll"],
                           cwd=folder, stdout=log, check=True, timeout=60)
        for variant in ("legal", "conflict", "toggle"):
            leaf = folder / variant
            for jit, fields in (("default", {}), ("full", {"DOTNET_TieredCompilation": "0"}),
                                ("min", {"DOTNET_TieredCompilation": "0", "COMPlus_JITMinOpts": "1"})):
                env = {k: v for k, v in os.environ.items() if k.upper() not in {
                    "DOTNET_TIEREDCOMPILATION", "COMPLUS_TIEREDCOMPILATION", "COMPLUS_JITMINOPTS", "DOTNET_JITMINOPTS"}}
                result = subprocess.run([*runtime, "Legal.dll"], cwd=leaf, check=True, timeout=60,
                                        capture_output=True, encoding="utf-8", env={**env, **fields})
                if result.stderr.strip() != ("legal" if variant == "legal" else "conflict"):
                    raise ValueError(f"Unexpected runtime assembly selection {result.stderr}")
                (leaf / f"{jit}.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")


def compare(out, native):
    failures = 0
    rows = 0
    for build_name in ("debug", "release"):
        for variant in ("legal", "conflict", "toggle"):
            leaf = out / build_name / variant
            expected = (leaf / "default.tsv").read_text(encoding="utf-8").splitlines()
            keys = [f"{name}\t{x}" for name in CASES for x in INPUTS]
            debug = (build_name == "debug") != (variant == "toggle")
            column = 0 if variant == "legal" else (2 if debug else 1)
            captured = [f"{name}\t{x}\t{value}" for name in CASES
                        for x, value in zip(INPUTS, OBSERVED[name][column], strict=True)]
            if expected != captured:
                raise ValueError(f"Invalid reference rows {leaf}")
            for jit in ("full", "min"):
                other = (leaf / f"{jit}.tsv").read_text(encoding="utf-8").splitlines()
                if expected != other:
                    raise ValueError(f"JIT reference differs {leaf}/{jit}")
            rows += len(expected)
            if not native:
                continue
            result = subprocess.run([native, leaf / "Legal.dll", *CASES], capture_output=True,
                                    encoding="utf-8", timeout=180)
            (leaf / "native.err").write_text(result.stderr, encoding="utf-8")
            (leaf / "native.tsv").write_text(result.stdout, encoding="utf-8", newline="\n")
            actual = result.stdout.splitlines()
            if (result.returncode != int(any("\tE" in line for line in actual)) or
                    [line.rpartition("\t")[0] for line in actual] != keys):
                raise ValueError(f"Native probe failed {leaf} exit={result.returncode}")
            diff = [a + "\t" + b.split("\t")[-1] for a, b in zip(expected, actual) if a != b]
            (leaf / "difference.tsv").write_text("".join(s + "\n" for s in diff), encoding="utf-8")
            if diff:
                print(build_name, variant, len(diff), "first", diff[0])
            failures += len(diff)
    print(f"reference={rows * 3} native={rows if native else 0} differences={failures}")
    return failures


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    parser.add_argument("--native", type=Path)
    args = parser.parse_args()
    if not args.out and not args.replay:
        if not args.native:
            parser.error("provide --native PROBE or a directory with --out or --replay")
        with tempfile.TemporaryDirectory(prefix="NovaCLR-dispatch_timing-") as folder:
            out = Path(folder) / "inputs"
            build(out)
            failures = compare(out, args.native.resolve(strict=True))
        raise SystemExit(1 if failures else 0)
    if args.out:
        build(args.out.resolve())
    if compare((args.out or args.replay).resolve(), args.native.resolve() if args.native else None):
        raise SystemExit(1)
