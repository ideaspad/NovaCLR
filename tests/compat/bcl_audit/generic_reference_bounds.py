"""TASK-027. Distinct TypeDef RIDs at and beyond the closed local reference projection."""
import argparse
from pathlib import Path
import re
import subprocess

from decimal_cases import INPUTS, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


def source():
    def holder(name):
        return (f"public sealed class {name}<T> {{ public T Item; "
                f"public {name}(T item) {{ Item = item; }} }}\n")

    def payload(name):
        return (f"public sealed class {name} {{ public int Number; "
                f"public {name}(int n) {{ Number = n; }} }}\n")

    def fillers(start, end):
        return "".join(f"internal interface I{i} {{ }}\n" for i in range(start, end))

    # <Module> is RID 1. Both large definitions would collide with earlier
    # definitions if the packed TypeDef pair silently truncated either RID.
    text = "using System;\n" + holder("Box") + payload("Low")
    text += fillers(4, 2046) + holder("Near") + payload("Last")
    text += fillers(2048, 2050) + holder("HighBox") + payload("High")
    text += """public static class Entry
{
    public static int Small(int x) => new Box<Low>(new Low(x)).Item.Number;
    public static int Edge(int x) => new Box<Last>(new Last(~x)).Item.Number;
    public static int Both(int x) => new Near<Last>(new Last(x + 9)).Item.Number;
    public static int WideArgument(int x) => new Box<High>(new High(x + 3)).Item.Number;
    public static int WideOwner(int x) => new HighBox<Low>(new Low(x + 5)).Item.Number;
    public static int LargeClass(int x) => new High(x + 7).Number;
    public static int Primitive(int x) => new HighBox<int>(x + 11).Item;
    private static void Write(Converter<int, int> f)
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\\t" + string.Join("\\t", Array.ConvertAll(xs, f)));
    }
    public static void Main()
    {
        Type[] types = [typeof(Box<>), typeof(Low), typeof(Near<>), typeof(Last), typeof(HighBox<>), typeof(High)];
        foreach (var type in types) Console.Error.WriteLine(type.MetadataToken & 0xffffff);
"""
    names = re.findall(r"public static int (\w+)\(int x\)", text)
    return text + "".join(f"        Write({n});\n" for n in names) + "    }\n}\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("runtime", "hosts", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    caller = build(out / "caller", "ReferenceFieldBounds", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, cwd=out, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "rids.tsv").write_bytes(oracle.stderr)
    require(list(map(int, oracle.stderr.splitlines())) == [2, 3, 2046, 2047, 2050, 2051], "TypeDef positions")
    values = {row[0]: list(map(int, row[1:])) for row in
              (line.split("\t") for line in oracle.stdout.decode("ascii").splitlines())}
    require(len(values) == 7 and all(len(v) == len(INPUTS) for v in values.values()), "oracle shape")
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        require(not managed.stat().st_size, label + " unexpected linked calls")
        for name, answers in values.items():
            expected = [(v, 0) for v in answers]
            if name in ("WideArgument", "WideOwner"):
                expected = [(2147483647 if v == -2147483648 else -2147483648, 5) for v in answers]
                require(not any(r[4] == "Entry::" + name for r in events), label + " truncated " + name)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        print(label, "PASS 25 boundary and adjacent rows, 10 out-of-range identities rejected")


if __name__ == "__main__":
    main()
