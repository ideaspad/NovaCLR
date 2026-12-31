using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace UserWrites;

public static class Cases
{
    private sealed class Token { public int Id; }
    private struct Pair { public Token Left, Right; }
    private struct Cell<T> { public T Data; public int Flag; }
    private static void Zero(ref nint value, nuint words)
    {
        if (words != 0) value = 0;
    }
    private static void Nonzero(ref nint value, nuint words)
    {
        if (words != 0) value = 1;
    }
    private static void NoGuard(ref nint value, nuint words) { value = 0; }
    private static void TooFar(ref nint value, nuint words)
    {
        if (words != 0) Unsafe.Add(ref value, 1) = 0;
    }

    public static int Refs()
    {
        var data = new object[13];
        data[0] = new object();
        data[12] = new object();
        new Span<object>(data).Clear();
        return data[0] == null && data[12] == null ? 21 : -1;
    }

    public static int Nested()
    {
        var data = new Cell<Pair>[9];
        data[1].Data.Left = new Token { Id = 22 };
        data[1].Data.Right = new Token { Id = 33 };
        data[1].Flag = 7;
        data[8].Flag = 81;
        new Span<Cell<Pair>>(data).Clear();
        GC.Collect();
        return data[1].Data.Left == null && data[1].Data.Right == null ? data[1].Flag + data[8].Flag : -2;
    }

    public static int Partial()
    {
        var data = new Cell<Token>[4];
        var token = new Token { Id = 65 };
        data[0].Data = token;
        data[1].Data = token;
        data[2].Flag = 19;
        data[3].Flag = 13;
        new Span<Cell<Token>>(data, 1, 2).Clear();
        return data[1].Data == null ? data[0].Data.Id + data[2].Flag + data[3].Flag : -4;
    }

    public static int Empty()
    {
        var data = new Cell<object>[0];
        new Span<Cell<object>>(data).Clear();
        return data.Length;
    }

    public static int Default()
    {
        Span<Cell<object>> empty = default;
        empty.Clear();
        return 51;
    }

    public static int Single()
    {
        var data = new object();
        Zero(ref Unsafe.As<object, nint>(ref data), 1);
        return data == null ? 71 : -7;
    }

    public static int Array()
    {
        var data = new object[3];
        data[0] = data[1] = new object();
        Zero(ref Unsafe.As<object, nint>(ref MemoryMarshal.GetArrayDataReference(data)), 1);
        return data[0] == null && data[1] != null ? 99 : -8;
    }

    private static void Backwards(ref nint value, nuint words)
    {
        while (words != 0)
        {
            Unsafe.Add(ref Unsafe.Add(ref value, (nint)words), -1) = 0;
            --words;
        }
    }

    public static int Loop()
    {
        var data = new object[6];
        for (int i = 0; i < data.Length; ++i) data[i] = new object();
        Backwards(ref Unsafe.As<object, nint>(ref MemoryMarshal.GetArrayDataReference(data)), 5);
        GC.Collect();
        int result = 0;
        for (int i = 0; i < data.Length; ++i) if (data[i] == null) result |= 1 << i;
        return result;
    }

    private static int EqualType<T>(T[] value) => value.GetType() != typeof(T[]) ? -23 : 38;
    public static int Equal() => EqualType<object>(new object[8]);
    public static int Covariant() => EqualType<object>(new string[8]);

    public static int Unselected()
    {
        object[] data = new object[3];
        if (data.GetType() != typeof(object[])) return Read();
        return 97;
    }

    public static int Read() {
        var data = new object();
        return (int)Unsafe.As<object, nint>(ref data);
    }
    public static int Write() {
        var data = new object();
        Nonzero(ref Unsafe.As<object, nint>(ref data), 1);
        return 10;
    }
    public static int Unguarded() {
        var data = new object();
        NoGuard(ref Unsafe.As<object, nint>(ref data), 0);
        return 11;
    }
    public static int Outside() {
        var data = new object();
        TooFar(ref Unsafe.As<object, nint>(ref data), 1);
        return 12;
    }
    public static int Oversize() {
        var data = new object();
        Zero(ref Unsafe.As<object, nint>(ref data), 2);
        return 13;
    }
    public static int Split() {
        var data = new Cell<Token>[1];
        Zero(ref Unsafe.As<Cell<Token>, nint>(ref data[0]), 1);
        return 14;
    }
}
