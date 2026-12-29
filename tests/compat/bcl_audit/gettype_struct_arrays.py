"""TASK-036 · reflected identities of local struct and closed generic arrays, SDK 10.0.403 / .NET 10.0.14.

python -B tests/compat/bcl_audit/gettype_struct_arrays.py --runtime FX --hosts HOSTS --out NEW
Requires priority_plain and bcl_audit_host. Exit 0 only after both modes match.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, invoke
from external_cases import build
from migration import require
from scalar_cases import framework

ARGUMENTS = ("bool", "char", "sbyte", "byte", "short", "ushort", "int", "uint", "long", "ulong",
             "float", "double", "string", "object")


def source():
    # Cross the one-byte TypeDefOrRefEncoded boundary without relying on row order for identity.
    padding = "".join(f"public struct Pad{i} {{ public int Value; }}\n" for i in range(33))
    declarations = """using System;
namespace First
{
    public struct Cell { public int Value; }
    public struct WithReference { public object Ref; }
    public class Reference { }
    public sealed class RefOnly<T> where T : class { }
    public sealed class Box<T> { public T Value; }
    public struct Pair<A, B> { public A Left; public B Right; }
    public struct Generic<T> { public T Value; }
}
""" + padding + """
namespace Second
{
    public struct Cell { public int Value; }
    public struct Generic<T> { public T Value; }
    public sealed class Box<T> { public T Value; }
    internal struct Hidden { }
    public static class Outer
    {
        public struct Point { public int Value; }
    }
}
public static class Entry
{
    private static void Write(Converter<int, int> f)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, f)));
    }
"""
    expressions = {
        "SameName": "typeof(First.Cell[,]) == typeof(Second.Cell[,])",
        "SameElement": "typeof(First.Cell[]).GetElementType() == typeof(First.Cell[,,]).GetElementType()",
        "CrossRank": "typeof(First.Cell[,]).IsAssignableFrom(typeof(First.Cell[,,]))",
        "CrossVector": "typeof(First.Cell[]).IsAssignableTo(typeof(First.Cell[,]))",
        "CrossType": "typeof(First.Cell[,]).IsAssignableFrom(typeof(Second.Cell[,]))",
        "CrossPrimitive": "typeof(int[,]).IsAssignableFrom(typeof(First.Cell[,]))",
        "CrossLayout": "typeof(First.Cell[,]).IsAssignableTo(typeof(int[,]))",
        "NoBoxing": "typeof(object[,]).IsAssignableFrom(typeof(First.Cell[,]))",
        "NoCovariance": "typeof(First.Cell[]).IsAssignableTo(typeof(object[]))",
        "Same": "typeof(Second.Cell[,]).IsAssignableFrom(typeof(Second.Cell[,]))",
        "SameSubclass": "typeof(First.Cell[,]).IsSubclassOf(typeof(First.Cell[,]))",
        "VectorBase": "typeof(First.Cell[]).BaseType == typeof(Array)",
        "ArrayBase": "typeof(First.Cell[,]).BaseType == typeof(Array)",
        "ArrayTarget": "typeof(Array).IsAssignableFrom(typeof(First.Cell[,]))",
        "ArraySource": "typeof(Array).IsAssignableTo(typeof(First.Cell[,]))",
        "ArraySubclass": "typeof(First.Cell[,]).IsSubclassOf(typeof(Array))",
        "ObjectBase": "typeof(First.Cell[,,]).IsAssignableTo(typeof(object))",
        "Equivalent": "typeof(Second.Cell[]).IsEquivalentTo(typeof(First.Cell[]))",
        "FullName": 'typeof(Second.Cell[,]).FullName == "Second.Cell[,]"',
        "NestedName": 'typeof(Second.Outer.Point[,,]).FullName == "Second.Outer+Point[,,]"',
        "SimpleName": 'typeof(Second.Outer.Point[]).Name == "Point[]"',
        "Namespace": 'typeof(Second.Outer.Point[,]).Namespace == "Second"',
        "EmptyNamespace": "typeof(Pad0[,]).Namespace == null",
        "HiddenVisible": "typeof(Second.Hidden[,]).IsVisible",
        "HiddenPublic": "typeof(Second.Hidden[,]).IsPublic",
        "NestedVisible": "typeof(Second.Outer.Point[,]).IsVisible",
        "NestedDeclaring": "typeof(Second.Outer.Point[,]).DeclaringType == null",
        "VectorFlags": "typeof(First.Cell[]).IsSZArray && !typeof(First.Cell[]).IsVariableBoundArray",
        "MatrixFlags": "!typeof(First.Cell[,]).IsSZArray && typeof(First.Cell[,]).IsVariableBoundArray",
        "ClassFlags": "typeof(First.Cell[,]).IsClass && !typeof(First.Cell[,]).IsValueType",
        "ShapeFlags": "typeof(Second.Cell[,]).IsArray && typeof(Second.Cell[,]).HasElementType",
        "VectorMake": "typeof(First.Cell).MakeArrayType() == typeof(First.Cell[])",
        "ElementMake": "typeof(Second.Cell[,]).GetElementType().MakeArrayType() == typeof(Second.Cell[])",
        "NewExact": "new First.Cell[x & 3, 2].GetType() == typeof(First.Cell[,])",
        "NewOther": "new Second.Cell[2, x & 3].GetType() == typeof(First.Cell[,])",
        "NewVector": "new First.Cell[x & 3].GetType() == typeof(First.Cell[])",
        "NewElement": "new Second.Cell[x & 3, 1, 2].GetType().GetElementType() == typeof(Second.Cell)",
        "NewName": 'new Second.Cell[2, x & 3].GetType().FullName == "Second.Cell[,]"',
        "NewRank": "new First.Cell[1, 2, x & 3].GetType().GetArrayRank() == 3",
        "NewVectorRank": "new First.Cell[x & 3].GetType().GetArrayRank() == 1",
        "NewReference": "new First.WithReference[1, x & 3].GetType() == typeof(First.WithReference[,])",
        "NewClone": "((First.Cell[,])new First.Cell[1, x & 3].Clone()).GetType() == typeof(First.Cell[,])",
        "NewCast": "((First.Cell[])new First.Cell[x & 3].Clone()).GetType() == typeof(First.Cell[])",
        "NewCompare": "new First.Cell[x & 3, 0].GetType() == new First.Cell[1, 3].GetType()",
        "NewMismatch": "new First.Cell[x & 3, 1].GetType() == new Second.Cell[1, x & 3].GetType()",
        "NestedArray": "typeof(First.Cell[][,]).IsArray",
        "ReferenceArray": "typeof(First.Reference[,]).IsArray",
        "GenericArray": "typeof(First.Generic<int>[,]).IsArray",
        "BoundAlias": "typeof(First.RefOnly<string>[,,,,]) == typeof(First.RefOnly<object>[,,,,])",
        "RankBound": "typeof(First.RefOnly<string>[,,,,]).GetArrayRank() == 5",
        "BoundSibling": "typeof(First.RefOnly<object>[,,,,]) != typeof(First.Box<object>[,,,,])",
        "NewClosed": "new First.Box<int>[x & 7].GetType() == typeof(First.Box<int>[])",
        "NewClosedClass": "new First.RefOnly<string>[x & 3].GetType() == typeof(First.RefOnly<string>[])",
        "NewClosedDifferent": "new First.Box<uint>[x & 1].GetType() != typeof(First.Box<int>[])",
        "NewClosedOwner": "new Second.Box<int>[x & 1].GetType() != typeof(First.Box<int>[])",
        "NewClosedRank": "new First.Box<bool>[0].GetType().GetArrayRank() == 1",
        "NewClosedElement": "new First.Box<char>[0].GetType().GetElementType() == typeof(First.Box<char>)",
        "NewClosedName": 'new First.Box<string>[1].GetType().Name == "Box`1[]"',
        "NewClosedCovariant": "typeof(object[]).IsAssignableFrom(new First.Box<object>[3].GetType())",
        "NewClosedInvariant": "typeof(First.Box<object>[]).IsAssignableFrom(new First.Box<string>[3].GetType())",
        "NewClosedMake": "new First.Box<double>[3].GetType().GetElementType().MakeArrayType() == typeof(First.Box<double>[])",
        "NewClosedBase": "new First.Box<float>[1].GetType().BaseType == typeof(Array)",
        "NewClosedOther": "new First.Box<int>[1].GetType() != new First.Box<short>[1].GetType()",
        "NewClosedZero": "new First.Box<long>[0].GetType() == new First.Box<long>[1].GetType()",
        "ClosedStruct": "new First.Generic<int>[x & 7].Length == (x & 7)",
        "ClosedNested": "new First.Box<First.Box<int>>[1].Length == 1",
        "ClosedMatrix": "new First.Box<int>[1, 2].Length == 2",
        "GenericClass": "typeof(First.Box<int>[,]).IsArray",
        "GenericElement": "typeof(First.Generic<int>[,]).GetElementType() == typeof(First.Generic<int>)",
        "GenericClassElement": "typeof(First.Box<string>[]).GetElementType() == typeof(First.Box<string>)",
        "GenericSigned": "typeof(First.Generic<int>[,]) != typeof(First.Generic<uint>[,])",
        "GenericNames": "typeof(First.Generic<int>[,]) != typeof(Second.Generic<int>[,])",
        "GenericDifferent": "typeof(First.Generic<int>[,]).IsAssignableFrom(typeof(Second.Generic<int>[,]))",
        "GenericReverse": "typeof(Second.Generic<int>[,]).IsAssignableTo(typeof(First.Generic<int>[,]))",
        "GenericReduced": "typeof(First.Generic<int>[,]).IsAssignableFrom(typeof(First.Generic<uint>[,]))",
        "GenericIdentical": "typeof(First.Generic<int>[,]).IsAssignableTo(typeof(First.Generic<int>[,]))",
        "GenericRanks": "typeof(First.Generic<int>[,]).IsAssignableFrom(typeof(First.Generic<int>[,,]))",
        "GenericVector": "typeof(First.Generic<int>[]).IsAssignableFrom(typeof(First.Generic<int>[,]))",
        "GenericOther": "typeof(First.Generic<int>[]).IsAssignableFrom(typeof(First.Cell[]))",
        "GenericObject": "typeof(object[,]).IsAssignableFrom(typeof(First.Generic<string>[,]))",
        "ClassObject": "typeof(object[,]).IsAssignableFrom(typeof(First.Box<string>[,]))",
        "ClassObjectReverse": "typeof(object[,]).IsAssignableTo(typeof(First.Box<string>[,]))",
        "ClassCovariant": "typeof(First.Box<string>[]).IsAssignableTo(typeof(object[]))",
        "ClassInvariant": "typeof(First.Box<string>[]).IsAssignableTo(typeof(First.Box<object>[]))",
        "ClassRankMismatch": "typeof(First.Box<string>[,,]).IsAssignableTo(typeof(object[,]))",
        "ClassSubclass": "typeof(First.Box<string>[,]).IsSubclassOf(typeof(object[,]))",
        "ClassBase": "typeof(First.Box<int>[,]).BaseType == typeof(Array)",
        "GenericBase": "typeof(First.Generic<int>[]).IsSubclassOf(typeof(Array))",
        "GenericObjectBase": "typeof(First.Generic<int>[,,]).IsAssignableTo(typeof(object))",
        "GenericFlags": "!typeof(First.Generic<int>[,]).IsGenericType && typeof(First.Generic<int>[,]).IsVariableBoundArray",
        "GenericConstructed": "typeof(First.Generic<int>[]).GetElementType().IsConstructedGenericType",
        "GenericValue": "typeof(First.Generic<int>[]).GetElementType().IsValueType",
        "ClassValue": "typeof(First.Box<int>[,]).GetElementType().IsValueType",
        "GenericName": 'typeof(First.Generic<int>[,]).Name == "Generic`1[,]"',
        "GenericNamespace": 'typeof(Second.Generic<int>[,,]).Namespace == "Second"',
        "GenericMake": "typeof(First.Generic<int>[,]).GetElementType().MakeArrayType() == typeof(First.Generic<int>[])",
        "ClassMake": "typeof(First.Box<short>).MakeArrayType() == typeof(First.Box<short>[])",
        "GenericJagged": "typeof(First.Generic<int>[][]).IsArray",
        "GenericNested": "typeof(First.Generic<First.Generic<int>>[]).IsArray",
        "GenericArity": "typeof(First.Pair<int, int>[]).IsArray",
        "GenericForeign": "typeof(System.Collections.Generic.List<int>[,]).IsArray",
    }
    for rank in range(2, 33):
        expressions[f"Rank{rank}"] = f"typeof(Second.Cell[{',' * (rank - 1)}]).GetArrayRank() == {rank}"
        expressions[f"RankGeneric{rank}"] = f"typeof(First.Generic<double>[{',' * (rank - 1)}]).GetArrayRank() == {rank}"
    for arg in ARGUMENTS:
        expressions[f"Close{arg}"] = f"typeof(First.Generic<{arg}>[,]).GetElementType() == typeof(First.Generic<{arg}>)"
        expressions[f"NewVector{arg}"] = f"new First.Box<{arg}>[x & 7].GetType() == typeof(First.Box<{arg}>[])"
    methods = "".join(f"    public static int {name}(int x) => {expr} ? 1 : 0;\n"
                      for name, expr in expressions.items())
    methods += "    public static int Rebound(int x) => typeof(Second.Cell[" + "," * 31 + "]).GetElementType().MetadataToken;\n"
    methods += """
    private static int InspectView(object[] items, int x)
    {
        GC.Collect();
        if (items.GetType() != typeof(First.Box<int>[])) return -3;
        try
        {
            if (x < 0) items[0] = "incompatible";
            else items[0] = null;
            return items[0] == null ? items.Length : -1;
        }
        catch (ArrayTypeMismatchException) { return items[0] == null ? -7 : -9; }
    }
    public static int ClosedView(int x) => InspectView(new First.Box<int>[1 + (x & 3)], x);
    public static int PlainView(int x)
    {
        object[] items = new object[1];
        items[0] = "accepted";
        return items[0] == null ? -7 : items.Length;
    }
    public static int ClosedLength(int x) => new First.Box<long>[x & 63].Length;
    public static int ClosedBoundary(int x)
    {
        try { return new First.Box<bool>[x < 0 ? -1 : (x & 3)].Length; }
        catch (OverflowException) { return -9; }
    }
    public static int ClosedIndex(int x)
    {
        var items = new First.Box<int>[2];
        try { return items[x] == null ? 3 : -3; }
        catch (IndexOutOfRangeException) { return 7; }
    }
    public static int ClosedRead(int x)
    {
        var items = new First.Box<short>[1 + (x & 7)];
        items[x & 7] = null;
        return items[x & 7] == null ? items.Length : -1;
    }
    private static First.Box<sbyte>[] Allocate(int x) => new First.Box<sbyte>[x & 7];
    private static int InspectClosed(First.Box<sbyte>[] items)
    {
        GC.Collect();
        if (items.GetType() != typeof(First.Box<sbyte>[])) return -1;
        return items.Length;
    }
    public static int ClosedForward(int x) => InspectClosed(Allocate(x));
    public static int ClosedNull(int x)
    {
        First.Box<int>[] items = x >= 0 ? new First.Box<int>[x & 7] : null;
        try { return items.Length; }
        catch (NullReferenceException) { return -1; }
    }
    public static int ClosedGC(int x)
    {
        var first = new First.Box<int>[x & 3];
        var second = new First.Box<uint>[x & 3];
        GC.Collect();
        if (first.GetType() == second.GetType()) return -1;
        return first.Length + second.Length;
    }
    public static int RefToken(int x) => typeof(First.RefOnly<string>).MetadataToken;
    public static int RankFailure(int x)
    {
        try { return typeof(First.Box<uint>).GetArrayRank(); }
        catch (ArgumentException) { return -7; }
    }
    public static int SmallToken(int x) => typeof(Pad0[,]).GetElementType().MetadataToken;
    public static int FirstToken(int x) => typeof(First.Cell[,]).GetElementType().MetadataToken;
    public static int SecondToken(int x) => typeof(Second.Cell[]).GetElementType().MetadataToken;

    private static int Inspect(First.Cell[,] source)
    {
        GC.Collect();
        Type t = source.GetType();
        if (t != typeof(First.Cell[,]) || t.GetArrayRank() != 2) return -1;
        return source.Length;
    }
    public static int Forward(int x) => Inspect(new First.Cell[x & 3, 2]);

    public static int KeepAlive(int x)
    {
        var a = new First.WithReference[2, 1];
        a[0, 0].Ref = x;
        var t = a.GetType();
        GC.Collect();
        if (t != a.GetType() || t.GetElementType() != typeof(First.WithReference)) return ~x;
        return (int)a[0, 0].Ref;
    }
    public static int NullReceiver(int x)
    {
        First.Cell[,] a = x < 0 ? null : new First.Cell[0, 2];
        try { return a.GetType() == typeof(First.Cell[,]) ? 7 : 11; }
        catch (NullReferenceException) { return -7; }
    }
"""
    names = [*expressions, "KeepAlive", "NullReceiver", "FirstToken", "SecondToken", "Forward", "SmallToken", "Rebound",
             "RefToken", "RankFailure", "ClosedLength", "ClosedBoundary", "ClosedIndex", "ClosedRead",
             "ClosedForward", "ClosedNull", "ClosedGC", "ClosedView", "PlainView"]
    calls = "".join(f"        Write({name});\n" for name in names)
    return declarations + methods + "    public static void Main()\n    {\n" + calls + "    }\n}\n"


def rebound_argument(out, caller, values):
    # Two TypeSpecs differing only in the generic argument. Rebind string
    # to object, then independently to int, which violates 'where T : class'.
    rid = values["RefToken"][0] & 0xffffff
    require(32 <= rid < 4096, "expected two-byte TypeDefOrRefEncoded")
    prefix = bytes((0x14, 0x15, 0x12)) + (0x8000 | (rid << 2)).to_bytes(2, "big") + bytes([1])
    dimensions = bytes([5, 0, 5]) + bytes(5)
    original = prefix + bytes([0x0e]) + dimensions
    image = caller.read_bytes()
    require(image.count(original) == 1, "missing unique RefOnly<string> matrix")
    replica, invalid = out / "equivalent.dll", out / "unsatisfied.dll"
    replica.write_bytes(image.replace(original, prefix + bytes([0x1c]) + dimensions))
    invalid.write_bytes(image.replace(original, prefix + bytes([8]) + dimensions))
    oracle = subprocess.check_output(["dotnet", "exec", "--runtimeconfig", caller.with_suffix(".runtimeconfig.json"),
                                      "--fx-version", "10.0.14", replica], cwd=out, timeout=90)
    (out / "equivalent.tsv").write_bytes(oracle)
    same = {r[0]: list(map(int, r[1:])) for r in (line.split("\t") for line in oracle.decode().splitlines())}
    require(values["BoundAlias"] == [0] * len(INPUTS) and same == dict(values, BoundAlias=[1] * len(INPUTS)),
            "alias changed unrelated methods")
    # The newarr operand is the element TypeSpec, without an array prefix.
    # Change its argument in a copy only. Neither the rank-five matrix nor
    # a separate class with the same T should be affected.
    element = prefix[1:] + bytes([0x0e])
    original = bytes([len(element)]) + element
    require(image.count(original) == 1, "missing unique RefOnly<string> element")
    bad_element = out / "unsatisfied_element.dll"
    bad_element.write_bytes(image.replace(original, original[:-1] + bytes([8])))
    neighbors = {name: same[name] for name in ("BoundAlias", "RankBound", "BoundSibling", "RefToken")}
    return replica, invalid, neighbors, bad_element


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    caller = build(out / "caller", "StructArrayTypes", source(),
                   "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], cwd=out, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle)
    values = {r[0]: list(map(int, r[1:])) for r in (line.split("\t") for line in oracle.decode().splitlines())}
    require(len(values) == 209 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    require((values["SmallToken"][0] & 0xffffff) < 32 <= (values["FirstToken"][0] & 0xffffff),
            "TypeDefOrRefEncoded widths")
    require(values["Rebound"] == values["SecondToken"] != values["FirstToken"], "rank 32 element")
    replica, invalid, neighbors, bad_element = rebound_argument(out, caller, values)
    rejected = {"ReferenceArray", "NestedArray", "GenericNested", "GenericJagged", "GenericArity", "GenericForeign",
                "ClosedStruct", "ClosedNested", "ClosedMatrix"}
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        require(not managed.stat().st_size, label + " unexpected linked events")
        for name, answers in values.items():
            expected = [(value, 0) for value in answers]
            if name in rejected:
                expected = [(-2147483648, 5)] * len(INPUTS)
                require(not any(r[0] == "Entry::" + name for r in events), label + " executed " + name)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        visits = Counter(row[0] for row in events if row[2] == "10072")
        counts = {name: 1 for name in values if name.startswith("New")}
        counts.update({"NewCompare": 2, "NewMismatch": 2, "KeepAlive": 2, "Inspect": 1,
                       "NewClosedOther": 2, "NewClosedZero": 2, "ClosedGC": 2, "InspectClosed": 1, "InspectView": 1})
        expected_visits = {"Entry::" + k: v * len(INPUTS) for k, v in counts.items()}
        # callvirt rejects null before dispatch. The forwarded call is made inside Inspect.
        expected_visits["Entry::NullReceiver"] = sum(x >= 0 for x in INPUTS)
        require(visits == expected_visits, label + " Object.GetType dispatches")
        elements = Counter(row[0] for row in events if row[2:4] == ["100E6", "00000032"])
        once = ("ElementMake", "NewElement", "KeepAlive", "FirstToken", "SecondToken", "SmallToken", "Rebound",
                "GenericElement", "GenericClassElement", "GenericMake", "GenericConstructed", "GenericValue",
                "ClassValue", "NewClosedMake", "NewClosedElement")
        expected_elements = {"Entry::" + name: len(INPUTS) for name in once}
        expected_elements.update({"Entry::Close" + arg: len(INPUTS) for arg in ARGUMENTS})
        expected_elements["Entry::SameElement"] = 2 * len(INPUTS)
        require(elements == expected_elements, label + " GetElementType dispatches")
        queries = Counter((row[0], row[3]) for row in events if row[2] == "10125")
        expected_queries = {("Entry::Inspect", "00000020"): len(INPUTS)}
        for name in values:
            if name.endswith("Make"):
                expected_queries["Entry::" + name, "0000001F"] = len(INPUTS)
            elif name.startswith("Rank") or (name.startswith("New") and name.endswith("Rank")):
                expected_queries["Entry::" + name, "00000020"] = len(INPUTS)
        require(queries == expected_queries, label + " array query dispatches")
        for suffix, dll in (("_alias", replica), ("_constraint", invalid)):
            result, trace, managed = invoke(opts.hosts.resolve(), out, label + suffix, deps, dll, neighbors)
            require(not managed.stat().st_size, label + suffix + " unexpected linked events")
            for name, answers in neighbors.items():
                expected = [(value, 0) for value in answers]
                if dll == invalid and name in ("BoundAlias", "RankBound"):
                    expected = [(-2147483648, 5)] * len(INPUTS)
                    require(not any(row[0] == "Entry::" + name for row in trace),
                            label + suffix + " executed " + name)
                require([result[name, x] for x in INPUTS] == expected, label + suffix + " " + name)
        targets = {name: values[name] for name in ("RefToken", "NewClosedClass", "RankBound", "NewClosed")}
        result, trace, managed = invoke(opts.hosts.resolve(), out, label + "_element", deps, bad_element, targets)
        require(not managed.stat().st_size, label + " unexpected linked events in element")
        for name, answers in targets.items():
            expected = [(value, 0) for value in answers]
            if name in ("RefToken", "NewClosedClass"):
                expected = [(-2147483648, 5)] * len(INPUTS)
                require(not any(row[0] == "Entry::" + name for row in trace), label + " executed " + name)
            require([result[name, x] for x in INPUTS] == expected, label + " invalid element " + name)
        print(label, "PASS 1000 local struct and generic rows, 45 rejected unsupported shapes,"
                     " 20 equivalent signatures and controls, 20 rejected constraints, 20 adjacent rows")


if __name__ == "__main__":
    main()
