using System;

public sealed class VectorMark { }
public sealed class VectorBox<T> { }

public static class GenericVectorIndex
{
    private static T[] Empty<T>() => Array.Empty<T>();
    private static T Read<T>(T[] values, int index) => values[index];

    private static int Check<T>(int index, T[] expected, T item = default)
    {
        T[] values = Array.Empty<T>();
        int flags = values.Length == 0 && ReferenceEquals(values, expected) ? 1 : 0;
        try { _ = values[index]; }
        catch (IndexOutOfRangeException) { flags |= 2; }
        try { _ = Read(values, index); }
        catch (IndexOutOfRangeException) { flags |= 4; }
        try { values[index] = item; }
        catch (IndexOutOfRangeException) { flags |= 8; }
        GC.Collect();
        if (ReferenceEquals(values, Empty<T>()) && !ReferenceEquals(values, new T[0])) flags |= 16;
        return flags;
    }

    private static int RoundTrip<T>(T value, int index) where T : class
    {
        var items = new T[2];
        items[1] = value;
        GC.Collect();
        int flags = ReferenceEquals(Read(items, 1), value) ? 1 : 0;
        if (Read(items, 0) is null) flags |= 2;
        try { _ = items[index]; flags |= 4; }
        catch (IndexOutOfRangeException) { flags |= 8; }
        return flags;
    }

    private static class Owner<T>
    {
        public static int Inspect<U>(int index)
        {
            T[] first = Array.Empty<T>();
            U[] second = Array.Empty<U>();
            int flags = ReferenceEquals(first, second) ? 1 : 0;
            try { _ = first[index]; }
            catch (IndexOutOfRangeException) { flags |= 2; }
            try { _ = second[index]; }
            catch (IndexOutOfRangeException) { flags |= 4; }
            if (ReferenceEquals(first, Empty<T>()) && ReferenceEquals(second, Empty<U>())) flags |= 8;
            return flags;
        }
    }

    public static int Strings(int x) => x ^ Check(x, Array.Empty<string>());
    public static int Objects(int x) => x ^ Check(x, Array.Empty<object>());
    public static int Local(int x) => x ^ Check(x, Array.Empty<VectorMark>());
    public static int Closed(int x) => x ^ Check(x, Array.Empty<VectorBox<int>>());
    public static int Nested(int x) => x ^ Check(x, Array.Empty<VectorBox<VectorBox<VectorMark>>>());
    public static int Vector(int x) => x ^ Check(x, Array.Empty<VectorBox<string[]>>());
    public static int WriteText(int x) => x ^ RoundTrip("sample", x);
    public static int WriteObject(int x) => x ^ RoundTrip(new object(), x);
    public static int WriteLocal(int x) => x ^ RoundTrip(new VectorMark(), x);
    public static int WriteClosed(int x) => x ^ RoundTrip(new VectorBox<string>(), x);
    public static int Distinct(int x) => x ^ Owner<VectorBox<string>>.Inspect<VectorBox<object>>(x);
    public static int Same(int x) => x ^ Owner<VectorBox<string>>.Inspect<VectorBox<string>>(x);
    public static int Mixed(int x)
    {
        int text = Check(x, Array.Empty<string>());
        int first = Check(x, Array.Empty<VectorBox<object>>());
        int second = Check(x, Array.Empty<VectorBox<string>>());
        int mark = Check(x, Array.Empty<VectorMark>());
        return x ^ (text | first << 5 | second << 10 | mark << 15);
    }

    private static T Echo<T>(T item)
    {
        T[] values = new T[2];
        values[1] = item;
        GC.Collect();
        return Read(values, 1);
    }

    public static int Narrow(int x)
    {
        int flags = Check(x, Array.Empty<byte>(), (byte)1);
        flags |= Check(x, Array.Empty<sbyte>(), (sbyte)-1) << 5;
        flags |= Check(x, Array.Empty<short>(), (short)-2) << 10;
        flags |= Check(x, Array.Empty<ushort>(), (ushort)2) << 15;
        flags |= Check(x, Array.Empty<char>(), 'q') << 20;
        if (Echo((byte)255) == 255 && Echo((sbyte)-1) == -1) flags |= 1 << 25;
        if (Echo((short)-32768) == -32768 && Echo((ushort)65535) == 65535 && Echo((char)65535) == 65535)
            flags |= 1 << 26;
        return flags ^ x;
    }

    public static int Wide(int x)
    {
        int flags = Check(x, Array.Empty<int>(), x);
        flags |= Check(x, Array.Empty<uint>(), unchecked((uint)x)) << 5;
        flags |= Check(x, Array.Empty<long>(), 20000000001L) << 10;
        flags |= Check(x, Array.Empty<ulong>(), ulong.MaxValue) << 15;
        flags |= Check(x, Array.Empty<float>(), -1.25f) << 20;
        flags |= Check(x, Array.Empty<double>(), 17.5d) << 25;
        if (Echo(uint.MaxValue) == uint.MaxValue && Echo(-20000000001L) == -20000000001L &&
            Echo(ulong.MaxValue) == ulong.MaxValue && Echo(-1.25f) == -1.25f && Echo(17.5d) == 17.5d)
            flags |= 1 << 30;
        return flags ^ x;
    }

    private static void Print(string name, Func<int, int> method)
    {
        Console.WriteLine("GenericVectorIndex\t" + name + "\t" + method(0) + "\t" + method(1) +
            "\t" + method(-1) + "\t" + method(int.MinValue) + "\t" + method(int.MaxValue));
    }

    public static void Main()
    {
        Print(nameof(Strings), Strings);
        Print(nameof(Objects), Objects);
        Print(nameof(Local), Local);
        Print(nameof(Closed), Closed);
        Print(nameof(Nested), Nested);
        Print(nameof(Vector), Vector);
        Print(nameof(WriteText), WriteText);
        Print(nameof(WriteObject), WriteObject);
        Print(nameof(WriteLocal), WriteLocal);
        Print(nameof(WriteClosed), WriteClosed);
        Print(nameof(Distinct), Distinct);
        Print(nameof(Same), Same);
        Print(nameof(Mixed), Mixed);
        Print(nameof(Narrow), Narrow);
        Print(nameof(Wide), Wide);
    }
}
