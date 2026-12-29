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
        static void Target(string label, Type receiver, string name = "Read", Type contract = null)
        {
            var map = receiver.GetInterfaceMap(contract ?? typeof(IRoot<int>));
            var index = Array.FindIndex(map.InterfaceMethods, method => method.Name == name);
            var selected = map.TargetMethods[index];
            string image = selected.Module.Name;
            var caller = typeof(App).GetMethod(label);
            Console.WriteLine($"TARGET {label} {caller.MetadataToken:X8} {image} {selected.MetadataToken:X8}");
        }

        Target("Root", typeof(Plain));
        Target("LocalValue", typeof(Local));
        Target("Branch", typeof(Left));
        Target("Forward", typeof(Left), "Forward", typeof(ILeft<int>));
        Target("Inherit", typeof(Leaf));
        Target("Unique", typeof(Joined));
        Target("Restore", typeof(Restored));
        Target("AppBranch", typeof(CallerBranch));
        Target("AppJoin", typeof(CallerJoin));
        Target("Reorder", typeof(Pair), "Echo");
        Target("Fill", typeof(Filled), "Adjust", typeof(IAbstract<int>));
        Target("ClassFirst", typeof(Winner));
        Target("Explicit", typeof(Remap));
        Target("Both", typeof(Dual));
        Target("Both", typeof(Dual), "Read", typeof(IRoot<uint>));
        Target("Separate", typeof(Split));
        Target("Separate", typeof(Split), "Read", typeof(IAnother<int>));
        Target("Generic", typeof(Dual), "Rank");
        Target("Generic", typeof(Dual), "Rank", typeof(IRoot<uint>));
        Target("Recall", typeof(Plain));
        Target("Recall", typeof(Left));

        foreach (var name in new[] { "Root", "UnsignedValue" })
        {
            var code = typeof(App).GetMethod(name).GetMethodBody().GetILAsByteArray();
            Console.WriteLine($"BODY {name} {Convert.ToHexString(code)}");
        }
        using var stream = File.OpenRead(typeof(Left).Assembly.Location);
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
