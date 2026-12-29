using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using static GenericCases;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var owner = typeof(GenericCases);
var module = owner.Module;
using var pe = new PEReader(File.OpenRead(owner.Assembly.Location));
var metadata = pe.GetMetadataReader();
if (owner.IsGenericType || metadata.GetTableRowCount(TableIndex.TypeSpec) != 0 ||
    metadata.GetTableRowCount(TableIndex.MethodSpec) != 6)
    throw new InvalidDataException("Expected six MethodSpecs and no TypeSpec");
using var trace = new StreamWriter("generics.txt");
var seen = new HashSet<int>();
int calls = 0;

void Check(Func<int, int> entry, Func<int, int> expected, string target, int arity,
           bool constrained = false, bool local = false, int repetitions = 1)
{
    var definition = owner.GetMethod(target, BindingFlags.NonPublic | BindingFlags.Static)!;
    var types = definition.GetGenericArguments();
    Type result = types[^1];
    var constraints = result.GenericParameterAttributes;
    bool hasStruct = constraints.HasFlag(GenericParameterAttributes.NotNullableValueTypeConstraint)
        && result.GetGenericParameterConstraints().Contains(typeof(ValueType));
    var slots = definition.GetMethodBody()!.LocalVariables;
    if (!definition.IsGenericMethodDefinition || types.Length != arity ||
        definition.ReturnType != result || hasStruct != constrained ||
        (local && !slots.Any(slot => slot.LocalType == result)) ||
        !types.All(t => definition.GetParameters().Any(p => p.ParameterType == t)))
        throw new InvalidDataException($"Unexpected method signature or locals for {target}");

    // The wrappers use only ldarg.0, small constants, integer arithmetic,
    // direct calls and ret. Decode operand widths, never search token bytes.
    byte[] il = entry.Method.GetMethodBody()!.GetILAsByteArray()!;
    var tokens = new List<int>();
    for (int offset = 0; offset < il.Length;)
    {
        switch (il[offset++])
        {
            case 0x02 or >= 0x15 and <= 0x1e or 0x2a or 0x58 or 0x59 or 0x5f or 0x65 or 0x66:
                break;
            case 0x1f:
                ++offset;
                break;
            case 0x28:
                int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset));
                offset += 4;
                if ((token >> 24) != 0x2b || module.ResolveMethod(token) is not MethodInfo callee ||
                    callee.Module != module || callee.GetGenericMethodDefinition() != definition ||
                    callee.GetGenericArguments().Any(t => t != typeof(int)))
                    throw new InvalidDataException($"Unexpected call in {entry.Method.Name}");
                tokens.Add(token);
                seen.Add(token);
                break;
            default:
                throw new InvalidDataException($"Unexpected wrapper IL {Convert.ToHexString(il)}");
        }
    }
    if (tokens.Count != repetitions || tokens.Distinct().Count() != 1)
        throw new InvalidDataException($"Unexpected instantiations in {entry.Method.Name}");
    Console.WriteLine($"{entry.Method.Name} 0x{tokens[0]:X8} x{tokens.Count} {target} " +
        $"0x{definition.MetadataToken:X8} arity={arity} locals={string.Join(',', slots.Select(l => l.LocalType.Name))}");
    trace.Write(entry.Method.Name);
    foreach (int arg in new[] { int.MinValue, -7, -2, -1, 0, 1, 2, 3, int.MaxValue })
    {
        int value = entry(arg);
        if (value != expected(arg))
            throw new InvalidDataException($"{entry.Method.Name}({arg}) returned {value}");
        trace.Write($" {arg} {value}");
        ++calls;
    }
    trace.WriteLine();
}

Check(Plain, x => x, "Identity", 1);
Check(Restricted, x => ~x, "Constrained", 1, constrained: true);
Check(Branch, x => unchecked(x + (x < 0 ? -11 : 7)), "Select", 1);
Check(Local, x => (x & 1) == 0 ? x : ~x, "Walk", 1, constrained: true, local: true);
Check(Repeat, x => x < 0 ? -1 : 1, "Select", 1, repetitions: 2);
Check(Second, x => unchecked(x + ((x & 1) == 0 ? 5 : -7)), "Pair", 2, constrained: true, local: true);
Check(Third, x => (x & 1) == 0 ? x : unchecked(-x), "Triple", 3, constrained: true, local: true);
MixedReference.Verify();
Console.WriteLine($"{Environment.Version} specs={seen.Count} cases={calls} mixed=189");
