"""Observable writes before a throwing BCL call must not be replayed."""
import argparse
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
SOURCE = """
public static class WriteCases
{
    private static int writes;
    public static int Once(int input)
    {
        writes = 0;
        var values = new[] { int.MaxValue, 1 };
        try
        {
            writes++;
            return Enumerable.Sum(values);
        }
        catch (OverflowException)
        {
            return writes;
        }
    }

    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("WriteCases\\tOnce\\t" + string.Join("\\t", inputs.Select(Once)));
    }
}
"""


def check_trace(trace):
    rows = [line.split("\t") for line in trace.read_text(encoding="ascii").splitlines()]
    sequence = [(row[1], row[2], row[3]) for row in rows]
    expected = [
        ("IL_0001", "80", "04000001"),  # reset
        ("IL_0019", "7E", "04000001"),
        ("IL_0020", "80", "04000001"),  # increment
        ("IL_0026", "28", "0A00000D"),
        ("IL_0026", "1002F", "00000006"),  # LinqArray / Sum
        ("IL_002F", "7E", "04000001"),  # read in catch
    ]
    if sequence != expected * 5 or any(row[0] != "WriteCases::Once" for row in rows):
        raise ValueError("unexpected writes or Sum dispatch sequence")


def check(hosts, out):
    out.mkdir(parents=True)
    shutil.copyfile(HERE / "Routes.csproj", out / "Effect.csproj")
    (out / "Effect.cs").write_text(SOURCE, encoding="utf-8")
    subprocess.run(["dotnet", "build", "Effect.csproj", "-c", "Release", "-p:NuGetAudit=false"],
                   cwd=out, check=True, timeout=240)
    dll = out / "bin/Release/net10.0/Effect.dll"
    cases = out / "one.tsv"
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll], timeout=60)
    if oracle.splitlines() != [b"WriteCases\tOnce\t1\t1\t1\t1\t1"]:
        raise ValueError("reference write count")
    cases.write_bytes(oracle)
    trace = out / "trace.tsv"
    for host, extra in (("priority_plain", []), ("bcl_audit_host", [trace])):
        result = subprocess.check_output([hosts / (host + ".exe"), dll, cases, *extra], timeout=90)
        if result.splitlines() != [b"PASS WriteCases::Once 5", b"NovaCLR priority methods=1 rows=5 exceptions=0"]:
            raise ValueError("write count differs")
    check_trace(trace)
    print("One observable write and one Sum dispatch per input; overflow caught")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    options = parser.parse_args()
    check(options.hosts.resolve(), options.out.resolve())
