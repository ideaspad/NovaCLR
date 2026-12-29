"""Check ordinary scalar calls when only the assembly simple name matches CoreLib.

python -B tests/compat/bcl_audit/scalar_identity_span.py --hosts HOSTS --runtime FX --out NEW
The .NET 10.0.14 oracle runs both unsigned helpers, including a literal
non-generic ReadOnlySpan`1 type name. For NovaCLR only,
rename the Assembly and AssemblyRef strings in copies of those two images.
Both application versions and the real Microsoft implementation coexist.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import IMAGES, INPUTS, PROJECT, digest, invoke, value_dispatch
from external_cases import build
from migration import require


LIBRARY = "User.Reference.Library"
TARGET = "System.Private.CoreLib"
SOURCE = """namespace System;
public static class Math {
    public static long BigMul(long v, long n, long k) => v * n + k + BIAS;
    public static long BigMul(long v, long n) => v * n - BIAS;
    public static long Forward(long v) => BigMul(v, 3, 7);
}
public static class Decimal {
    public static long get_High(long x) => x + BIAS;
}
public static class ReadOnlySpanX1 {
    public static long get_Item(long x) => x - BIAS;
}
"""

CLIENT = r"""extern alias app;
using System;
using UserMath = app::System.Math;
public static class Entry {
    public static int Direct(int x) => (int)UserMath.BigMul(x, 3, 7);
    public static int Pair(int x) => (int)UserMath.BigMul(x, 3);
    public static int Nested(int x) => (int)UserMath.Forward(x);
    public static int Getter(int x) => (int)app::System.Decimal.get_High(x);
    public static int Item(int x) => (int)app::System.ReadOnlySpanX1.get_Item(x);

    static void Site(Type type, string name, int arity) {
        var caller = type.GetMethod(name);
        var code = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < code.Length; i++) {
            if (code[i] != 0x28 || code[i + 4] != (type == typeof(Entry) ? 10 : 6)) continue;
            int token = BitConverter.ToInt32(code, i + 1);
            var m = (System.Reflection.MethodInfo)caller.Module.ResolveMethod(token);
            if (m.Module != typeof(UserMath).Module || !m.IsStatic || m.ReturnType != typeof(long) ||
                m.GetParameters().Length != arity) throw new Exception(name);
            foreach (var p in m.GetParameters()) if (p.ParameterType != typeof(long)) throw new Exception(name);
            Console.Error.WriteLine($"{name}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{m.MetadataToken:X8}\t{m.DeclaringType.FullName}::{m.Name}");
            count++;
        }
        if (count != 1) throw new Exception(name);
    }

    static void Row(string name, Converter<int, int> method, int arity = 1) {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(values, method)));
        Site(typeof(Entry), name, arity);
    }

    public static void Main() {
        var id = typeof(UserMath).Assembly.GetName();
        if (id.GetPublicKeyToken().Length != 0 || Environment.Version.ToString() != "10.0.14")
            throw new Exception();
        Console.Error.WriteLine(id.Name + "\t" + id.Version);
        Row(nameof(Direct), Direct, 3);
        Row(nameof(Pair), Pair, 2);
        Row(nameof(Nested), Nested);
        Row(nameof(Getter), Getter);
        Row(nameof(Item), Item);
        Site(typeof(UserMath), nameof(UserMath.Forward), 3);
    }
}
"""


def rename(source, destination, original=LIBRARY, replacement=TARGET):
    # The exact NUL-delimited name occurs once in each #Strings heap.
    # Equal widths preserve the original call sites, signatures and tokens.
    old, new = (b"\0" + name.encode("ascii") + b"\0" for name in (original, replacement))
    data = source.read_bytes()
    require(len(old) == len(new) and data.count(old) == 1, source)
    destination.write_bytes(data.replace(old, new))
    return destination


def prepare(out, version, bias):
    project = f"<AssemblyVersion>{version}</AssemblyVersion>" + PROJECT
    library = build(out / "lib", LIBRARY, SOURCE.replace("BIAS", str(bias)), project)
    ref = f'<ItemGroup><ProjectReference Include="../lib/{LIBRARY}.csproj" Aliases="app"/></ItemGroup>'
    caller = build(out / "caller", "Client", CLIENT, "<OutputType>Exe</OutputType>" + PROJECT + ref)
    require(digest(caller.with_name(library.name)) == digest(library), "oracle dependency mismatch")
    # C# cannot spell a backtick in an identifier. A TypeDef name alone
    # cannot establish generic arity. Keep the type nongeneric and check
    # that the reference runtime executes this precise metadata spelling.
    library = caller.with_name(library.name)
    for image in (caller, library):
        rename(image, image, "ReadOnlySpanX1", "ReadOnlySpan`1")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=60)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    identity, *inventory = oracle.stderr.decode("ascii").splitlines()
    require(identity == LIBRARY + "\t" + version, "wrong oracle identity")
    sites = {name: site for name, *site in (line.split("\t") for line in inventory)}
    rows = [line.split("\t") for line in oracle.stdout.decode("ascii").splitlines()]
    names = ["Direct", "Pair", "Nested", "Getter", "Item"]
    require(len(rows) == 5 and [r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == names, rows)
    require(len(inventory) == 6 and list(sites) == names + ["Forward"], sites)
    require(sites["Direct"][3:] == sites["Forward"][3:] and sites["Direct"][3] != sites["Pair"][3]
            and sites["Nested"][3] == sites["Forward"][0], "wrong overload or forwarding method")
    require(sites["Item"][-1] == "System.ReadOnlySpan`1::get_Item", "wrong literal type name")
    return (rename(caller, out / "Client.dll"), rename(library, out / (TARGET + ".dll")),
            {r[1]: list(map(int, r[2:])) for r in rows}, sites)


def check_dispatch(label, trace, rows, sites):
    expected_calls = [row for name in rows for _ in INPUTS for row in value_dispatch(name, sites[name])]
    require(trace == expected_calls, label + " wrong scalar dispatch sequence")


def check(hosts, out, label, images, case):
    caller, library, rows, sites = case
    actual, trace, managed = invoke(hosts, out, label, images, caller, rows)
    check_dispatch(label, trace, rows, sites)
    require(actual == {(name, x): (value, 0) for name, values in rows.items()
                       for x, value in zip(INPUTS, values)}, label + " scalar results")
    source, target = digest(caller), digest(library)
    expected = []
    for name in rows:
        def event(site, image, action):
            method, offset, operand, callee, member = sites[site]
            return "\t".join(("Entry::" + name, image, method, offset, operand, target, callee, member, action))
        events = [event(name, source, "enter")]
        if name == "Nested":
            events.extend(event("Forward", target, action) for action in ("enter", "return"))
        events.append(event(name, source, "return"))
        expected.extend(events * len(INPUTS))
    require(managed.read_text(encoding="utf-8").splitlines() == expected, label + " wrong image or method")


def verify(hosts, runtime, out):
    fx = [runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected runtime")
    cases = [prepare(out / "first", "1.2.3.4", 11), prepare(out / "second", "2.3.4.5", 37)]
    require(all(values != cases[1][2][name] for name, values in cases[0][2].items()), "indistinct fixtures")
    images = [*fx, cases[0][1], cases[1][1]]
    for label, order in (("forward", images), ("reverse", images[::-1])):
        for i, case in enumerate(cases):
            check(hosts, out, label + str(i), order, case)
    print("PASS 2 unsigned versions beside CoreLib, both load orders, 100 rows per host and exact typed calls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
