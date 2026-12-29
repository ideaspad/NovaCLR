"""Check the NovaCLR live-image limit separately from the .NET differential suite."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from verify import INPUTS, array, build, run


SOURCE = r"""using System;
using System.IO;
using System.Runtime.Loader;

public static class LiveScope
{
    private static byte[] Left()
    {
        /*LEFT*/
    }

    public static int Live(int x)
    {
        var owner = new AssemblyLoadContext("keep-live", false);
        var assembly = owner.LoadFromStream(new MemoryStream(Left()));
        if (assembly.IsCollectible || AssemblyLoadContext.GetLoadContext(assembly) != owner)
            return -42;
        return x ^ 1;
    }

    public static int Boundary(int x)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return Live(x);
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        for (int n = 0; n < 51; ++n)
            Console.WriteLine("LiveScope\tLive\t" + string.Join("\t", Array.ConvertAll(inputs, Live)));
        Console.WriteLine("LiveScope\tBoundary\t" + string.Join("\t", Array.ConvertAll(inputs, Boundary)));
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        int count = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == "StreamPayload, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null")
                ++count;
        Console.WriteLine(count);
    }
}
"""


def check(work, inputs, native):
    payload = (inputs / "left/bin/Release/net10.0/StreamPayload.dll").read_bytes()
    if not payload.startswith(b"MZ") or len(payload) > 16384:
        raise ValueError("expected a payload built by verify.py")
    caller = build(work / "caller", "LiveScope", SOURCE.replace("/*LEFT*/", array(payload)))
    lines = run(work, "dotnet", "--fx-version", "10.0.14", caller)
    (work / "reference.log").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    values = "\t".join(str(x ^ 1) for x in INPUTS)
    expected_rows = [f"LiveScope\tLive\t{values}"] * 51 + [f"LiveScope\tBoundary\t{values}"]
    if lines != ["10.0.14", *expected_rows, "260"]:
        raise ValueError("expected 260 distinct noncollectible assemblies after collection")
    print("Microsoft .NET 10.0.14 retained 260 images", flush=True)
    cases = work / "cases.tsv"
    cases.write_text("\n".join(lines[1:-1]) + "\n", encoding="utf-8", newline="\n")

    # Use one ABI context throughout. The first 51 groups contain 255 successes.
    # In the last group x=0 must succeed and only the remaining four may fail.
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run([native, caller, cases], cwd=work, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=200)
    (work / "native.log").write_text(result.stdout, encoding="utf-8", newline="\n")
    lines = result.stdout.splitlines()
    failures = [line for line in lines if " input=" in line]
    expected = [f"LiveScope::Boundary input={x} expected={x ^ 1} actual=-2147483648 status=7"
                for x in INPUTS[1:]]
    if (result.returncode != 1 or failures != expected or lines.count("PASS LiveScope::Live 5") != 51
            or sum("embedded assembly limit" in line for line in lines) != 4
            or lines.count("NovaCLR priority methods=52 rows=260 exceptions=0") != 1
            or "sentinel overwritten" in result.stdout):
        raise RuntimeError(f"unexpected live-image policy result\n{result.stdout}")
    print("NovaCLR accepted 256 images and rejected 257 through 260 with status 7")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True, help="retained verify.py output directory")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        folder = args.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="novaclr-live-limit-"))
    print("Evidence directory", folder, flush=True)
    check(folder, args.inputs.resolve(strict=True), args.native.resolve(strict=True))
