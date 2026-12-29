using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// Read offsets and identities only from the original C# assembly.
internal static class Sites
{
    public static void Read()
    {
        // Check representative winners independently of their numeric results.
        static void Target(string entry, Type receiver, string name = "Read", Type contract = null)
        {
            var map = receiver.GetInterfaceMap(contract ?? typeof(IRoot<int>));
            var index = Array.FindIndex(map.InterfaceMethods, method => method.Name == name);
            var selected = map.TargetMethods[index];
            if (selected.Module != typeof(Plain).Module)
                throw new InvalidOperationException("unexpected default assembly");
            var caller = typeof(App).GetMethod(entry);
            Console.WriteLine($"TARGET {entry} {caller.MetadataToken:X8} {selected.MetadataToken:X8}");
        }

        Target("PlainValue", typeof(Plain));
        Target("LeftValue", typeof(Left));
        Target("Unique", typeof(Joined));
        Target("Reverse", typeof(Reversed));
        Target("Both", typeof(Dual));
        Target("Both", typeof(Dual), "Read", typeof(IRoot<uint>));
        Target("ClassFirst", typeof(Winner));
        Target("ClassExplicit", typeof(Explicit));
        Target("ClassOverride", typeof(Override));
        Target("ClassHidden", typeof(Hidden));
        Target("GenericBranch", typeof(Joined), "Rank");
        Target("LocalDiamond", typeof(LocalJoin));
        Target("Reorder", typeof(Pair), "Echo");
        Target("InheritedExplicit", typeof(Later));
        Target("Remap", typeof(Remapped));
        Target("Repeat", typeof(Repeated));
        Target("GenericBoth", typeof(Dual), "Rank");
        Target("GenericBoth", typeof(Dual), "Rank", typeof(IRoot<uint>));
        Target("GenericResult", typeof(Unsigned), "Keep", typeof(IRoot<uint>));
        Target("RestoreDelegate", typeof(Joined));
        Target("RestoreDelegate", typeof(Left), "Rank");

        foreach (var name in new[] { "PlainValue", "UnsignedValue" })
        {
            var code = typeof(App).GetMethod(name).GetMethodBody().GetILAsByteArray();
            Console.WriteLine($"BODY {name} {Convert.ToHexString(code)}");
        }
        using var stream = File.OpenRead(typeof(Plain).Assembly.Location);
        using var pe = new PEReader(stream);
        var reader = pe.GetMetadataReader();
        if (reader.GetTableRowSize(TableIndex.MethodImpl) != 6)
            throw new InvalidOperationException("unexpected MethodImpl layout");
        foreach (var handle in reader.TypeDefinitions)
        {
            var type = reader.GetTypeDefinition(handle);
            string name = reader.GetString(type.Name);
            foreach (var row in type.GetMethodImplementations())
            {
                var impl = reader.GetMethodImplementation(row);
                var member = reader.GetMemberReference((MemberReferenceHandle)impl.MethodDeclaration);
                int pos = pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(TableIndex.MethodImpl)
                        + (MetadataTokens.GetRowNumber(row) - 1) * 6;
                Console.WriteLine($"MAP {name} {reader.GetString(member.Name)} {pos} " +
                    $"{MetadataTokens.GetToken(impl.MethodBody):X8} {MetadataTokens.GetToken(impl.MethodDeclaration):X8} " +
                    $"{MetadataTokens.GetToken(member.Parent):X8}");
            }
        }
    }
}
