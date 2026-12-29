extern alias Twin;

using System;
using System.Buffers.Binary;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using Remote;
using Other = Twin::Remote.Kernel;

// This helper runs only in the reference process. It reads the original
// metadata and writes malformed copies without ever loading those copies.
static class Mutations
{
    private static MethodInfo Method(Type owner, string name, Type argument) =>
        owner.GetMethod(name, BindingFlags.DeclaredOnly | BindingFlags.Public |
            BindingFlags.Instance | BindingFlags.Static, null, [argument], null)
        ?? throw new MissingMethodException(name);

    private static MethodInfo Score<T>() => Method(typeof(T), "Score", typeof(int));

    public static void CheckSlots()
    {
        var declaration = Method(typeof(TaskBase), "Change", typeof(int));
        if (!declaration.IsAbstract ||
            Method(typeof(LocalTask), "Change", typeof(int)).GetBaseDefinition() != declaration ||
            Method(typeof(RemoteTask), "Change", typeof(int)).GetBaseDefinition() != declaration)
            throw new InvalidDataException("Unexpected abstract slot identity.");
        var root = Score<Kernel>();
        var twin = Score<Other>();
        var local = Score<LocalShadow>();
        if (root.MetadataToken != twin.MetadataToken || root.MetadataToken != local.MetadataToken ||
            root.Module == twin.Module || local.Module == root.Module ||
            root.DeclaringType!.FullName != twin.DeclaringType!.FullName ||
            Score<Late>().GetBaseDefinition() != root || Score<Frozen>().GetBaseDefinition() != root ||
            Score<LocalSplit>().GetBaseDefinition() != local ||
            Score<Split>().GetBaseDefinition() != Score<Shadow>() ||
            Score<Mirror>().GetBaseDefinition() != twin ||
            Method(typeof(Split), "Score", typeof(long)).GetBaseDefinition() !=
                Method(typeof(Kernel), "Score", typeof(long)))
            throw new InvalidDataException("Unexpected virtual slot identity.");
    }

    private static void Save(string root, string kind, Assembly image, byte[] bytes)
    {
        string directory = Path.Combine(root, kind);
        Directory.CreateDirectory(directory);
        File.WriteAllBytes(Path.Combine(directory, Path.GetFileName(image.Location)), bytes);
        Console.WriteLine(kind);
    }

    private static void EditMethod(string root, string kind, MethodInfo method,
                                   int field, Func<ushort, ushort> edit)
    {
        var image = method.Module.Assembly;
        byte[] bytes = File.ReadAllBytes(image.Location);
        using var pe = new PEReader(new MemoryStream(bytes));
        var metadata = pe.GetMetadataReader();
        int start = pe.PEHeaders.MetadataStartOffset + metadata.GetTableMetadataOffset(TableIndex.MethodDef);
        int size = metadata.GetTableRowSize(TableIndex.MethodDef);
        if (size != 14 || field is not (6 or 8 or 10))
            throw new InvalidDataException("Unexpected small MethodDef table layout.");
        int rid = method.MetadataToken & 0xffffff;
        var value = bytes.AsSpan(start + (rid - 1) * size + field, 2);
        ushort old = BinaryPrimitives.ReadUInt16LittleEndian(value);
        ushort changed = edit(old);
        if (old == changed) throw new InvalidDataException(kind);
        BinaryPrimitives.WriteUInt16LittleEndian(value, changed);
        Save(root, kind, image, bytes);
    }

    private static ushort Signature(MethodInfo method)
    {
        using var pe = new PEReader(File.OpenRead(method.Module.Assembly.Location));
        var definition = pe.GetMetadataReader().GetMethodDefinition(
            MetadataTokens.MethodDefinitionHandle(method.MetadataToken & 0xffffff));
        return checked((ushort)MetadataTokens.GetHeapOffset(definition.Signature));
    }

    private static ushort Name(MethodInfo method)
    {
        using var pe = new PEReader(File.OpenRead(method.Module.Assembly.Location));
        var definition = pe.GetMetadataReader().GetMethodDefinition(
            MetadataTokens.MethodDefinitionHandle(method.MetadataToken & 0xffffff));
        return checked((ushort)MetadataTokens.GetHeapOffset(definition.Name));
    }

    private static int Operand(MethodInfo method, byte[] il, MethodInfo called)
    {
        int found = -1;
        for (int i = 0; i + 4 < il.Length; ++i)
        {
            if (il[i] != 0x6f || il[i + 4] is not (6 or 10)) continue;
            int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i + 1));
            if (method.Module.ResolveMethod(token) != called) continue;
            if (found >= 0) throw new InvalidDataException(called.Name);
            found = i + 1;
        }
        return found >= 0 ? found : throw new MissingMethodException(called.Name);
    }

    private static void ChangeCall(string root, string kind, MethodInfo method,
                                   MethodInfo before, MethodInfo? after)
    {
        byte[] il = method.GetMethodBody()!.GetILAsByteArray()!;
        byte[] image = File.ReadAllBytes(method.Module.Assembly.Location);
        int start = image.AsSpan().IndexOf(il);
        if (start < 0 || image.AsSpan().LastIndexOf(il) != start)
            throw new InvalidDataException(method.Name);
        int source = Operand(method, il, before);
        if (after == null)
        {
            image[start + source - 1] = 0x28; // call the abstract declaration directly
        }
        else
        {
            int token = method.Module == after.Module ? after.MetadataToken :
                BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(Operand(method, il, after)));
            BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(start + source), token);
        }
        Save(root, kind, method.Module.Assembly, image);
    }

    public static void Write(string root)
    {
        CheckSlots();
        EditMethod(root, "final-parent", Score<Kernel>(), 6, flags => (ushort)(flags | 0x20));
        EditMethod(root, "final-import", Score<Hot>(), 6, flags => (ushort)(flags | 0x20));
        EditMethod(root, "visibility", Score<Late>(), 6, flags => (ushort)((flags & ~7) | 4));
        EditMethod(root, "no-slot", Score<Kernel>(), 6, flags => (ushort)(flags & ~0x100));
        EditMethod(root, "signature", Score<Kernel>(), 10,
            _ => Signature(Method(typeof(Kernel), "Unsigned", typeof(uint))));
        EditMethod(root, "ambiguous", Method(typeof(Hot), "Relay", typeof(int)), 8,
            _ => Name(Score<Hot>()));
        ChangeCall(root, "wrong-image", Method(typeof(SlotClient), "Alias", typeof(int)),
            Score<Kernel>(), Score<Other>());
        ChangeCall(root, "overload", Method(typeof(SlotClient), "Original", typeof(int)),
            Score<Kernel>(), Method(typeof(Kernel), "Score", typeof(long)));
        ChangeCall(root, "abstract-call", Method(typeof(SlotClient), "Abstract", typeof(int)),
            Method(typeof(TaskBase), "Change", typeof(int)), null);
        EditMethod(root, "missing-body", Method(typeof(LocalTask), "Change", typeof(int)), 6,
            flags => (ushort)(flags | 0x100));
        ChangeCall(root, "wrong-owner", Method(typeof(Kernel), "Probe", typeof(int)),
            Method(typeof(Kernel), "Relay", typeof(int)), Score<Hot>());
    }
}
