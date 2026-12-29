using System;
using System.Runtime.CompilerServices;

internal struct RuntimeStringSlot
{
    internal string Text;
    internal RuntimeStringSlot(string text) => Text = text;
}

internal struct RuntimeNestedSlot
{
    internal RuntimeStringSlot Inner;
    internal RuntimeNestedSlot(string text) => Inner = new RuntimeStringSlot(text);
}

internal struct RuntimeNumberSlot
{
    internal int Value;
    internal RuntimeNumberSlot(int value) => Value = value;
}

internal enum RuntimeCode : short { Ready }
internal sealed class RuntimeItem { }

public static class RuntimeLayoutCases
{
    public static int LocalReferences(int x)
    {
        int mask = RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeNumberSlot>() ? 1 : 0;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeNestedSlot>()) mask |= 2;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeCode>()) mask |= 4;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeItem>()) mask |= 8;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeItem[]>()) mask |= 16;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeNumberSlot[]>()) mask |= 32;
        return x ^ mask;
    }

    public static int ConstructedReferences(int x)
    {
        int mask = RuntimeHelpers.IsReferenceOrContainsReferences<(int, string)>() ? 1 : 0;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<(int, int)>()) mask |= 2;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<Tuple<int>>()) mask |= 4;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<int?>()) mask |= 8;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<RuntimeStringSlot?>()) mask |= 16;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<(int, RuntimeNestedSlot)>()) mask |= 32;
        return x ^ mask;
    }

    public static int Bytes(int x)
    {
        var source = new byte[5];
        source[1] = unchecked((byte)x);
        source[3] = 255;
        var part = RuntimeHelpers.GetSubArray(source, 1..^1);
        source[1] = 0;
        part[2] = 7;
        return part.Length + part[0] + source[3];
    }

    public static int Units(int x)
    {
        var source = new char[3];
        source[1] = unchecked((char)x);
        source[2] = '\ud800';
        var part = source[1..];
        source[1] = 'a';
        return part.Length ^ part[0] ^ part[1];
    }

    public static int Flags(int x)
    {
        var values = new bool[4];
        values[2] = x < 0;
        var part = values[1..^1];
        values[2] = !values[2];
        return part[1] ? -part.Length : part.Length;
    }

    public static int RangeError(int x)
    {
        try { return RuntimeHelpers.GetSubArray(new byte[2], 1..^2).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 23; }
    }
}
