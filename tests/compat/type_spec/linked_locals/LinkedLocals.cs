using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;

public static class NarrowCalls
{
    public static int Run(int x)
    {
        unchecked
        {
            int a = Narrow<sbyte>.Owner<ushort>((sbyte)x, (sbyte)~x, (ushort)x, x);
            int b = Narrow<byte>.Owner<short>((byte)x, (byte)~x, (short)x, x >> 1);
            int c = Narrow<char>.Method<short>((short)x, (short)~x, (char)x, x >> 2);
            int d = Narrow<byte>.Method<ushort>((ushort)x, (ushort)~x, (byte)x, x >> 3);
            return ((a * 257 + b) * 65537 + c) * 31 + d;
        }
    }
}

public static class Projection<T, U>
{
    private static void Keep<E>(ref E value) { }

    public static U Select<V, W>(V v, T t, W w, U u)
    {
        // Taking each address keeps the local in optimized IL. Only the
        // signature is inspected. This test does not execute byref calls.
        W a = w;
        U b = u;
        T c = t;
        V d = v;
        Keep(ref a);
        Keep(ref b);
        Keep(ref c);
        Keep(ref d);
        return b;
    }

    public static void Empty<V, W>() { }

    public static void WithReference<V, W>()
    {
        string local = "test";
        Keep(ref local);
    }
}

internal static class Oracle
{
    private static int Tag(Type type)
    {
        if (type == typeof(nint)) return 0x18;
        if (type == typeof(nuint)) return 0x19;
        return Type.GetTypeCode(type) switch
        {
            TypeCode.Boolean => 2,
            TypeCode.Char => 3,
            TypeCode.SByte => 4,
            TypeCode.Byte => 5,
            TypeCode.Int16 => 6,
            TypeCode.UInt16 => 7,
            TypeCode.Int32 => 8,
            TypeCode.UInt32 => 9,
            TypeCode.Int64 => 10,
            TypeCode.UInt64 => 11,
            TypeCode.Single => 12,
            TypeCode.Double => 13,
            _ => throw new InvalidOperationException(type.ToString())
        };
    }

    private static void Capture<T, U, V, W>()
    {
        Type owner = typeof(Projection<T, U>);
        MethodInfo closed = owner.GetMethod("Select").MakeGenericMethod(typeof(V), typeof(W));
        var row = new List<int>
        {
            closed.MetadataToken,
            owner.GetMethod("Empty").MetadataToken,
            owner.GetMethod("WithReference").MetadataToken
        };
        foreach (Type type in owner.GetGenericArguments()) row.Add(Tag(type));
        foreach (Type type in closed.GetGenericArguments()) row.Add(Tag(type));
        row.Add(Tag(closed.ReturnType));
        foreach (ParameterInfo parameter in closed.GetParameters()) row.Add(Tag(parameter.ParameterType));
        var locals = closed.GetMethodBody().LocalVariables;
        if (locals.Count < 4) throw new InvalidOperationException("missing local variables");
        row.Add(locals.Count);
        foreach (LocalVariableInfo local in locals) row.Add(Tag(local.LocalType));
        Console.WriteLine(string.Join(" ", row));
    }

    private static void CheckLocal<T, U>(string name, Type expected)
    {
        var closed = typeof(Narrow<T>).GetMethod(name).MakeGenericMethod(typeof(U));
        var locals = closed.GetMethodBody().LocalVariables;
        if (!locals.Any(slot => slot.LocalType == expected))
            throw new InvalidOperationException($"Missing {expected} local in {closed}");
    }

    public static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException($"Unexpected runtime {Environment.Version}");
        Capture<bool, sbyte, char, byte>();
        Capture<short, ushort, int, uint>();
        Capture<long, ulong, float, double>();
        Capture<nint, nuint, int, long>();
        CheckLocal<sbyte, ushort>("Owner", typeof(sbyte));
        CheckLocal<byte, short>("Owner", typeof(byte));
        CheckLocal<char, short>("Method", typeof(short));
        CheckLocal<byte, ushort>("Method", typeof(ushort));
        int[] inputs =
        {
            int.MinValue, int.MaxValue, 0, 1, -1, 127, 128, 255, 256,
            32767, 32768, 65535, 65536, -32769, 0x12345678, -0x23456789
        };
        foreach (int input in inputs)
            Console.WriteLine(FormattableString.Invariant($"CALL {input} {NarrowCalls.Run(input)}"));
    }
}
