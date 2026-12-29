using System;
using System.Globalization;
using System.IO;
using System.Reflection;

public static class Entry
{
    private delegate ReadOnlySpan<byte> Table();

    public static int ArrayItem(int x)
    {
        ReadOnlySpan<byte> s = new byte[] { 255, 0, (byte)x, 129 };
        return s[x & 3];
    }

    public static int Slice(int x)
    {
        ReadOnlySpan<byte> s = new byte[] { 19, 223, 7, (byte)x, 91 };
        return s.Slice(1, 3)[x == -1 ? 2 : x & 1];
    }

    public static int Stack(int x)
    {
        ReadOnlySpan<byte> s = stackalloc byte[] { (byte)x, 245, (byte)(x >> 8), 128 };
        return s.Slice(1)[x == 0 ? 2 : x & 1];
    }

    public static int Bounds(int x)
    {
        ReadOnlySpan<byte> s = new byte[] { (byte)x, 128 };
        try { return s[x]; }
        catch (IndexOutOfRangeException) { return x ^ 507; }
    }

    public static int ReadOnly(int x)
    {
        ReadOnlySpan<byte> s = new byte[] { (byte)x, 192 };
        return s[x & 1] + 1;
    }

    public static int Length(int x)
    {
        ReadOnlySpan<byte> s = new byte[] { 0, 254, (byte)x, 15 };
        return s.Slice(x & 3).Length;
    }

    public static int Mutable(int x)
    {
        Span<byte> s = new byte[] { 15, (byte)x };
        s[x & 1] = 222;
        return s[x & 1];
    }

    private static void Dump(Type owner, string folder)
    {
        foreach (var getter in owner.GetMethods(BindingFlags.Static | BindingFlags.NonPublic))
        {
            if (!getter.IsSpecialName || getter.ReturnType != typeof(ReadOnlySpan<byte>) ||
                getter.GetParameters().Length != 0) continue;
            var il = getter.GetMethodBody().GetILAsByteArray();
            if (il.Length == 0 || il[0] != 0x7F) continue;
            var field = getter.Module.ResolveField(BitConverter.ToInt32(il, 1));
            var ctor = getter.Module.ResolveMethod(BitConverter.ToInt32(il, il.Length - 5));
            if (!field.IsStatic || !field.IsInitOnly || il[^1] != 0x2A || il[^6] != 0x73 ||
                ctor.DeclaringType != typeof(ReadOnlySpan<byte>) || !ctor.IsConstructor)
                throw new Exception(getter.Name);
            byte[] values = getter.CreateDelegate<Table>()().ToArray();
            File.WriteAllBytes(Path.Combine(folder, $"{getter.MetadataToken:X8}.bin"), values);
            Console.Error.WriteLine($"{getter.MetadataToken:X8}\t{owner.FullName}::{getter.Name}\t" +
                $"{field.MetadataToken:X8}\t{values.Length}\t{Convert.ToHexString(il)}");
        }
    }

    private static void Row(string name, Converter<int, int> f)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", System.Array.ConvertAll(inputs, f)));
        var method = typeof(Entry).GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        int sites = 0;
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            var target = method.Module.ResolveMethod(token);
            if (target.Name != "get_Item" && target.Name != "get_Length") continue;
            if (target.DeclaringType != (name == nameof(Mutable) ? typeof(Span<byte>) : typeof(ReadOnlySpan<byte>)))
                throw new Exception(name);
            Console.Error.WriteLine($"SITE\t{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                $"{target.MetadataToken:X8}\t{target.Name}");
            sites++;
        }
        if (sites != (name == nameof(Mutable) ? 2 : 1)) throw new Exception(name);
    }

    public static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        var type = typeof(ReadOnlySpan<byte>);
        var getter = type.GetProperty("Item").GetMethod;
        Console.Error.WriteLine(type.Assembly.Location);
        var length = type.GetProperty("Length").GetMethod;
        Console.Error.WriteLine($"{getter.MetadataToken:X8}\t{length.MetadataToken:X8}\t" +
            $"{(int)length.Attributes:X}\t{(int)length.MethodImplementationFlags:X}\t" +
            Convert.ToHexString(length.GetMethodBody().GetILAsByteArray()));
        Console.Error.WriteLine(Convert.ToHexString(typeof(Entry).GetMethod(nameof(ReadOnly)).GetMethodBody().GetILAsByteArray()));
        Dump(typeof(char), args[0]);
        Dump(typeof(CharUnicodeInfo), args[0]);
        Row(nameof(ArrayItem), ArrayItem);
        Row(nameof(Slice), Slice);
        Row(nameof(Stack), Stack);
        Row(nameof(Bounds), Bounds);
        Row(nameof(ReadOnly), ReadOnly);
        Row(nameof(Length), Length);
        Row(nameof(Mutable), Mutable);
    }
}
