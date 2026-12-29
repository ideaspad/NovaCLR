"""Trace .NET 10 Decimal.CompareTo(decimal) and Equals(decimal) from local and argument receivers."""
from pathlib import Path
import subprocess

from decimal_cases import PROJECT, digest
from decimal_compare import operands
import decimal_relations as relations
from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import reference

# Return type, definition, old implementation number, and original CoreLib body.
OPS = {
    "CompareTo": ("int", "0600039F", "0000000A", "020F0128730400062A"),
    "Equals": ("bool", "060003A2", "0000000B", "020F01287304000616FE012A"),
}
ORACLE = r"""
    static void Site(Type caller, string name, Type owner, string op, Type result, string body) {
        var method = caller.GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        int i = il.Length - (caller == typeof(Entry) && result == typeof(bool) ? 9 : 6);
        if (il[i] != 0x28 || il[i+4] != 0x0a || il[^1] != 0x2a) throw new Exception(name);
        int raw = BitConverter.ToInt32(il, i+1);
        var target = (System.Reflection.MethodInfo)method.Module.ResolveMethod(raw);
        if (target.IsStatic != (owner == typeof(Bridge)) || target.DeclaringType != owner ||
            target.Name != op || target.ReturnType != result ||
            target.GetParameters().Length != (target.IsStatic ? 2 : 1) ||
            Array.Exists(target.GetParameters(), p => p.ParameterType != typeof(decimal)))
            throw new Exception(name);
        if (!target.IsStatic && Convert.ToHexString(target.GetMethodBody().GetILAsByteArray()) != body)
            throw new Exception("unexpected CoreLib body");
        Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                $"{target.MetadataToken:X8}\t{owner.FullName}::{op}");
    }
    static void Row(string name, Converter<int,int> f, Type owner, string op, Type result, string body) {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(values, f)));
        Site(typeof(Entry), name, owner, op, result, body);
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
"""


def prepare(out):
    groups = {name[4:]: pairs for name, (_, pairs) in operands().items() if name.startswith("Less")}
    require(len(groups) == 30, "operand matrix drift")
    wrappers = ["public static class Bridge {"]
    entries = ["using System;", "public static class Entry {"]
    checks, cases = [], {}
    for op, (result, _, _, body) in OPS.items():
        wrapper = "Wrap" + op
        wrappers.append(f"    public static {result} {wrapper}(decimal a, decimal b) => a.{op}(b);")
        checks.append(f'        Site(typeof(Bridge), "{wrapper}", typeof(decimal), "{op}", typeof({result}), "{body}");')
        for label, pairs in groups.items():
            left, right = map(choose, zip(*pairs))
            for foreign in (False, True):
                name = ("Foreign" if foreign else "Direct") + op + label
                cases[name] = op, pairs
                owner, target = ("Bridge", wrapper) if foreign else ("decimal", op)
                expr = f"Bridge.{wrapper}(a,b)" if foreign else f"a.{op}(b)"
                if result == "bool":
                    expr += " ? 1 : 0"
                entries.append(f"    public static int {name}(int x) {{ decimal a={left}, b={right}; return {expr}; }}")
                checks.append(f'        Row(nameof({name}), {name}, typeof({owner}), "{target}", typeof({result}), "{body}");')
    bridge = build(out / "bridge", "ReceiverBridge", "\n".join([*wrappers, "}"]), PROJECT)
    caller = build(out / "caller", "DecimalReceiver", "\n".join([*entries, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("ReceiverBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "different oracle bridge")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, timeout=90, capture_output=True)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    return caller, bridge, cases


if __name__ == "__main__":
    relations.verify(relations.arguments(__doc__), prepare, OPS, "IL_0003", Path(__file__))
