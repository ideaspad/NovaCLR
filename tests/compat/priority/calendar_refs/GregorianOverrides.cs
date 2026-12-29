using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

internal static class GregorianOverrides
{
    // The fixture is compiled in this test's working directory. Its receivers
    // are all GregorianCalendar instances. Keep each original callvirt, its
    // signature, arguments, handlers and locals. Only qualify the MemberRef by
    // the actual override, then check both versions with the reference VM.
    public static void Run()
    {
        const string file = "CalendarGapCases.dll";
        var original = File.ReadAllBytes(Path.Combine("virtual", file));
        var qualified = (byte[])original.Clone();
        using var pe = new PEReader(new MemoryStream(original, writable: false));
        var md = pe.GetMetadataReader();
        var module = md.GetModuleDefinition();
        if (md.GetString(module.Name) != file || !md.GetAssemblyDefinition().PublicKey.IsNil ||
            md.GetTableRowSize(TableIndex.MemberRef) != 6)
            throw new InvalidDataException("Unexpected generated calendar fixture layout.");

        var parent = Find(typeof(Calendar));
        var child = Find(typeof(GregorianCalendar));
        if (md.GetTypeReference(child).ResolutionScope != md.GetTypeReference(parent).ResolutionScope)
            throw new InvalidDataException("Calendar reference scopes differ.");
        var members = new List<int>();
        int metadata = pe.PEHeaders.MetadataStartOffset;
        int table = metadata + md.GetTableMetadataOffset(TableIndex.MemberRef);
        foreach (var handle in md.MemberReferences)
        {
            if (md.GetMemberReference(handle).Parent != parent) continue;
            int offset = checked(table + 6 * (MetadataTokens.GetRowNumber(handle) - 1));
            var member = qualified.AsSpan(offset, 2);
            if (BinaryPrimitives.ReadUInt16LittleEndian(member) != CodedIndex.MemberRefParent(parent))
                throw new InvalidDataException("Unexpected calendar qualifier.");
            BinaryPrimitives.WriteUInt16LittleEndian(member, checked((ushort)CodedIndex.MemberRefParent(child)));
            members.Add(MetadataTokens.GetToken(handle));
        }
        int guid = metadata + md.GetHeapMetadataOffset(HeapIndex.Guid) + 16 * (MetadataTokens.GetHeapOffset(module.Mvid) - 1);
        if (members.Count != 23 || new Guid(qualified.AsSpan(guid, 16)) != md.GetGuid(module.Mvid))
            throw new InvalidDataException("Unexpected Gregorian override set or module identity.");
        SHA256.HashData(qualified).AsSpan(0, 16).CopyTo(qualified.AsSpan(guid, 16));
        File.WriteAllBytes(file, qualified);
        var before = Assembly.Load(original).ManifestModule;
        var after = Assembly.Load(qualified).ManifestModule;
        if (after.ModuleVersionId == before.ModuleVersionId)
            throw new InvalidDataException("Expected different module identities.");
        using var targets = new StreamWriter("gregorian-targets.tsv");
        foreach (int token in members)
        {
            var slot = (MethodInfo)before.ResolveMethod(token)!;
            var method = (MethodInfo)after.ResolveMethod(token)!;
            if (slot.DeclaringType != typeof(Calendar) || method.DeclaringType != typeof(GregorianCalendar) ||
                !method.IsPublic || !method.IsVirtual || !method.GetBaseDefinition().HasSameMetadataDefinitionAs(slot))
                throw new InvalidDataException("Unexpected virtual method " + method.Name);
            targets.WriteLine($"{token:X8}\t{method.MetadataToken:X8}\t{method.DeclaringType.FullName}::{method.Name}");
        }
        var expected = Evaluate(before);
        if (expected.Length != 5 || !expected.SequenceEqual(Evaluate(after)))
            throw new InvalidDataException("Gregorian reference behavior changed.");
        File.WriteAllLines("gregorian.tsv", expected);

        TypeReferenceHandle Find(Type type) => md.TypeReferences.Single(handle =>
        {
            var item = md.GetTypeReference(handle);
            return md.GetString(item.Name) == type.Name && md.GetString(item.Namespace) == type.Namespace;
        });
    }

    private static string[] Evaluate(Module module)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        var type = module.GetType("CalendarGapCases", throwOnError: true, ignoreCase: false)!;
        return type.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)
            .Select(method => $"{type.Name}\t{method.Name}\t" +
                string.Join('\t', inputs.Select(method.CreateDelegate<Func<int, int>>())))
            .ToArray();
    }
}
