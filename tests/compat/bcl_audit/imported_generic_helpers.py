"""TASK-027. Invoke a generic helper within another imported generic method.

python -B imported_generic_helpers.py --hosts HOSTS --out NEW [--reference CACHE]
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
    public U Again<U>(T next, U token) => Relay<U>(next, token);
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
    public static int Control(int x) => new Box<int>(x).Public<int>(x, ~x);
    public static int Forward(int x)
    {
        var b = new Box<int>(x) { Keep = x };
        string s = b.Relay<string>(~x, "abcd");
        int n = b.Relay<int>(x - 5, x + 11);
        return b.Value + n + s.Length;
    }
    public static int Reverse(int x)
    {
        var b = new Box<int>(x) { Keep = x };
        int n = b.Relay<int>(x - 5, ~x);
        string s = b.Relay<string>(x + 5, "hello");
        return n - b.Value - s.Length;
    }
    public static int Again(int x)
    {
        var b = new Box<string>("initial") { Keep = x };
        int n = b.Again<int>("x", ~x);
        string s = b.Again<string>("xy", "next");
        return n + b.Value.Length * 7 - s.Length;
    }
    public static int Named(int x)
    {
        var b = new Box<Leaf>(new Leaf(x)) { Keep = x };
        string s = b.Again<string>(new Leaf(~x), "abc");
        return b.Value.Number + s.Length;
    }
    public static int Arrays(int x)
    {
        var b = new Box<object[]>(new object[] { new Leaf(x) }) { Keep = x };
        int n = b.Relay<int>(new object[] { new Leaf(~x) }, x * 3);
        return n - ((Leaf)b.Value[0]).Number;
    }
    public static int Owner(int x)
    {
        var numbers = new Box<int>(x) { Keep = x };
        var texts = new Box<string>("before") { Keep = x };
        int n = numbers.Owner(~x);
        string s = texts.Owner("go");
        return n - numbers.Value + 5 * s.Length - texts.Value.Length;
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
        Write(Control); Write(Forward); Write(Reverse); Write(Again); Write(Named); Write(Arrays); Write(Owner);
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
            callee = "Relay" if source == "Again" else "Hidden"
            require(row[6] == bodies[callee][0] and row[7].endswith("::" + callee), "selected MethodDef")
            reached.setdefault(row[0], []).append(callee)
        stack.append(row)
    require(not stack, "unbalanced helper returns")
    paths = {"Forward": ["Hidden"] * 2, "Reverse": ["Hidden"] * 2, "Again": ["Relay", "Hidden"] * 2,
             "Named": ["Relay", "Hidden"], "Arrays": ["Hidden"], "Owner": ["Hidden"] * 2}
    require(reached == {"Entry::" + k: v * len(INPUTS) for k, v in paths.items()}, "nested order")
    collections = [row for row in events if row[2] == "10079"]
    token, body = bodies["Hidden"]
    require(len(collections) == 50 and all(row[5] == token and body[int(row[1][3:], 16)] == 0x28
                                            for row in collections), "GC in the private generic method")


def variants(out, caller, library, bodies):
    # An internal call to a private MethodSpec does not make it accessible
    # to the outer caller, even if an unrelated public signature is identical.
    app = caller.read_bytes()
    require(app.count(b"Public\0") == 1, "public method name")
    copy = out / "private.dll"
    copy.write_bytes(app.replace(b"Public\0", b"Hidden\0"))
    yield "private", copy, library, "Control", "Forward", "inaccessible imported generic method"

    # Both operands resolve to Hidden, one with !!0 and one with !0.
    data = library.read_bytes()
    relay, owner = bodies["Relay"][1], bodies["Owner"][1]
    require(relay[3] == owner[8] == 0x28 and relay[7] == owner[12] == 43 and
            relay[4:8] != owner[9:13], "method versus declaring argument")
    for label, code, index, alternative, bad, reason in (
            ("changed_method", relay, 4, owner[9:13], "Forward", " IL_0003: operand type mismatch"),
            ("missing_method", owner, 9, relay[4:8], "Owner", "generic variable outside caller scope")):
        require(data.count(code) == 1, label)
        copy = out / (label + ".dll")
        copy.write_bytes(data.replace(code, code[:index] + alternative + code[index + 4:]))
        yield label, caller, copy, bad, "Control", reason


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
    require(len(values) == 7 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    results, events, managed = invoke(opts.hosts.resolve(), out, "isolated", [library], caller, values)
    check("isolated", results, events, values, {})
    bodies = {name: (token, bytes.fromhex(code)) for name, token, code in
              (r.split("\t") for r in (root / "members.tsv").read_text(encoding="utf-8").splitlines())}
    audit(events, managed, library, bodies)
    for label, app, lib, bad, good, reason in variants(out, caller, library, bodies):
        selected = {k: values[k] for k in (bad, good)}
        rows, trace, edges = invoke(opts.hosts.resolve(), out, label, [lib], app, selected)
        check(label, rows, trace, selected, {bad: 3})
        log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
        require(log.count(reason) == len(INPUTS) and
                "Entry::" + bad + "\t" not in edges.read_text(encoding="utf-8"), label + " failure point")
    print("PASS", len(values) * len(INPUTS), "rows", len(events), "events and three mutations")
    for path in [caller, library]:
        print(path.name, digest(path))


if __name__ == "__main__":
    main()
