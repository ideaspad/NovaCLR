"""Microsoft Int32 Sum inputs below the 32-element AVX2 threshold.

Run python -B tests/compat/bcl_audit/short_sum.py --out NEW with Python 3.11,
Windows x64 AVX2 and SDK 10.0.403. Exit zero requires .NET 10.0.14 array/list
agreement in both modes. No NovaCLR code runs here.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


SOURCE = r"""
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Runtime.Intrinsics.X86;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64)
    throw new PlatformNotSupportedException();
Console.Error.WriteLine($"{Environment.Version} {Vector.IsHardwareAccelerated} {Vector<int>.Count} {Avx2.IsSupported}");
Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
Console.Error.WriteLine(typeof(int).Assembly.Location);

static (string Status, int Value) Measure(IEnumerable<int> source)
{
    try { return ("ok", Enumerable.Sum(source)); }
    catch (OverflowException error) { return ("overflow", error.HResult); }
}

while (Console.ReadLine() is string input)
{
    string[] fields = input.Split('\t');
    int[] values = fields[1].Length == 0 ? [] : Array.ConvertAll(fields[1].Split(','), int.Parse);
    var list = new List<int>(values.Length + 3);
    list.AddRange(values);
    var arrayResult = Measure(values);
    var listResult = Measure(list);
    if (arrayResult != listResult)
        throw new InvalidOperationException($"{fields[0]} array={arrayResult} list={listResult}");
    Console.WriteLine($"{fields[0]}\t{arrayResult.Status}\t{arrayResult.Value}\t{string.Join(',', values)}");
}
"""


def _inputs():
    yield "ShortEmpty", ()
    for value in (0, 1, -1, -2147483648, 2147483647):
        yield f"ShortOne_{value}", (value,)
    for n in range(2, 32):
        yield f"ShortMixed{n}", tuple((i + 1) ** 3 * (-1) ** i for i in range(n))
        for sign, step, limit in (("Pos", 1, 2147483647), ("Neg", -1, -2147483648)):
            pad = (0,) * (n - 2)
            yield f"ShortExact{sign}{n}", (limit - step,) + pad + (step,)
            yield f"ShortTail{sign}{n}", (limit,) + pad + (step,)
            if n >= 3:
                # Swap the last two nonzero terms. Only one ordering overflows
                # before cancellation, even though the mathematical totals agree.
                gap = (0,) * (n - 3)
                yield f"ShortEarly{sign}{n}", (limit, step) + gap + (-step,)
                yield f"ShortCancel{sign}{n}", (limit, -step) + gap + (step,)


def _measure(out, dotnet, payload, software):
    mode = "short_software" if software else "short_default"
    env = os.environ.copy()
    if software:
        env["DOTNET_EnableHWIntrinsic"] = "0"
    run = subprocess.run([dotnet, "Short.dll"], cwd=out / "short_oracle", env=env,
                         input=payload, text=True, capture_output=True, timeout=60)
    (out / f"{mode}.tsv").write_text(run.stdout, encoding="utf-8")
    (out / f"{mode}.txt").write_text(run.stderr, encoding="utf-8")
    if run.returncode:
        raise RuntimeError(f"{mode} failed ({run.returncode}) {run.stderr}")
    banner, linq, core = run.stderr.splitlines()
    flags = "False 4 False" if software else "True 8 True"
    runtime = Path(linq).parent
    if banner != f"{PATCH} {flags}" or [Path(linq), Path(core)] != [runtime / name for name in IMAGES]:
        raise ValueError(run.stderr)
    check_files(runtime, IMAGES)
    rows = {}
    for (name, values), line in zip(_inputs(), run.stdout.splitlines(), strict=True):
        key, status, result, data = line.split("\t")
        actual = tuple(map(int, data.split(","))) if data else ()
        if key != name or name in rows or actual != values:
            raise ValueError(f"Short Sum input drift at {name} {line}")
        expected = "overflow" if name.startswith(("ShortTail", "ShortEarly")) else "ok"
        if status != expected or (status == "overflow" and result != "-2146233066"):
            raise ValueError(f"Unexpected Short Sum outcome {line}")
        rows[name] = (values, status, int(result))
    return rows


def generate(out: Path) -> dict[str, tuple[tuple[int, ...], str, int]]:
    """Create short_oracle under out and return ordered inputs and measured results."""
    dotnet = shutil.which("dotnet")
    if not dotnet:
        raise FileNotFoundError("dotnet is required")
    root = Path(dotnet).resolve().parent
    compiler = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    oracle = out / "short_oracle"
    oracle.mkdir(parents=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (oracle / "Short.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    (oracle / "Short.cs").write_text(SOURCE, encoding="utf-8")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14",
                    "-optimize+", "-warnaserror+", "-out:Short.dll",
                    *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], "Short.cs"],
                   cwd=oracle, check=True, timeout=120)
    payload = "".join(f"{k}\t{','.join(map(str, v))}\n" for k, v in _inputs())
    rows = _measure(out, dotnet, payload, False)
    if rows != _measure(out, dotnet, payload, True):
        raise ValueError("Default/software short Sum results differ")
    if len(rows) != 272 or {len(v[0]) for v in rows.values()} != set(range(32)):
        raise ValueError("Incomplete short Sum inputs")
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    results = generate(parser.parse_args().out)
    overflow = sum(status == "overflow" for _, status, _ in results.values())
    print(f".NET {PATCH} array/list, default/software: {len(results)} matched, {overflow} overflow")
