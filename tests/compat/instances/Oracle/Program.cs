using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Reflection;

internal static class Program
{
    // A successful call follows each null failure, including at the end of the run.
    private static readonly int[] Inputs =
    {
        int.MinValue, int.MinValue + 1, -31, -1, 0, 1, 7, 42, int.MaxValue - 1, int.MaxValue, 0, -7
    };

    private static MethodInfo Entry(string name) => typeof(InstanceCases).GetMethod(name);

    private static void MemberAt(MethodBase owner, int offset, byte opcode, MemberInfo target)
    {
        var il = owner.GetMethodBody().GetILAsByteArray();
        if (il.Length < offset + 5 || il[offset] != opcode ||
            owner.Module.ResolveMember(BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(offset + 1))) != target)
            throw new InvalidDataException($"{owner} shape changed: {Convert.ToHexString(il)}");
    }

    // Produce rejection-only images for NovaCLR. Change just the ldflda
    // token, leaving method signatures and every branch target intact.
    private static void InvalidAddress(string file, int offset, FieldInfo field)
    {
        var method = Entry("NullAddress");
        var il = method.GetMethodBody().GetILAsByteArray();
        var image = File.ReadAllBytes(method.Module.FullyQualifiedName);
        int start = image.AsSpan().IndexOf(il);
        if (start < 0 || image.AsSpan().LastIndexOf(il) != start || il[offset] != 0x7c)
            throw new InvalidDataException("Expected a unique ldflda method body");
        BinaryPrimitives.WriteInt32LittleEndian(image.AsSpan(start + offset + 1), field.MetadataToken);
        File.WriteAllBytes(file, image);
    }

    private static void VerifyShape()
    {
        var cell = typeof(Cell);
        var envelope = typeof(Envelope);
        var intCtor = cell.GetConstructor(new[] { typeof(int) });
        var emptyCtor = cell.GetConstructor(Type.EmptyTypes);
        if (!cell.IsSealed || envelope.IsSealed || cell.GetMethod("Constant").IsVirtual)
            throw new InvalidDataException("Expected concrete local types and nonvirtual method");
        MemberAt(emptyCtor, 2, 0x28, intCtor);
        const BindingFlags hidden = BindingFlags.Instance | BindingFlags.NonPublic;
        var oneInt = new[] { typeof(int) };
        var leaf = typeof(NativeLeaf).GetConstructor(oneInt);
        var inner = typeof(NativeLeaf).GetConstructor(hidden, null, new[] { typeof(int), typeof(int) }, null);
        var layer = typeof(NativeLayer).GetConstructor(hidden, null, oneInt, null);
        var root = typeof(NativeBase).GetConstructor(hidden, null, oneInt, null);
        MemberAt(Entry("ConstructorOrder"), 1, 0x73, leaf);
        MemberAt(leaf, 3, 0x28, inner);
        MemberAt(inner, 2, 0x28, layer);
        MemberAt(layer, 2, 0x28, root);
        MemberAt(Entry("NullAddress"), 14, 0x7c, typeof(NativeBase).GetField("Value"));
        MemberAt(Entry("NullAddress"), 20, 0x7c, typeof(NativeCell).GetField("Value",
            BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly));
        MemberAt(Entry("NullAddress"), 25, 0x28, typeof(InstanceCases).GetMethod("Update",
            BindingFlags.NonPublic | BindingFlags.Static));
        InvalidAddress("readonly.dll", 14, typeof(NativeBase).GetField("Seed"));
        InvalidAddress("signed.dll", 20, typeof(NativeBase).GetField("Value"));
        MemberAt(Entry("Construct"), 1, 0x73, intCtor);
        MemberAt(Entry("Chained"), 0, 0x73, emptyCtor);
        MemberAt(Entry("DefaultLink"), 8, 0x7b, envelope.GetField("Link"));
        MemberAt(Entry("Alias"), 16, 0x7d, envelope.GetField("Link"));
        MemberAt(Entry("Alias"), 23, 0x6f, cell.GetMethod("Set"));
        MemberAt(Entry("Alias"), 34, 0x6f, cell.GetMethod("Read"));
        var write = Entry("Write");
        if (!write.IsStatic || write.ReturnType != typeof(void))
            throw new InvalidDataException("Expected static void method");
        MemberAt(Entry("StaticWrite"), 9, 0x28, write);
        MemberAt(Entry("NullLoad"), 12, 0x7b, cell.GetField("Value"));
        MemberAt(Entry("NullStore"), 14, 0x7d, cell.GetField("Value"));
        MemberAt(Entry("NullCall"), 12, 0x6f, cell.GetMethod("Constant"));
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        VerifyShape();
        using var output = new StreamWriter("rows.txt");
        int methods = 0, rows = 0, faults = 0;
        foreach (var method in typeof(InstanceCases).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.Name == "Write")
                continue;
            var call = method.CreateDelegate<Func<int, int>>();
            foreach (int x in Inputs)
            {
                int result = 0, offset = -1;
                try
                {
                    result = call(x);
                }
                catch (NullReferenceException) when (x == 0)
                {
                    offset = method.Name switch
                    {
                        "NullLoad" or "NullCall" => 12,
                        "NullStore" or "NullAddress" => 14,
                        _ => throw new InvalidDataException(method.Name)
                    };
                    ++faults;
                }
                output.WriteLine($"{method.Name} {x} {result} {offset}");
                ++rows;
            }
            ++methods;
        }
        if (methods != 13 || rows != 156 || faults != 8)
            throw new InvalidDataException("Expected 13 entries and two faults for each null receiver");
        Console.WriteLine(Environment.Version);
        Console.WriteLine($"methods={methods} rows={rows} nulls={faults}");
    }
}
