using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;

if (Environment.Version.Major != 10 || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException("Requires little-endian .NET 10");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => unchecked((ushort)op.Value));
var operations = new HashSet<ushort>();
var arrayOps = new HashSet<(ushort, Type)>();
var methodOps = new HashSet<(string, ushort)>();
var targets = new Dictionary<string, ushort>
{
    ["RestoreGrid"] = 0x74, ["CloneCells"] = 0x6f,
    ["GetAt"] = 0xa3, ["PutAt"] = 0xa4, [nameof(ArrayCases.AddressAt)] = 0x8f,
    [nameof(ArrayCases.Length)] = 0x8d, [nameof(ArrayCases.NullLength)] = 0x8e,
    ["ChildAt"] = 0x8f, ["Bounded"] = 0x73, ["BoundedCube"] = 0x73, ["BoundedGrid"] = 0x73,
    [nameof(ArrayCases.WideVector)] = 0x8f,
    ["BoundedLong"] = 0x73, ["BoundedUnsigned"] = 0x73
};
var wideAddresses = new Dictionary<string, Type>
{
    [nameof(ArrayCases.SignedAddress)] = typeof(long[,]),
    [nameof(ArrayCases.UnsignedAddress)] = typeof(ulong[,]),
    [nameof(ArrayCases.EmptyWideAddress)] = typeof(long[,,]),
    ["WideAt"] = typeof(long[,]),
    ["ReturnWide"] = typeof(ulong[,,])
};
var cubeCalls = new Dictionary<string, string>
{
    [nameof(ArrayCases.CubeRead)] = "Get",
    [nameof(ArrayCases.CubeWrite)] = "Set",
    [nameof(ArrayCases.CubeAddress)] = "Address"
};
var gridCalls = new Dictionary<string, string>
{
    [nameof(ArrayCases.GridRead)] = "Get",
    [nameof(ArrayCases.GridWrite)] = "Set",
    [nameof(ArrayCases.GridNameAddress)] = "Address",
    [nameof(ArrayCases.GridAddress)] = "Address"
};
var copyCalls = new Dictionary<string, int>
{
    [nameof(ArrayCases.MatrixCopyRange)] = 5, [nameof(ArrayCases.GridCopyRange)] = 5,
    [nameof(ArrayCases.WideRange)] = 5,
    [nameof(ArrayCases.CopyWrongRank)] = 3, [nameof(ArrayCases.CopyWrongElement)] = 3
};
var cloneCasts = new Dictionary<string, Type>
{
    ["WideClone"] = typeof(long[,]), ["CloneConcrete"] = typeof(Array),
    ["CloneMatrixCells"] = typeof(int[,]), ["CloneCubeCells"] = typeof(int[,,]),
    ["ClonePayloads"] = typeof(Payload[]), ["CloneParcels"] = typeof(Parcel[]),
    ["CloneCells"] = typeof(Array), ["CopyGrid"] = typeof(Payload[,]), ["CopyBox"] = typeof(Parcel[,,])
};
var loads = new HashSet<Type>();
var stores = new HashSet<Type>();

// Record real instruction offsets. Do not search for an opcode inside an operand.
int Inspect(MethodBase method)
{
    int site = -1;
    var body = method.GetMethodBody();
    if (method.Name == nameof(ArrayCases.GridCursorOwner) &&
        body.LocalVariables.Any(v => v.LocalType.IsArray))
        throw new InvalidDataException("the cursor must outlive the local array");
    var il = body.GetILAsByteArray();
    for (int pc = 0; pc < il.Length;)
    {
        int offset = pc;
        ushort op = il[pc++];
        if (op == 0xfe) op = (ushort)(0xfe00 | il[pc++]);
        operations.Add(op);
        methodOps.Add((method.Name, op));
        bool trap = targets.TryGetValue(method.Name, out ushort expected) && op == expected;
        if (trap && op == 0x74 && method.Module.ResolveType(BitConverter.ToInt32(il, pc)) != typeof(Payload[,]))
            throw new InvalidDataException("expected a checked Payload[,] cast");
        if (trap && op == 0x73)
        {
            var array = method.Name == "Bounded" ? typeof(int[,]) :
                method.Name == "BoundedLong" ? typeof(long[,]) :
                method.Name == "BoundedUnsigned" ? typeof(ulong[,]) :
                method.Name == "BoundedGrid" ? typeof(Payload[,]) : typeof(int[,,]);
            var ctor = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            var parameters = Enumerable.Repeat(typeof(int), 2 * array.GetArrayRank());
            if (ctor is not ConstructorInfo || ctor.DeclaringType != array ||
                !ctor.GetParameters().Select(p => p.ParameterType).SequenceEqual(parameters))
                throw new InvalidDataException($"expected {array} lower-bound constructor");
        }
        if (op == 0x6f && method.Name == "CopyPacked")
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = callee.DeclaringType == typeof(System.Collections.BitArray) &&
                callee.Name == nameof(System.Collections.BitArray.CopyTo) &&
                callee.GetParameters().Select(p => p.ParameterType).SequenceEqual(new[] { typeof(Array), typeof(int) });
        }
        if (op == 0x28 && copyCalls.TryGetValue(method.Name, out var arity))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            Type[] signature = arity == 3 ? [typeof(Array), typeof(Array), typeof(int)]
                : [typeof(Array), typeof(int), typeof(Array), typeof(int), typeof(int)];
            trap = callee.DeclaringType == typeof(Array) && callee.Name == nameof(Array.Copy) &&
                   callee.GetParameters().Select(p => p.ParameterType).SequenceEqual(signature);
        }
        if (op == 0x28 && method.Name is nameof(ArrayCases.WideRead) or nameof(ArrayCases.WideWrite))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = method.Name == nameof(ArrayCases.WideRead)
                ? callee.DeclaringType == typeof(long[,]) && callee.Name == "Get"
                : callee.DeclaringType == typeof(ulong[,]) && callee.Name == "Set";
        }
        if (op == 0x28 && wideAddresses.TryGetValue(method.Name, out var matrix))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            var element = matrix.GetElementType().MakeByRefType();
            trap = callee is MethodInfo address && address.DeclaringType == matrix &&
                address.Name == "Address" && address.ReturnType == element &&
                address.GetParameters().Select(p => p.ParameterType).SequenceEqual(
                    Enumerable.Repeat(typeof(int), matrix.GetArrayRank()));
        }
        if (op == 0x28 && gridCalls.TryGetValue(method.Name, out var gridMember))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = callee is MethodInfo grid && grid.DeclaringType == typeof(Payload[,]) && grid.Name == gridMember;
        }
        if (op == 0x28 && cubeCalls.TryGetValue(method.Name, out var member))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = callee is MethodInfo info && info.DeclaringType == typeof(int[,,]) && info.Name == member;
        }
        if (op == 0x6f && method.Name is nameof(ArrayCases.OriginDimension) or "ReadDimension")
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = callee.DeclaringType == typeof(Array) && callee.Name == nameof(Array.GetLength);
        }
        if (op == 0x6f && cloneCasts.TryGetValue(method.Name, out var expectedType))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            if (callee is not MethodInfo clone || clone.DeclaringType != typeof(Array) ||
                clone.Name != nameof(Array.Clone) || clone.ReturnType != typeof(object) ||
                clone.GetParameters().Length != 0 || pc + 9 > il.Length || il[pc + 4] != 0x74 ||
                method.Module.ResolveType(BitConverter.ToInt32(il, pc + 5)) != expectedType)
                throw new InvalidDataException($"expected Array.Clone and cast to {expectedType}");
        }
        if (op == 0x28 && method.Name == "ClearCells")
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = callee.DeclaringType == typeof(Array) && callee.Name == nameof(Array.Clear) &&
                callee.GetParameters().Select(p => p.ParameterType).SequenceEqual(
                    new[] { typeof(Array), typeof(int), typeof(int) });
        }
        if (op == 0x28 && method.Name == nameof(ArrayCases.MatrixAddress))
        {
            var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            trap = callee is MethodInfo info && info.DeclaringType == typeof(int[,]) &&
                   info.Name == "Address" && info.ReturnType == typeof(int).MakeByRefType();
        }
        if (op is 0x8d or 0x8f or 0xa3 or 0xa4)
        {
            Type type = method.Module.ResolveType(BitConverter.ToInt32(il, pc));
            arrayOps.Add((op, type));
            Type target = method.Name == nameof(ArrayCases.WideVector) ? typeof(long) :
                method.Name == "ChildAt" ? typeof(Parcel) : typeof(Payload);
            if (trap && type != target) throw new InvalidDataException(method.Name);
        }
        if (op is 0x7b or 0x7c or 0x7d)
        {
            var field = method.Module.ResolveField(BitConverter.ToInt32(il, pc));
            if (op == 0x7c)
            {
                if (field.FieldType != typeof(Payload) && field.DeclaringType != typeof(Payload) &&
                    field.DeclaringType != typeof(CellPair))
                    throw new InvalidDataException(field.Name);
            }
            else if (field.DeclaringType == typeof(Payload) || field.DeclaringType == typeof(Parcel))
                (op == 0x7b ? loads : stores).Add(field.FieldType);
        }
        if (trap)
        {
            if (site >= 0) throw new InvalidDataException("ambiguous trap site");
            site = offset;
        }
        pc += codes[op].OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineI or OperandType.ShortInlineVar or OperandType.ShortInlineBrTarget => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineI or OperandType.InlineBrTarget or OperandType.InlineField or
            OperandType.InlineTok or OperandType.InlineString or OperandType.InlineMethod or OperandType.InlineType or OperandType.ShortInlineR => 4,
            OperandType.InlineR or OperandType.InlineI8 => 8,
            _ => throw new InvalidDataException(codes[op].Name)
        };
        if (pc > il.Length) throw new InvalidDataException(method.Name);
    }
    return site;
}

int[] inputs = [1, 0, 2, 3, -1, -2, 7, 31, int.MinValue, int.MaxValue];
using var output = new StreamWriter(args[0]);
int rows = 0, failures = 0, methods = 0;
var entries = typeof(ArrayCases).GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static);
var offsets = entries.ToDictionary(m => m.Name, Inspect);
foreach (var (name, expected, input, outputOnly) in new (string, Type, bool, bool)[]
{
    ("RewriteName", typeof(string), false, false), ("RewriteValues", typeof(int[]), false, false),
    ("AssignFirst", typeof(Owner), false, false), ("AssignSecond", typeof(TwinOwner), false, false),
    ("MoveOwner", typeof(Owner), true, false), ("ReadNames", typeof(string), true, false),
    ("ReplaceVector", typeof(int[]), false, true), ("CopyPayload", typeof(Payload), true, false)
})
{
    var parameter = entries.Single(m => m.Name == name).GetParameters()[0];
    if (parameter.ParameterType != expected.MakeByRefType() || parameter.IsIn != input ||
        parameter.IsOut != outputOnly) throw new InvalidDataException($"bad directed reference in {name}");
}
foreach (var pair in new (string, ushort)[]
{
    ("MoveOwner", 0x50), ("MoveOwner", 0x51), ("ReplaceVector", 0x51),
    ("ExchangeNames", 0x50), ("ExchangeNames", 0x51), ("CopyPayload", 0x71), ("CopyPayload", 0x81),
    (nameof(ArrayCases.GridFieldTypes), 0x7c), (nameof(ArrayCases.GridSoleFieldRoot), 0x7c)
})
    if (!methodOps.Contains(pair)) throw new InvalidDataException($"missing field address operation {pair}");
if (offsets["CopyPacked"] < 0 || offsets["RestoreGrid"] < 0 || offsets["CloneCells"] < 0 || offsets["ReadDimension"] < 0 ||
    !methodOps.Contains((nameof(ArrayCases.ErasedGridTypes), 0x75)))
    throw new InvalidDataException("missing erased array clone or type test");
if (cloneCasts.Keys.Any(name => !methodOps.Contains((name, 0x6f))))
    throw new InvalidDataException("missing array clone");
if (wideAddresses.Keys.Any(name => offsets[name] < 0) ||
    offsets[nameof(ArrayCases.WideVector)] < 0 ||
    !methodOps.Contains(("ReplaceWide", 0x4c)) || !methodOps.Contains(("ReplaceWide", 0x55)))
    throw new InvalidDataException("missing wide address or indirect load/store");
if (offsets["BoundedLong"] < 0 || offsets["BoundedUnsigned"] < 0 ||
    offsets[nameof(ArrayCases.WideRead)] < 0 || offsets[nameof(ArrayCases.WideWrite)] < 0)
    throw new InvalidDataException("missing wide array operation");
if (copyCalls.Keys.Any(name => offsets[name] < 0)) throw new InvalidDataException("missing array copy");
if (gridCalls.Keys.Any(name => offsets[name] < 0)) throw new InvalidDataException("missing grid operation");
if (offsets["BoundedGrid"] < 0 || offsets["ClearCells"] < 0 || offsets["Bounded"] < 0 || offsets["BoundedCube"] < 0 || cubeCalls.Keys.Any(name => offsets[name] < 0) ||
    offsets[nameof(ArrayCases.OriginDimension)] < 0)
    throw new InvalidDataException("missing matrix instruction");
foreach (var method in entries.Where(m => m.IsPublic))
{
    var run = method.CreateDelegate<Func<int, int, int>>();
    string origin = method.Name switch
    {
        nameof(ArrayCases.ErasedDimension) => "ReadDimension",
        nameof(ArrayCases.ErasedBitDestination) => "CopyPacked",
        nameof(ArrayCases.ErasedGridCast) => "RestoreGrid",
        nameof(ArrayCases.ErasedGridNull) => "CloneCells",
        nameof(ArrayCases.ReadAt) => "GetAt",
        nameof(ArrayCases.WriteAt) => "PutAt",
        nameof(ArrayCases.NestedAddress) => "ChildAt",
        nameof(ArrayCases.ExplicitOrigins) or nameof(ArrayCases.OriginLengths) => "Bounded",
        nameof(ArrayCases.CubeOrigins) or nameof(ArrayCases.CubeLengths) => "BoundedCube",
        nameof(ArrayCases.ClearMatrix) or nameof(ArrayCases.EmptyMatrixClear) => "ClearCells",
        nameof(ArrayCases.StructGridOrigins) or nameof(ArrayCases.StructGridLengths) => "BoundedGrid",
        _ => method.Name
    };
    int site = offsets[origin];
    int token = entries.Single(m => m.Name == origin).MetadataToken;
    output.WriteLine($"{method.Name} {inputs.Length * inputs.Length} {origin} {token:X8}");
    ++methods;
    foreach (int x in inputs)
    foreach (int y in inputs)
    {
        int result = 0, offset = -1;
        string reason = "-";
        try { result = run(x, y); }
        catch (Exception e) when ((copyCalls.ContainsKey(origin) &&
                                   e is ArgumentException or RankException or ArrayTypeMismatchException) ||
                                  (origin == "CopyPacked" && e is ArgumentException) ||
                                  (origin == "RestoreGrid" && e is InvalidCastException) ||
                                  e is NullReferenceException or IndexOutOfRangeException or OverflowException ||
                                  ((origin is "Bounded" or "BoundedCube" or "BoundedGrid") && e is ArgumentOutOfRangeException))
        {
            if (site < 0) throw;
            reason = e.GetType().FullName;
            offset = site;
            ++failures;
        }
        output.WriteLine($"{x} {y} {result} {offset} {reason}");
        ++rows;
    }
}
foreach (Type type in new[] { typeof(int), typeof(long), typeof(string), typeof(int[]), typeof(Owner), typeof(Payload) })
    if (!loads.Contains(type) || !stores.Contains(type))
        throw new InvalidDataException($"missing field access for {type}");
foreach (Type type in new[] { typeof(Payload), typeof(Parcel) })
foreach (ushort op in new ushort[] { 0x8d, 0x8f, 0xa3, 0xa4 })
    if (!arrayOps.Contains((op, type))) throw new InvalidDataException($"missing {type} opcode {op:x}");
foreach (ushort op in new ushort[] { 0x73, 0x7b, 0x7c, 0x7d, 0x81, 0x8c, 0x8e, 0xa5, 0xfe15 })
    if (!operations.Contains(op)) throw new InvalidDataException($"missing opcode {op:x}");
foreach (var pair in new (string, ushort)[] {
    ("TakeAndClear", 0xa3), ("TakeAndClear", 0xfe15), ("Restore", 0xa4),
    ("Exchange", 0x71), ("Exchange", 0x81), ("ChildAt", 0x7c),
    (nameof(ArrayCases.RoundTrip), 0x7c), (nameof(ArrayCases.RoundTrip), 0x71),
    (nameof(ArrayCases.Retarget), 0x7c), (nameof(ArrayCases.HeldAcrossAllocations), 0x7c)
})
    if (!methodOps.Contains(pair)) throw new InvalidDataException($"missing IL {pair}");
Console.WriteLine($".NET {Environment.Version} methods={methods} rows={rows} faults={failures}");
