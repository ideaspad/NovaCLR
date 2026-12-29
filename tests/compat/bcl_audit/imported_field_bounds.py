"""TASK-027. Real TypeDef/TypeRef limits for an imported reference argument.

python -B imported_field_bounds.py --hosts HOSTS --runtime FX --out NEW
Uses a fresh SDK 10.0.403 build by default. --reference DIR replays cached originals.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


PROPS = ("<BuildInParallel>false</BuildInParallel><LangVersion>14</LangVersion>"
         "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")


def sources():
    def cell(name):
        return (f"public sealed class {name}<T> {{ public T Value; "
                f"public {name}(T value) {{ Value = value; }} }}\n")

    def leaf(name):
        return (f"public sealed class {name} {{ public int Number; "
                f"public {name}(int x) {{ Number = x; }} }}\n")

    # Padding interfaces need distinct TypeRefs but are never allocated.
    lib = "namespace External;\n" + leaf("First")
    lib += "".join(f"public interface I{i} {{ }}\n" for i in range(970))
    lib += "".join(leaf(f"Item{i}") for i in range(80))
    app = "using System;\nusing External;\n" + cell("Small")
    app += "".join(f"interface ILocal{i} {{ }}\n" for i in range(3, 1023))
    app += cell("Limit") + cell("Overflow") + cell("Near") + cell("Wrapped")
    app += """public static class Entry
{
    public static int Ordinary(int x) => new Small<First>(new First(x)).Value.Number;
    public static int Last(int x) => new Limit<First>(new First(x + 1)).Value.Number;
    public static int Next(int x) => new Overflow<First>(new First(x)).Value.Number;
    public static int Alias(int x) => new Wrapped<First>(new First(~x)).Value.Number;
    public static int Scalar(int x) => new Wrapped<int>(x + 11).Value;
    private static Type[] Pad() => [
"""
    app += ",\n".join(f"        typeof(External.I{i})" for i in range(970)) + "\n    ];\n"
    for i in range(80):
        app += (f"    public static int Arg{i}(int x) => "
                f"new Limit<Item{i}>(new Item{i}(x + {i})).Value.Number;\n")
    app += r"""    private static void Write(Converter<int, int> f)
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(xs, f)));
    }
    public static void Main()
    {
        foreach (var type in new Type[] { typeof(Small<>), typeof(Limit<>), typeof(Overflow<>), typeof(Wrapped<>) })
            Console.Error.WriteLine(type.MetadataToken & 0xffffff);
        Write(Ordinary); Write(Last); Write(Next); Write(Alias); Write(Scalar);
        for (int rid = 1022; rid <= 1025; ++rid)
        {
            Type external = typeof(Entry).Module.ResolveType(0x01000000 | rid);
            if (!external.Name.StartsWith("Item")) throw new Exception(external.FullName);
            Console.Error.WriteLine(external.Name);
            var method = typeof(Entry).GetMethod("Arg" + external.Name.Substring(4));
            Write(method.CreateDelegate<Converter<int, int>>());
        }
    }
}
"""
    return lib, app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    lib, app = sources()
    root = opts.reference.resolve() if opts.reference else out
    if not opts.reference:
        (root / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
        folder = root / "lib"
        folder.mkdir()
        (folder / "Boundary.cs").write_text(lib, encoding="utf-8")
        (folder / "Boundary.csproj").write_text(
            '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>' +
            PROPS + '</Project>', encoding="ascii")
        caller = build(root / "app", "Bounds", app, "<OutputType>Exe</OutputType>" + PROPS +
                       '<ItemGroup><ProjectReference Include="../lib/Boundary.csproj"/></ItemGroup>')
        ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                             capture_output=True, check=True, timeout=120)
        (out / "oracle.tsv").write_bytes(ref.stdout)
        (out / "types.tsv").write_bytes(ref.stderr)
    caller = root / "app/bin/Release/net10.0/Bounds.dll"
    require(lib == (root / "lib/Boundary.cs").read_text(encoding="utf-8") and
            app == (root / "app/Bounds.cs").read_text(encoding="utf-8"), "cached boundary sources")
    tokens = (root / "types.tsv").read_text().splitlines()
    values = {r[0]: list(map(int, r[1:])) for r in
              (s.split("\t") for s in (root / "oracle.tsv").read_text().splitlines())}
    require(tokens[:4] == ["2", "1023", "1024", "1026"] and len(tokens) == 8, "TypeDef bounds")
    entries = ["Arg" + name[4:] for name in tokens[4:]]
    require(len(values) == 9 and list(values)[-4:] == entries, "TypeRef positions")
    rejected = {"Next", "Alias", entries[2], entries[3]}
    for label, runtime in (("isolated", []), ("loaded", framework(opts.runtime.resolve()))):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label,
                                         runtime + [caller.with_name("Boundary.dll")], caller, values)
        for name, answers in values.items():
            expected = [(v, 0) for v in answers]
            if name in rejected:
                expected = [(2147483647 if v == -2147483648 else -2147483648, 5) for v in answers]
                require(not any(row[4] == "Entry::" + name for row in events) and
                        "Entry::" + name + "\t" not in managed.read_text(), "bad dispatch " + name)
            require([actual[name, n] for n in INPUTS] == expected, label + " " + name)
        print("PASS", label, len(actual), "rows", len(events), "events", tokens)


if __name__ == "__main__":
    main()
