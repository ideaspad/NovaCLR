namespace Nova.Tests;

using System;

public static class FieldSpanCases
{
    public static int Length(int add)
    {
        ReadOnlySpan<int> values = [11, -29, 37];
        GC.Collect();
        return values.Length + add;
    }

    public static int Two(int add)
    {
        ReadOnlySpan<int> first = [11, -29, 37];
        ReadOnlySpan<int> second = [7, 9];
        GC.Collect();
        return first.Length * 10 + second.Length + add;
    }

    private static int First(ReadOnlySpan<int> values) => values[0];
    private static int End(ReadOnlySpan<int> values) => values[2];

    public static int Read(int add)
    {
        return First([11, -29, 37]) + add;
    }

    public static int ReadLast(int add)
    {
        return End([11, -29, 37]) + add;
    }

    public static int Escape(int add)
    {
        var invalid = System.Runtime.CompilerServices.RuntimeHelpers.CreateSpan<int>(default);
        return invalid.Length + add;
    }

    public static int Conflict(int arg)
    {
        int a = End([11, -29, 37]);
        int b = End([12, 15]);
        return a + b + arg;
    }

    private static int Consume(in int value) => value;
    private static ref readonly int CopyReference(in int value) => ref value;

    public static int EscapeReference(int add)
    {
        ReadOnlySpan<int> values = [11, -29, 37];
        return Consume(in values[0]) + add;
    }

    public static int UserModReq(int value) => CopyReference(in value);

    public static int Get(int index)
    {
        ReadOnlySpan<int> values = [11, -29, 37];
        GC.Collect();
        return values[index];
    }
}
