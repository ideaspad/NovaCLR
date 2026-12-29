using System;
using System.Buffers.Binary;
using System.Reflection;
using System.Runtime.CompilerServices;

static class Program
{
    private delegate ReadOnlySpan<int> Factory();

    private static ReadOnlySpan<int> One() => [42];
    private static ReadOnlySpan<int> Pair() => [1, -2];
    private static ReadOnlySpan<int> Three() => [int.MinValue, -1, int.MaxValue];
    private static ReadOnlySpan<int> Five() => [0, -12345678, 31, 0x12345678, 0];
    private static ReadOnlySpan<int> Eight() => [5, 8, 13, 21, 34, 55, 89, 144];

    private static void Compare(Factory factory)
    {
        MethodInfo source = factory.Method;
        byte[] bytes = source.GetMethodBody()!.GetILAsByteArray()!;
        if (bytes.Length != 11 || bytes[0] != 0xd0 || bytes[5] != 0x28 || bytes[10] != 0x2a)
            throw new Exception($"{source.Name} unexpected IL {Convert.ToHexString(bytes)}");
        int token = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(1));
        int method = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(6));
        MethodInfo target = typeof(RuntimeHelpers).GetMethod(nameof(RuntimeHelpers.CreateSpan))!
            .MakeGenericMethod(typeof(int));
        if (source.Module.ResolveMethod(method) != target)
            throw new Exception("Expected RuntimeHelpers.CreateSpan<int>");
        FieldInfo field = source.Module.ResolveField(token)!;
        ReadOnlySpan<int> values = factory();
        if (!values.SequenceEqual(RuntimeHelpers.CreateSpan<int>(field.FieldHandle)))
            throw new Exception("Field token and managed result disagree");
        Console.WriteLine($"{token} {values.Length} {string.Join(' ', values.ToArray())}");
        Console.Error.WriteLine($"{source.Name} {field.FieldType} {field.Attributes} " +
            $"size={field.FieldType.StructLayoutAttribute?.Size} pack={field.FieldType.StructLayoutAttribute?.Pack}");
    }

    public static void Main()
    {
        Console.Error.WriteLine($"Microsoft .NET {Environment.Version} ({IntPtr.Size * 8}-bit)");
        Compare(One);
        Compare(Pair);
        Compare(Three);
        Compare(Five);
        Compare(Eight);
    }
}
