using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

using var input = File.OpenRead(args[0]);
using var pe = new PEReader(input);
var metadata = pe.GetMetadataReader();
Console.WriteLine("internal static class Tokens {");
foreach (var handle in metadata.TypeDefinitions)
{
    var info = metadata.GetTypeDefinition(handle);
    var name = metadata.GetString(info.Name);
    if (info.BaseType.Kind == HandleKind.TypeSpecification)
        Console.WriteLine($"public const int {name}Base = 0x{MetadataTokens.GetToken(info.BaseType):X8};");
    int i = 0;
    foreach (var impl in info.GetInterfaceImplementations())
    {
        var face = metadata.GetInterfaceImplementation(impl).Interface;
        if (face.Kind != HandleKind.TypeSpecification) throw new BadImageFormatException();
        Console.WriteLine($"public const int {name}{i++} = 0x{MetadataTokens.GetToken(face):X8};");
    }
}
Console.WriteLine("}");
