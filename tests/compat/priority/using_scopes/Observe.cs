using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Only the SDK reference calls this entry. The native hosts consume its
// i32(i32) rows and execute the same assembly through their public ABI.
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using (var cases = new StreamWriter("cases.tsv"))
{
    void Write(string owner, string name, Func<int, int> call)
    {
        cases.WriteLine($"{owner}\t{name}\t{string.Join("\t", Array.ConvertAll(inputs, call.Invoke))}");
    }

    Write(nameof(UsingScopeCases), nameof(UsingScopeCases.Values), UsingScopeCases.Values);
    Write(nameof(UsingScopeCases), nameof(UsingScopeCases.Mixed), UsingScopeCases.Mixed);
    Write(nameof(UsingScopeCases), nameof(UsingScopeCases.Unwind), UsingScopeCases.Unwind);
    Write(nameof(UsingScopeCases), nameof(UsingScopeCases.CopyAndAddress), UsingScopeCases.CopyAndAddress);
    Write(nameof(UsingScopeCases), nameof(UsingScopeCases.ClosedValue), UsingScopeCases.ClosedValue);
    Write(nameof(UsingScopeCases), nameof(UsingScopeCases.LoopExit), UsingScopeCases.LoopExit);
    Write(nameof(VirtualScopeCases), nameof(VirtualScopeCases.Virtual), VirtualScopeCases.Virtual);
    Write(nameof(ObserverCases), nameof(ObserverCases.Subscribe), ObserverCases.Subscribe);
}

using var fs = File.OpenRead("Priority.dll");
using var pe = new PEReader(fs);
var md = pe.GetMetadataReader();
int Offset(TableIndex table, int row, int size)
{
    if (md.GetTableRowSize(table) != size) throw new InvalidDataException();
    return pe.PEHeaders.MetadataStartOffset + md.GetTableMetadataOffset(table) + (row - 1) * size;
}

foreach (var handle in md.TypeReferences)
{
    var type = md.GetTypeReference(handle);
    string name = md.GetString(type.Name);
    if (name == "IDisposable" || name == "Object")
        Console.WriteLine($"REF {name} {MetadataTokens.GetRowNumber(handle)}");
}
foreach (var handle in md.TypeDefinitions)
{
    var type = md.GetTypeDefinition(handle);
    string name = md.GetString(type.Name);
    if (name != "Ticket" && name != "Failing" && name != "ExplicitTicket" && name != "Rebound"
        && name != "UsingScopeCases" && name != "VirtualScopeCases" && name != "BaseLease") continue;
    Console.WriteLine($"TYPE {name} {MetadataTokens.GetRowNumber(handle)}");
    foreach (var row in type.GetInterfaceImplementations())
    {
        var face = md.GetInterfaceImplementation(row);
        int at = Offset(TableIndex.InterfaceImpl, MetadataTokens.GetRowNumber(row), 4);
        Console.WriteLine($"FACE {name} {at} {MetadataTokens.GetRowNumber(face.Interface)}");
    }
    foreach (var row in type.GetMethodImplementations())
    {
        var impl = md.GetMethodImplementation(row);
        int at = Offset(TableIndex.MethodImpl, MetadataTokens.GetRowNumber(row), 6);
        Console.WriteLine($"MAP {name} {at} {MetadataTokens.GetRowNumber(impl.MethodBody)}");
    }
    foreach (var row in type.GetMethods())
    {
        var method = md.GetMethodDefinition(row);
        string label = md.GetString(method.Name);
        if (label != "Dispose" && label != "Work" && label != "Enter" && label != "Inside" &&
            !label.EndsWith(".Dispose")) continue;
        var il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes();
        Console.WriteLine($"BODY {name}.{label} {MetadataTokens.GetRowNumber(row)} {Convert.ToHexString(il)}");
    }
}
