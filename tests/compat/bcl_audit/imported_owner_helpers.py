"""TASK-027. Close private helper method arguments over a reference or array owner.

python -B imported_owner_helpers.py --hosts HOSTS --out NEW [--reference CACHE]
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, digest, invoke
from external_cases import build
from imported_constructed_classes import PROPS, check
from migration import require

LIB = """namespace Library;
public sealed class Leaf
{
    public int Number;
    public Leaf(int x) { Number = x; }
}
public sealed class Box<T>
{
    public T Value { get; set; }
    public int Keep;
    public Box(T value) { Value = value; }
    public U Relay<U>(T next, U token) => Hidden<U>(next, token);
    public T Through(T next) => Relay<T>(next, Value);
    public T Owner(T next) => Hidden<T>(next, Value);
    public U Public<U>(T next, U token) => token;
    private U Hidden<U>(T next, U token)
    {
        T old = Value;
        Value = next;
        System.GC.Collect();
        if (Keep != 0) Value = old;
        return token;
    }
}
"""
APP = r"""using System;
using Library;
public static class Entry
{
    public static int Control(int x) => new Box<Leaf>(new Leaf(x)).Public<int>(new Leaf(~x), x + 1);
    public static int Named(int x)
    {
        var b = new Box<Leaf>(new Leaf(x));
        Leaf original = b.Through(new Leaf(x + 7));
        int number = b.Relay<int>(new Leaf(~x), 11);
        string text = b.Relay<string>(new Leaf(x + 3), "real");
        Leaf previous = b.Owner(new Leaf(~x));
        return original.Number + number + text.Length + previous.Number - b.Value.Number;
    }
    public static int Arrays(int x)
    {
        var b = new Box<int[]>(new int[] { x + 2 });
        int[] old = b.Through(new int[] { ~x });
        return old[0] - b.Value[0];
    }
    public static int References(int x)
    {
        var b = new Box<object[]>(new object[] { new Leaf(x) });
        object[] old = b.Through(new object[] { new Leaf(~x) });
        return ((Leaf)old[0]).Number - ((Leaf)b.Value[0]).Number;
    }
    private static void Write(Converter<int,int> f)
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\t" + string.Join("\t", Array.ConvertAll(xs, f)));
        Console.Error.WriteLine(f.Method.Name + "\t" +
            Convert.ToHexString(f.Method.GetMethodBody().GetILAsByteArray()));
    }
    public static void Main()
    {
        foreach (var m in typeof(Box<>).GetMethods(System.Reflection.BindingFlags.Public |
                 System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance |
                 System.Reflection.BindingFlags.DeclaredOnly))
            Console.Error.WriteLine($"@{m.Name}\t{m.MetadataToken:X8}\t" +
                                    Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()));
        Write(Control); Write(Named); Write(Arrays); Write(References);
    }
}
"""


def create(root):
    (root / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    folder = root / "lib"
    folder.mkdir()
    (folder / "Library.cs").write_text(LIB, encoding="utf-8")
    (folder / "Library.csproj").write_text(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>' +
        PROPS + '</Project>', encoding="ascii")
    caller = build(root / "app", "Consumer", APP, '<OutputType>Exe</OutputType>' + PROPS +
                  '<ItemGroup><ProjectReference Include="../lib/Library.csproj"/></ItemGroup>')
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=90)
    (root / "oracle.tsv").write_bytes(result.stdout)
    il = result.stderr.splitlines(keepends=True)
    (root / "members.tsv").write_bytes(b"".join(row[1:] for row in il if row.startswith(b"@")))
    (root / "code.tsv").write_bytes(b"".join(row for row in il if not row.startswith(b"@")))


def audit(events, managed, library, bodies):
    target = digest(library)
    stack = []
    reached = {}
    for line in managed.read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        require(len(row) == 9, "managed event shape")
        if row[-1] == "return":
            require(stack and stack.pop()[:-1] == row[:-1], "balanced method stack")
            continue
        require(row[-1] == "enter" and row[5] == target, "foreign method")
        if stack and row[4].startswith("2B"):
            parent = stack[-1]
            require(row[1:3] == parent[5:7] and row[1] == target and row[0] == parent[0], "source frame")
            source = parent[7].split("::")[-1]
            token, body = bodies[source]
            offset = int(row[3][3:], 16)
            require(token == row[2] and body[offset] == 0x28 and
                    int.from_bytes(body[offset + 1:offset + 5], "little") == int(row[4], 16), "source MethodSpec")
            callee = "Relay" if source == "Through" else "Hidden"
            require(row[6] == bodies[callee][0] and row[7].endswith("::" + callee), "selected MethodDef")
            reached.setdefault(row[0], []).append(callee)
        stack.append(row)
    require(not stack, "unbalanced helper returns")
    paths = {"Named": ["Relay", "Hidden", "Hidden", "Hidden", "Hidden"],
             "References": ["Relay", "Hidden"], "Arrays": ["Relay", "Hidden"]}
    require(reached == {"Entry::" + k: v * len(INPUTS) for k, v in paths.items()}, "nested order")
    collections = [row for row in events if row[2] == "10079"]
    token, body = bodies["Hidden"]
    require(len(collections) == 30 and all(row[5] == token and body[int(row[1][3:], 16)] == 0x28
                                            for row in collections), "GC in the private generic method")


def wrong_argument(out, library, bodies):
    # Hidden<!0> takes Leaf in this closure, but the Relay callers also pass int and string.
    relay, owner = bodies["Relay"][1], bodies["Owner"][1]
    require(relay[3] == owner[8] == 0x28 and relay[7] == owner[12] == 43 and
            relay[4:8] != owner[9:13], "method and type arguments must be distinct")
    data = library.read_bytes()
    require(data.count(relay) == 1, "Relay body")
    target = out / "wrong.dll"
    target.write_bytes(data.replace(relay, relay[:4] + owner[9:13] + relay[8:]))
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    root = opts.reference.resolve() if opts.reference else out
    if not opts.reference:
        create(root)
    require((root / "app/Consumer.cs").read_text(encoding="utf-8") == APP and
            (root / "lib/Library.cs").read_text(encoding="utf-8") == LIB, "reference source")
    caller = root / "app/bin/Release/net10.0/Consumer.dll"
    library = caller.with_name("Library.dll")
    values = {r[0]: list(map(int, r[1:])) for r in
              (s.split("\t") for s in (root / "oracle.tsv").read_text(encoding="utf-8").splitlines())}
    require(len(values) == 4 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    results, events, managed = invoke(opts.hosts.resolve(), out, "isolated", [library], caller, values)
    check("isolated", results, events, values, {})
    bodies = {name: (token, bytes.fromhex(code)) for name, token, code in
              (r.split("\t") for r in (root / "members.tsv").read_text(encoding="utf-8").splitlines())}
    audit(events, managed, library, bodies)
    wrong = wrong_argument(out, library, bodies)
    selected = {k: values[k] for k in ("Named", "References")}
    rows, trace, edges = invoke(opts.hosts.resolve(), out, "wrong", [wrong], caller, selected)
    check("wrong", rows, trace, selected, {"Named": 3})
    log = (out / "wrong.priority_plain.log").read_text(encoding="utf-8")
    require(log.count(" IL_0003: operand type mismatch") == len(INPUTS) and
            "Entry::Named\t" not in edges.read_text(encoding="utf-8"), "wrong argument failure point")
    print("PASS", len(values) * len(INPUTS), "rows", len(events), "events and owner substitution")
    for path in [caller, library]:
        print(path.name, digest(path))


if __name__ == "__main__":
    main()
