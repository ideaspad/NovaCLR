using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

using var input = File.OpenRead(args[0]);
using var pe = new PEReader(input);
var metadata = pe.GetMetadataReader();
Console.WriteLine("internal static class " + args[1] + " {");
foreach (var handle in metadata.TypeReferences)
{
    var row = metadata.GetTypeReference(handle);
    string name = metadata.GetString(row.Name);
    if (name == "Parcel" || name == "Receipt")
        Console.WriteLine($"public const int {name} = 0x{MetadataTokens.GetToken(handle):X8};");
}
Console.WriteLine("}");
