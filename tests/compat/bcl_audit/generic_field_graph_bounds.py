"""TASK-027. TypeDef limits for H<G<P>> layouts and array identities.

python -B generic_field_graph_bounds.py --runtime FX --hosts HOSTS --out NEW
Requires SDK 10.0.403, .NET 10.0.14 x64 and matching plain/audit hosts.
Exit 0 requires distinct IDs and rejection before dispatch for out-of-range cases.
"""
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

    # The three out-of-range definitions differ by 128 from the first
    # declarations. Their low seven bits would otherwise alias valid graphs.
    text = "using System;\n" + holder("Box") + holder("Inner") + payload("Low")
    text += fillers(5, 95) + payload("End") + payload("Beyond")
    text += fillers(97, 127) + holder("Limit") + holder("Extra")
    text += fillers(129, 130) + holder("HighBox") + holder("HighInner") + payload("High")
    text += """public static class Entry
{
    public static int Small(int x) => new Box<Inner<Low>>(new Inner<Low>(new Low(x))).Item.Item.Number;
    public static int Full(int x) => new Limit<Limit<End>>(new Limit<End>(new End(~x))).Item.Item.Number;
    public static int Top(int x) => new Limit<Limit<int>>(new Limit<int>(x + 7)).Item.Item;
    public static int WideLeaf(int x) => new Box<Inner<Beyond>>(new Inner<Beyond>(new Beyond(x))).Item.Item.Number;
    public static int WideOuter(int x) => new Extra<Inner<int>>(new Inner<int>(x)).Item.Item;
    public static int WideInner(int x) => new Box<Extra<int>>(new Extra<int>(x)).Item.Item;
    public static int WrapLeaf(int x) => new Box<Inner<High>>(new Inner<High>(new High(x))).Item.Item.Number;
    public static int WrapOuter(int x) => new HighBox<Inner<Low>>(new Inner<Low>(new Low(x))).Item.Item.Number;
    public static int WrapInner(int x) => new Box<HighInner<Low>>(new HighInner<Low>(new Low(x))).Item.Item.Number;
    public static int Ordinary(int x) => new HighBox<High>(new High(x + 5)).Item.Number;
    public static int Scalar(int x) => new HighInner<int>(x + 11).Item;
    public static int MaximumArray(int x)
    {
        var a = new Limit<Limit<End>>[] { new Limit<Limit<End>>(new Limit<End>(new End(x))) };
        GC.Collect();
        return a[0].Item.Item.Number;
    }
    private static void Write(Converter<int, int> f)
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\\t" + string.Join("\\t", Array.ConvertAll(xs, f)));
    }
    public static void Main()
    {
        Type[] types = [typeof(Box<>), typeof(Inner<>), typeof(Low), typeof(End), typeof(Beyond), typeof(Limit<>),
                        typeof(Extra<>), typeof(HighBox<>), typeof(HighInner<>), typeof(High)];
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
    caller = build(out / "caller", "ClosedGraphBounds", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, cwd=out, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "rids.tsv").write_bytes(oracle.stderr)
    expected = [2, 3, 4, 95, 96, 127, 128, 130, 131, 132]
    require(list(map(int, oracle.stderr.splitlines())) == expected, "TypeDef positions")
    values = {row[0]: list(map(int, row[1:])) for row in
              (line.split("\t") for line in oracle.stdout.decode("ascii").splitlines())}
    require(len(values) == 12 and all(len(v) == len(INPUTS) for v in values.values()), "oracle shape")
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        require(not managed.stat().st_size, label + " unexpected linked calls")
        for name, answers in values.items():
            expected = [(v, 0) for v in answers]
            if name.startswith(("Wide", "Wrap")):
                expected = [(2147483647 if v == -2147483648 else -2147483648, 5) for v in answers]
                require(not any(r[4] == "Entry::" + name for r in events), label + " truncated " + name)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        print(label, "PASS 30 boundary and adjacent rows, 30 out-of-range identities rejected")


if __name__ == "__main__":
    main()
