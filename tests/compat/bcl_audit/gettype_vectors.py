"""Check closed vector and rectangular array identities on both audit hosts and the .NET 10.0.14 oracle."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import INPUTS, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


def source():
    expressions = {}
    elements = ("bool", "sbyte", "byte", "char", "short", "ushort", "int", "uint", "long", "ulong",
                "float", "object", "string")
    for element in elements:
        array = f"new {element}[x & 3].GetType()"
        expressions["Exact" + element] = f"{array} == typeof({element}[])"
        expressions["Element" + element] = f"{array}.GetElementType() == typeof({element})"
        vector = f"typeof({element}[])"
        expressions["Make" + element] = f"typeof({element}).MakeArrayType() == {vector}"
        expressions["Rebuild" + element] = f"{array}.GetElementType().MakeArrayType() == {vector}"
        expressions["Shape" + element] = (
            f"{vector}.IsSZArray && {vector}.HasElementType && !{vector}.IsVariableBoundArray"
        )
        expressions["Base" + element] = f"{vector}.BaseType == typeof(Array)"
        expressions["Accept" + element] = f"typeof(Array).IsAssignableFrom({vector})"
        matrix = f"typeof({element}[,])"
        expressions["MdElement" + element] = f"{matrix}.GetElementType() == typeof({element})"
        expressions["MdVector" + element] = f"{matrix}.GetElementType().MakeArrayType() == {vector}"
        expressions["MdShape" + element] = (
            f"{matrix}.IsArray && {matrix}.HasElementType && !{matrix}.IsSZArray && {matrix}.IsVariableBoundArray"
        )
        expressions["MdBase" + element] = f"{matrix}.BaseType == typeof(Array) && {matrix}.IsSubclassOf(typeof(Array))"
    for rank in range(2, 33):
        expressions[f"MdRank{rank}"] = f"typeof(int[{',' * (rank - 1)}]).GetArrayRank() == {rank}"
    # Non-zero lower bounds produce a rank-one MD array, distinct from a vector.
    variable = "Array.CreateInstance(typeof(int), new[] { x & 3 }, new[] { -1 }).GetType()"
    expressions.update({
        "MdNew": "new int[x & 3, 2].GetType() == typeof(int[,])",
        "MdThree": "new int[1, x & 3, 2].GetType() == typeof(int[,,])",
        "MdNewElement": "new int[2, 0].GetType().GetElementType() == typeof(int)",
        "MdNewRank": "new int[x & 3, 1, 0].GetType().GetArrayRank() == 3",
        "MdCreated": "Array.CreateInstance(typeof(int), x & 3, 1).GetType() == typeof(int[,])",
        "MdBounded": "Array.CreateInstance(typeof(int), new[] { 1, x & 3 }, new[] { 7, -3 }).GetType() == typeof(int[,])",
        "MdVariableRank": f"{variable}.GetArrayRank() == 1",
        "MdVariableName": f'{variable}.FullName == "System.Int32[*]"',
        "MdVariableFlag": f"{variable}.IsVariableBoundArray",
        "MdVariableDistinct": f"{variable} == typeof(int[])",
        "MdVariableFrom": f"{variable}.IsAssignableFrom(typeof(int[]))",
        "MdVariableTo": f"{variable}.IsAssignableTo(typeof(int[]))",
        "MdVariableUnsigned": f"{variable}.IsAssignableFrom(typeof(uint[]))",
        "MdZero": "Array.CreateInstance(typeof(int), new[] { x & 3 }, new int[1]).GetType() == typeof(int[])",
        "MdName": 'typeof(ulong[,,]).FullName == "System.UInt64[,,]"',
        "MdSimple": 'typeof(string[,]).Name == "String[,]"',
        "MdSpace": 'typeof(float[,]).Namespace == "System"',
        "MdSubtype": "typeof(Array).IsAssignableFrom(typeof(byte[,,]))",
        "MdReverse": "typeof(int[,]).IsAssignableFrom(typeof(Array))",
        "MdEqual": "typeof(uint[,]).Equals(typeof(int[,]))",
        "MdEquivalent": "typeof(int[,]).IsEquivalentTo(typeof(uint[,]))",
        "MdSigned": "typeof(int[,]).IsAssignableFrom(typeof(uint[,]))",
        "MdUnsigned": "typeof(ulong[,,]).IsAssignableTo(typeof(long[,,]))",
        "MdBytes": "typeof(sbyte[,]).IsAssignableFrom(typeof(byte[,]))",
        "MdShorts": "typeof(short[,]).IsAssignableTo(typeof(ushort[,]))",
        "MdBool": "typeof(bool[,]).IsAssignableTo(typeof(byte[,]))",
        "MdChar": "typeof(char[,]).IsAssignableTo(typeof(ushort[,]))",
        "MdFloat": "typeof(float[,]).IsAssignableTo(typeof(int[,]))",
        "MdCovariant": "typeof(object[,]).IsAssignableFrom(typeof(string[,]))",
        "MdContravariant": "typeof(object[,,]).IsAssignableTo(typeof(string[,,]))",
        "MdNotSubclass": "typeof(string[,]).IsSubclassOf(typeof(object[,]))",
        "MdDifferentRanks": "typeof(int[,]).IsAssignableFrom(typeof(int[,,]))",
        "MdReducedRankMismatch": "typeof(int[]).IsAssignableFrom(typeof(uint[,]))",
        "MdCovariantRankMismatch": "typeof(object[,]).IsAssignableFrom(typeof(string[]))",
        "MdUnsupported": "typeof(double[,]).IsArray",
        "MdNested": "typeof(int[][,]).IsArray",
        "ArrayName": 'typeof(Array).FullName == "System.Array"',
        "ArrayClass": "typeof(Array).IsClass && typeof(Array).IsAbstract && !typeof(Array).IsSealed",
        "ArrayDefinition": "typeof(Array).IsTypeDefinition && !typeof(Array).IsValueType",
        "ArrayFlags": "!typeof(Array).IsSZArray && !typeof(Array).IsArray && !typeof(Array).HasElementType",
        "ArrayElement": "typeof(Array).GetElementType() == null",
        "ArrayBase": "typeof(Array).BaseType == typeof(object)",
        "ArrayChain": "typeof(string[]).BaseType.BaseType == typeof(object)",
        "OtherArray": "typeof(Other.Array) == typeof(Array)",
        "OtherBase": "typeof(Other.Array).BaseType == typeof(object)",
        "OtherAssign": "typeof(Array).IsAssignableFrom(typeof(Other.Array))",
        "OtherVector": "typeof(Other.Array).IsAssignableFrom(typeof(string[]))",
        "ArrayFromScalar": "typeof(Array).IsAssignableFrom(typeof(uint))",
        "ArrayFromObject": "typeof(Array).IsAssignableFrom(typeof(object))",
        "ArrayFromSelf": "typeof(Array).IsAssignableFrom(typeof(Array))",
        "ArrayToObject": "typeof(Array).IsAssignableTo(typeof(object))",
        "ArrayToVector": "typeof(Array).IsAssignableTo(typeof(object[]))",
        "ArrayFromBase": "typeof(int[]).IsAssignableFrom(typeof(Array))",
        "ArrayToBase": "typeof(string[]).IsAssignableTo(typeof(Array))",
        "ArraySubclass": "typeof(ulong[]).IsSubclassOf(typeof(Array))",
        "ArrayNotSubclass": "typeof(Array).IsSubclassOf(typeof(Array))",
        "ArrayNotEqual": "typeof(int[]).Equals(typeof(Array))",
        "ArrayNotEquivalent": "typeof(Array).IsEquivalentTo(typeof(object[]))",
        "ArrayCovariant": "typeof(object).MakeArrayType().IsAssignableFrom(typeof(string).MakeArrayType())",
        "ArrayContravariant": "typeof(object).MakeArrayType().IsAssignableTo(typeof(string).MakeArrayType())",
        "ArrayReduced": "typeof(uint).MakeArrayType().IsAssignableTo(typeof(int).MakeArrayType())",
        "ArrayScalar": "typeof(uint[]).GetElementType().IsAssignableTo(typeof(int[]).GetElementType())",
        "Distinct": "new bool[0].GetType() == new byte[0].GetType()",
        "Separate": "new object[0].GetType() == new string[0].GetType()",
        "Flags": "typeof(byte[]).IsSZArray && typeof(string[]).IsArray && !typeof(long[]).IsTypeDefinition",
        "Covariant": "typeof(object[]).IsAssignableFrom(typeof(string[]))",
        "Invariant": "typeof(object[]).IsAssignableFrom(typeof(int[]))",
        "Name": 'new char[1].GetType().FullName == "System.Char[]"',
        "WideDistinct": "new ulong[x & 3].GetType() == new long[x & 3].GetType()",
        "WideElement": "new ulong[1].GetType().GetElementType() == typeof(long)",
        "WideSigned": "new long[1].GetType() == typeof(ulong[])",
        "WideUnsigned": "new ulong[1].GetType() == typeof(long[])",
        "WideName": 'new ulong[1].GetType().FullName == "System.UInt64[]"',
        "WideElementName": 'typeof(ulong[]).GetElementType().Name == "UInt64"',
        "WideEquals": "typeof(ulong[]).Equals(typeof(long[]))",
        "WideEquivalent": "typeof(ulong[]).IsEquivalentTo(typeof(long[]))",
        "WideSubclass": "typeof(ulong[]).IsSubclassOf(typeof(long[]))",
        "WideScalar": "typeof(ulong).IsAssignableFrom(typeof(long))",
        "WideWidth": "typeof(ulong[]).IsAssignableFrom(typeof(int[]))",
        "WideFrom": "typeof(ulong[]).IsAssignableFrom(typeof(long[]))",
        "WideTo": "typeof(ulong[]).IsAssignableTo(typeof(long[]))",
        "ShortDistinct": "new short[1].GetType() == new ushort[1].GetType()",
        "ShortName": 'new short[1].GetType().FullName == "System.Int16[]"',
        "UShortName": 'new ushort[1].GetType().FullName == "System.UInt16[]"',
        "ShortFrom": "typeof(short[]).IsAssignableFrom(typeof(ushort[]))",
        "ShortTo": "typeof(short[]).IsAssignableTo(typeof(ushort[]))",
        "ShortChar": "typeof(char[]).IsAssignableFrom(typeof(ushort[]))",
        "ShortWidth": "typeof(short[]).IsAssignableFrom(typeof(ulong[]))",
        "ShortScalar": "typeof(short).IsAssignableFrom(typeof(ushort))",
        "ShortSubclass": "typeof(short[]).IsSubclassOf(typeof(ushort[]))",
        "ShortEquals": "typeof(short[]).Equals(typeof(ushort[]))",
        "MakeNested": "typeof(int[]).MakeArrayType().IsSZArray",
        "MakeLocal": "typeof(Other.Array).MakeArrayType().IsSZArray",
        "MakeUnsupported": "typeof(double).MakeArrayType().IsSZArray",
        "Jagged": "typeof(byte[][]) == typeof(byte[])",
        "Matrix": "typeof(int[,]) == typeof(int[])",
    })
    for element, other, fullname, unrelated in (("sbyte", "byte", "SByte", "bool"),
                                                 ("uint", "int", "UInt32", "float")):
        direct = f"typeof({element}[])"
        opposite = f"typeof({other}[])"
        expressions.update({
            element + "Name": f'{direct}.FullName == "System.{fullname}[]"',
            element + "Element": f'{direct}.GetElementType().Name == "{fullname}"',
            element + "Distinct": f"new {element}[x & 3].GetType() == new {other}[x & 3].GetType()",
            element + "Equals": f"{direct}.Equals({opposite})",
            element + "Equivalent": f"{direct}.IsEquivalentTo({opposite})",
            element + "Subclass": f"{direct}.IsSubclassOf({opposite})",
            element + "From": f"{direct}.IsAssignableFrom({opposite})",
            element + "To": f"{direct}.IsAssignableTo({opposite})",
            element + "Scalar": f"typeof({element}).IsAssignableFrom(typeof({other}))",
            element + "Unrelated": f"{direct}.IsAssignableFrom(typeof({unrelated}[]))",
            element + "Width": f"{direct}.IsAssignableTo(typeof(ushort[]))",
        })
    methods = "".join(f"public static int {name}(int x) => {expr} ? 1 : 0;\n"
                      for name, expr in expressions.items())
    calls = "".join(f"Write({name});\n" for name in expressions)
    # Catch rank errors in the caller so a wrong ArgumentException is a value mismatch.
    for name, receiver in [("Rank" + e, f"new {e}[x & 3].GetType()") for e in elements] + [
        ("ClassRank", "typeof(Array)"),
        ("ScalarRank", "typeof(byte[]).GetElementType()"),
        ("MixedRank", "(x < 0 ? typeof(int[]) : typeof(Array))"),
    ]:
        methods += f"""
    public static int {name}(int x) {{
        try {{ return {receiver}.GetArrayRank(); }}
        catch (ArgumentException) {{ return -1; }}
    }}
"""
        calls += f"Write({name});\n"
    for element, opposite in (("short", "ushort"), ("ushort", "short"), ("long", "ulong"), ("ulong", "long")):
        methods += f"""
    public static int Box{element}(int x) {{
        var a = new {element}[1];
        a[0] = unchecked(({element})x);
        object boxed = a[0];
        GC.Collect();
        Type actual = boxed.GetType();
        if (actual != typeof({element})) return -1;
        if (actual == typeof({opposite})) return -2;
        if (actual != a.GetType().GetElementType()) return -3;
        return unchecked((int)({element})boxed);
    }}
"""
        calls += f"Write(Box{element});\n"
    return """using System;
namespace Other { public sealed class Array { } }
public static class Entry {
    static void Write(Converter<int, int> f) {
        int[] x = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine(f.Method.Name + "\\t" + string.Join("\\t", Array.ConvertAll(x, f)));
    }
""" + methods + "public static void Main() {\n" + calls + "}\n}\n"


def noncanonical_matrix(caller, out):
    # Roslyn emits a 37-byte ARRAY I4 blob with 32 zero lower bounds.
    # Change only the last compressed signed bound to +1. The current decoder
    # deliberately admits canonical shapes only, and must not alias this to int[,...].
    shape = bytes([37, 0x14, 8, 32, 0, 32]) + bytes(32)
    image = caller.read_bytes()
    require(image.count(shape) == 1, "expected one rank-32 TypeSpec shape")
    changed = out / "noncanonical.dll"
    changed.write_bytes(image.replace(shape, shape[:-1] + bytes([2])))
    return changed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    images = framework(opts.runtime.resolve())
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}')
    caller = build(out / "caller", "Vectors", source(),
                   "<OutputType>Exe</OutputType><UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], cwd=out, timeout=90)
    (out / "oracle.tsv").write_bytes(oracle)
    values = {r[0]: list(map(int, r[1:])) for r in (line.split("\t") for line in oracle.decode().splitlines())}
    require(len(values) == 312 and all(len(row) == len(INPUTS) for row in values.values()), "oracle shape")
    changed = noncanonical_matrix(caller, out)
    for label, deps in (("isolated", []), ("loaded", images)):
        actual, events, managed = invoke(opts.hosts.resolve(), out, label, deps, caller, values)
        require(not managed.stat().st_size, label + " unexpected linked events")
        visits = Counter(row[0] for row in events if row[2] == "10072")
        counts = {"Distinct": 2, "Separate": 2, "Name": 1, "WideDistinct": 2, "WideElement": 1,
                  "WideSigned": 1, "WideUnsigned": 1, "WideName": 1}
        counts.update({name: 1 for name in values if name.startswith(("Exact", "Element", "Rebuild", "Rank"))})
        counts.update({name: 1 for name in values if name.startswith(("MdNew", "MdVariable"))})
        counts.update({"MdThree": 1, "MdBounded": 1, "MdCreated": 1, "MdZero": 1})
        counts.update({"sbyteDistinct": 2, "uintDistinct": 2})
        counts.update({"ShortDistinct": 2, "ShortName": 1, "UShortName": 1})
        counts.update({name: 2 for name in values if name.startswith("Box")})
        require(visits == {"Entry::" + k: v * len(INPUTS) for k, v in counts.items()},
                label + " Object.GetType dispatches")
        # ImageQuery.MakeArray and ArrayRank are VM services. Count each independently,
        # including unsupported element identities and handled rank exceptions.
        queries = Counter((row[0], row[3]) for row in events if row[2] == "10125")
        expected_queries = {}
        for name in values:
            if name.startswith(("Make", "Rebuild", "MdVector")):
                expected_queries["Entry::" + name, "0000001F"] = len(INPUTS)
            elif name in ("ArrayCovariant", "ArrayContravariant", "ArrayReduced"):
                expected_queries["Entry::" + name, "0000001F"] = 2 * len(INPUTS)
            elif name.startswith(("Rank", "MdRank")) or name.endswith("Rank"):
                expected_queries["Entry::" + name, "00000020"] = len(INPUTS)
        require(queries == expected_queries, label + " array query dispatches")
        for name, answers in values.items():
            expected = [(value, 0) for value in answers]
            if name in ("Jagged", "MdUnsupported", "MdNested"):
                expected = [(-2147483648, 5)] * len(INPUTS)
                require(not any(r[0] == "Entry::" + name for r in events), label + " executed " + name)
            elif name in ("MakeNested", "MakeLocal", "MakeUnsupported"):
                expected = [(-2147483648, 5)] * len(INPUTS)
            require([actual[name, x] for x in INPUTS] == expected, label + " " + name)
        neighbors = {name: values[name] for name in ("MdRank32", "MdRank31")}
        probe, trace, managed = invoke(opts.hosts.resolve(), out, label + "_bounds", deps, changed, neighbors)
        require(not managed.stat().st_size and not any(r[0] == "Entry::MdRank32" for r in trace),
                label + " noncanonical bounds executed")
        require(all(probe["MdRank32", x] == (-2147483648, 5) for x in INPUTS),
                label + " noncanonical bounds accepted")
        require([probe["MdRank31", x] for x in INPUTS] == [(y, 0) for y in values["MdRank31"]],
                label + " adjacent rank changed")
        print(label, "PASS 1530 array rows, 15 rejected tokens, 15 rejected constructions,"
                     " 5 noncanonical bounds rejected, 5 adjacent ranks preserved")


if __name__ == "__main__":
    main()
