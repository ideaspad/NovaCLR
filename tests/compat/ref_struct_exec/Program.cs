using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Security.Cryptography;

if (Environment.Version.Major != 10 || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException("Requires little-endian .NET 10");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => unchecked((ushort)op.Value));
var operations = new HashSet<ushort>();
var loads = new HashSet<Type>();
var stores = new HashSet<Type>();

// Record real instruction offsets. Do not search for an opcode inside an operand.
int Inspect(MethodBase method)
{
    int site = -1;
    bool branch = method.Name is nameof(RefCases.BranchBoxCast) or nameof(RefCases.BranchBoxJoin);
    bool returned = method.Name is "FieldBox" or "HoldReturned" or "NewOwner" or
        nameof(RefCases.ReturnedAlias) or nameof(RefCases.ReturnedCast);
    int addressReturns = 0;
    bool relay = method.Name is nameof(RefCases.RelayBox) or nameof(RefCases.RelayBoxCast) or
                 nameof(RefCases.DirectedBox);
    var alias = method.Name switch
    {
        nameof(RefCases.NestedBoxCast) or nameof(RefCases.BranchBoxCast) or
            nameof(RefCases.BranchBoxJoin) => (nameof(Parcel.Payload), 0x51),
        "CopyShelf" => (nameof(Entry.Name), 0x50),
        nameof(RefCases.ArrayReplace) or nameof(RefCases.ArraySelect) => (nameof(Entry.Owner), 0x51),
        nameof(RefCases.ReadAlias) => (nameof(Entry.Name), 0x50),
        nameof(RefCases.WriteAlias) => (nameof(Entry.Owner), 0x51),
        nameof(RefCases.ClearAlias) => (nameof(Entry.Items), 0x51),
        _ => ("", 0)
    };
    bool addressed = false, indirect = false, otherAddress = false;
    int collections = 0;
    bool checkReturn = method.Name is nameof(RefCases.ReturnCopies) or nameof(RefCases.ReturnOwner);
    bool checkTake = method.Name == "Take";
    bool checkTransfer = method.Name is nameof(RefCases.PassArrayElement) or nameof(RefCases.CaptureArrayElement);
    var transfer = new List<string>();
    bool writesArgument = false;
    bool rowAddress = false;
    var emitted = new HashSet<ushort>();
    var il = method.GetMethodBody().GetILAsByteArray();
    for (int pc = 0; pc < il.Length;)
    {
        int offset = pc;
        ushort op = il[pc++];
        if (op == 0xfe) op = (ushort)(0xfe00 | il[pc++]);
        operations.Add(op);
        emitted.Add(op);
        if (addressed && op == alias.Item2) indirect = true;
        if (op == 0x28)
        {
            var target = method.Module.ResolveMethod(BitConverter.ToInt32(il, pc));
            if (target is MethodInfo called && called.ReturnType == typeof(object).MakeByRefType())
                ++addressReturns;
            if (target == typeof(GC).GetMethod(nameof(GC.Collect), Type.EmptyTypes))
            {
                ++collections;
                if (checkReturn || checkTake) transfer.Add(target.Name);
            }
            if (checkReturn && target.DeclaringType == typeof(RefCases) && target.Name is "Fill" or "Take")
                transfer.Add(target.Name);
            if (checkTransfer && target.DeclaringType == typeof(RefCases))
                transfer.Add(target.Name);
        }
        if (checkTake && op is 0x71 or 0xfe15 &&
            method.Module.ResolveType(BitConverter.ToInt32(il, pc)) == typeof(Cabinet))
            transfer.Add(codes[op].Name);
        if (checkTransfer && op is 0xa3 or 0xa4 or 0x8f &&
            method.Module.ResolveType(BitConverter.ToInt32(il, pc)) == typeof(Cabinet))
            transfer.Add(codes[op].Name);
        if (op == 0x81 && method.Name is "UpdateCabinet" or "Overwrite")
        {
            var stored = method.Module.ResolveType(BitConverter.ToInt32(il, pc));
            writesArgument |= stored == (method.Name == "UpdateCabinet" ? typeof(Entry) : typeof(Cabinet));
        }
        bool trap = method.Name is "Unpack" or "ReadBox" or nameof(RefCases.ReturnedCast) or nameof(RefCases.NestedBoxCast) or
                    nameof(RefCases.BranchBoxCast) && op == 0xa5;
        if (op is 0x7b or 0x7c or 0x7d)
        {
            var field = method.Module.ResolveField(BitConverter.ToInt32(il, pc));
            if (op == 0x7c)
            {
                if (checkTransfer) transfer.Add(field.Name);
                if (method.Name == nameof(RefCases.ArraySelect) && field.DeclaringType == typeof(Other) &&
                    field.Name == nameof(Other.Owner)) otherAddress = true;
                else if ((relay || returned) && field.DeclaringType == typeof(Parcel) && field.Name == nameof(Parcel.Payload))
                    addressed = true;
                else if ((relay || returned) && field.DeclaringType == typeof(Parcel) && field.Name == nameof(Parcel.Backup))
                    otherAddress = true;
                else if (branch && field.DeclaringType == typeof(Parcel) &&
                         field.Name == nameof(Parcel.Backup)) otherAddress = true;
                else if (field.DeclaringType == (branch || method.Name == nameof(RefCases.NestedBoxCast)
                    ? typeof(Parcel) : typeof(Entry)) && field.Name == alias.Item1)
                    addressed = true;
                else if (field.DeclaringType == typeof(Cabinet) && field.Name == nameof(Cabinet.Row))
                    rowAddress = true;
                else if (field.FieldType != typeof(Entry)) throw new InvalidDataException(field.Name);
            }
            else if (field.DeclaringType == typeof(Entry) || field.DeclaringType == typeof(Shelf))
                (op == 0x7b ? loads : stores).Add(field.FieldType);
            trap = method.Name is nameof(RefCases.ReadOwner) or nameof(RefCases.ReturnOwner) &&
                   op == 0x7b && field.DeclaringType == typeof(Cell);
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
            OperandType.InlineString or OperandType.InlineMethod or OperandType.InlineType or OperandType.ShortInlineR => 4,
            OperandType.InlineR or OperandType.InlineI8 => 8,
            _ => throw new InvalidDataException(codes[op].Name)
        };
        if (pc > il.Length) throw new InvalidDataException(method.Name);
    }
    if (alias.Item2 != 0 && !indirect) throw new InvalidDataException(method.Name);
    if (method.Name is "BorrowBox" or "PickBox" or "ThroughCopy" or "FieldBox" or "NewOwner" &&
        ((MethodInfo)method).ReturnType != typeof(object).MakeByRefType())
        throw new InvalidDataException($"missing ref object return in {method.Name}");
    if (returned && addressReturns == 0)
        throw new InvalidDataException($"missing call with object& result in {method.Name}");
    if (method.Name == "FieldBox" && (!addressed || !otherAddress))
        throw new InvalidDataException("missing field address choice");
    if (method.Name == "NewOwner" && (!addressed || !emitted.Contains(0x8f) || !emitted.Contains(0x8d)))
        throw new InvalidDataException("missing address from freshly created array");
    if (method.Name is nameof(RefCases.ReturnedAlias) or "HoldReturned" &&
        (!emitted.Contains(0x50) || !emitted.Contains(0x51) || collections != 1))
        throw new InvalidDataException($"missing indirect load, store or collection in {method.Name}");
    if (method.Name == nameof(RefCases.ReturnedCast) && (!emitted.Contains(0x50) || site < 0))
        throw new InvalidDataException("missing returned field read or unbox");
    if (relay && (!addressed || (method.Name != nameof(RefCases.RelayBoxCast) && !otherAddress)))
        throw new InvalidDataException($"missing object field address in {method.Name}");
    if (method.Name is "SetAndObserve" or "StoreBox" or "ObserveBox")
    {
        var parameters = method.GetParameters().Where(p => p.ParameterType == typeof(object).MakeByRefType());
        var directions = parameters.Select(p => p.IsIn ? "I" : p.IsOut ? "O" : "?");
        string expected = method.Name switch { "StoreBox" => "O", "ObserveBox" => "I", _ => "OI" };
        if (string.Concat(directions) != expected)
            throw new InvalidDataException($"wrong object parameter directions in {method.Name}");
    }
    if (method.Name is "ForwardBox" or "ExchangeBox" or "PassBox" or "ReadBox")
    {
        int count = method.GetParameters().Count(p => p.ParameterType == typeof(object).MakeByRefType());
        if (count != (method.Name == "ForwardBox" ? 2 : 1))
            throw new InvalidDataException($"missing object reference parameter in {method.Name}");
        if (method.Name == "ExchangeBox" && (collections != 2 || !emitted.Contains(0x50) || !emitted.Contains(0x51)))
            throw new InvalidDataException("missing indirect read or write through forwarded argument");
        if (method.Name == "ReadBox" && (collections != 1 || !emitted.Contains(0x50) || site < 0))
            throw new InvalidDataException("missing indirect read before unboxing");
    }
    if (branch && (!method.GetMethodBody().LocalVariables.Any(v => v.LocalType == typeof(object).MakeByRefType()) ||
        !emitted.Contains(0x50) || !emitted.Any(op => codes[op].FlowControl == FlowControl.Cond_Branch) ||
        (method.Name == nameof(RefCases.BranchBoxJoin) ? !otherAddress || collections != 2 : collections != 1)))
        throw new InvalidDataException($"missing branch, ref object local or collection in {method.Name}");
    if (method.Name == nameof(RefCases.NestedBoxCast) && (collections != 1 || !emitted.Contains(0x50)))
        throw new InvalidDataException("missing boxed field load after collection");
    if (method.Name is "Sample" or nameof(RefCases.NestedBoxLifetime) && collections != 1)
        throw new InvalidDataException($"missing collection in {method.Name}");
    if (method.Name == nameof(RefCases.ArraySelect) && (!otherAddress || !emitted.Contains(0x8f)))
        throw new InvalidDataException("missing conditional reference");
    if (method.Name == "CopyShelf" && (!emitted.Contains(0x10) || !emitted.Contains(0x0f)))
        throw new InvalidDataException("missing argument address or reassignment");
    if (method.Name == nameof(RefCases.ArrayCopy) && !emitted.Contains(0xa3))
        throw new InvalidDataException("missing by-value array load");
    if (method.Name == nameof(RefCases.ArrayReplace) && !emitted.Contains(0xa4))
        throw new InvalidDataException("missing whole array element store");
    if (method.Name is nameof(RefCases.DeepArrayCopy) or nameof(RefCases.DeepBoxCopy))
    {
        if (!rowAddress || collections != 2)
            throw new InvalidDataException($"missing nested field address or GC calls in {method.Name}");
        if (method.Name == nameof(RefCases.DeepArrayCopy) && (!emitted.Contains(0xa3) || !emitted.Contains(0xa4)))
            throw new InvalidDataException("missing whole cabinet array copy");
        if (method.Name == nameof(RefCases.DeepBoxCopy) && (!emitted.Contains(0x8c) || !emitted.Contains(0xa5)))
            throw new InvalidDataException("missing cabinet box or unbox");
    }
    if (method.Name == nameof(RefCases.PassArrayElement) && (!rowAddress || collections != 1 ||
        !transfer.Take(8).SequenceEqual(["Fill", "stelem", "ldelem", "ldelema",
            nameof(Cabinet.Row), nameof(Shelf.Second), "UpdateCabinet", "stelem"])))
        throw new InvalidDataException("missing by-value and by-reference update");
    if (method.Name == nameof(RefCases.CaptureArrayElement) &&
        !transfer.Take(7).SequenceEqual(["Fill", "stelem", "ldelem", "ldelema", "Overwrite", "Merge", "stelem"]))
        throw new InvalidDataException("missing capture before overwrite");
    if (method.Name is "UpdateCabinet" or "Overwrite" && (collections != 1 || !writesArgument))
        throw new InvalidDataException($"missing GC or write through argument in {method.Name}");
    if (checkTake && !transfer.SequenceEqual(["ldobj", "initobj", "Collect"]))
        throw new InvalidDataException("missing cabinet snapshot before clearing the source and collecting");
    if (checkReturn && (!rowAddress || !transfer.Take(2).SequenceEqual(["Fill", "Take"]) ||
        collections != (method.Name == nameof(RefCases.ReturnCopies) ? 2 : 1)))
        throw new InvalidDataException($"missing cabinet return or GC in {method.Name}");
    return site;
}

int[] inputs = [1, -1, 0, 2, -7, 7, 31, 255, 65536, int.MinValue, int.MaxValue, -1234567];
using var output = new StreamWriter(args[0]);
int rows = 0, failures = 0, methods = 0;
var entries = typeof(RefCases).GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static);
var offsets = entries.ToDictionary(m => m.Name, Inspect);
foreach (var method in entries.Where(m => m.IsPublic))
{
    var run = method.CreateDelegate<Func<int, int, int>>();
    string origin = method.Name switch
    {
        nameof(RefCases.WrongBox) => "Unpack",
        nameof(RefCases.RelayBoxCast) => "ReadBox",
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
        catch (Exception e) when (e is NullReferenceException or InvalidCastException)
        {
            if (site < 0) throw;
            reason = e.GetType().FullName;
            offset = site;
            ++failures;
        }
        if (method.Name is nameof(RefCases.NestedBoxLifetime) or nameof(RefCases.ReturnedOwner) && result < 0)
            throw new InvalidDataException($"weak lifetime control failed at ({x},{y}): {result}");
        output.WriteLine($"{x} {y} {result} {offset} {reason}");
        ++rows;
    }
}
foreach (Type type in new[] { typeof(int), typeof(string), typeof(int[]), typeof(Cell), typeof(Entry) })
    if (!loads.Contains(type) || !stores.Contains(type))
        throw new InvalidDataException($"missing field access for {type}");
foreach (ushort op in new ushort[] { 0x71, 0x73, 0x7b, 0x7c, 0x7d, 0x81, 0x8c, 0x8d, 0xa5, 0xfe15 })
    if (!operations.Contains(op)) throw new InvalidDataException($"missing opcode {op:x}");
var bytes = File.ReadAllBytes(typeof(RefCases).Assembly.Location);
Console.WriteLine($".NET {Environment.Version} methods={methods} rows={rows} faults={failures}");
Console.WriteLine($"RefStruct.dll SHA256 {Convert.ToHexString(SHA256.HashData(bytes))}");
