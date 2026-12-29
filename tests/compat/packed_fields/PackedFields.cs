using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class PackedFields
{
    [StructLayout(LayoutKind.Sequential, Pack = 1)]
    private struct One { public byte Lead; public long Value; public ushort Tail; }

    [StructLayout(LayoutKind.Sequential, Pack = 2)]
    private struct Two { public byte Lead; public long Value; public ushort Tail; }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    private struct Four { public byte Lead; public long Value; public ushort Tail; }

    [StructLayout(LayoutKind.Sequential, Pack = 8)]
    private struct Eight { public byte Lead; public long Value; public ushort Tail; }

    // Check the nested sequential offsets through independent scalar views.
    [StructLayout(LayoutKind.Explicit, Size = 72)]
    private struct Views
    {
        [FieldOffset(0)] public One A;
        [FieldOffset(1)] public long First;
        [FieldOffset(16)] public Two B;
        [FieldOffset(18)] public long Second;
        [FieldOffset(32)] public Four C;
        [FieldOffset(36)] public long Third;
        [FieldOffset(48)] public Eight D;
        [FieldOffset(56)] public long Fourth;
    }

    [StructLayout(LayoutKind.Explicit, Pack = 1, Size = 10)]
    private struct Overlay
    {
        [FieldOffset(0)] public byte Before;
        [FieldOffset(1)] public long Wide;
        [FieldOffset(1)] public double Floating;
        [FieldOffset(1)] public int Low;
        [FieldOffset(5)] public uint High;
        [FieldOffset(1)] public sbyte SignedByte;
        [FieldOffset(1)] public byte UnsignedByte;
        [FieldOffset(3)] public short SignedWord;
        [FieldOffset(3)] public ushort UnsignedWord;
        [FieldOffset(3)] public char Character;
        [FieldOffset(9)] public byte After;
    }

    public static unsafe int Sizes(int input)
    {
        int bits = sizeof(One) == 11 && sizeof(Two) == 12 ? 1 : 0;
        if (sizeof(Four) == 16 && sizeof(Eight) == 24) bits |= 2;
        if (sizeof(Views) == 72) bits |= 4;
        if (sizeof(Overlay) == 10) bits |= 8;
        return input ^ bits;
    }

    public static int Offsets(int input)
    {
        long value = ((long)input << 32) | 0x76543210L;
        Views views = default;
        views.A.Value = value;
        views.Second = ~value;
        views.C.Value = value;
        views.Fourth = ~value;
        int bits = views.First == value ? 1 : 0;
        if (views.B.Value == ~value) bits |= 2;
        if (views.Third == value) bits |= 4;
        if (views.D.Value == ~value) bits |= 8;
        return input ^ bits;
    }

    public static int CopyPacked(int input)
    {
        One source = new One { Lead = (byte)input, Value = ~((long)input), Tail = (ushort)~input };
        var array = new One[2];
        array[1] = source;
        array[1].Value = input;
        array[1].Lead = (byte)~input;
        One snapshot = array[1];
        array[1] = default;
        int bits = source.Value == ~((long)input) && source.Lead == (byte)input ? 1 : 0;
        if (snapshot.Value == input && snapshot.Lead == (byte)~input) bits |= 2;
        if (snapshot.Tail == (ushort)~input && source.Tail == snapshot.Tail) bits |= 4;
        if (array[0].Value == 0 && array[1].Lead == 0 && array[1].Tail == 0) bits |= 8;
        return input ^ bits;
    }

    public static int SignedViews(int input)
    {
        Overlay cell = default;
        cell.Wide = ((long)input << 32) | (uint)(input ^ 0x76543210);
        int bits = cell.High == (uint)input && cell.Low == (input ^ 0x76543210) ? 1 : 0;
        if (cell.SignedByte == (sbyte)cell.Low && cell.UnsignedByte == (byte)cell.Low) bits |= 2;
        if (cell.SignedWord == (short)(cell.Low >> 16) && cell.UnsignedWord == (ushort)(cell.Low >> 16)) bits |= 4;
        if (cell.Character == (char)(cell.Low >> 16)) bits |= 8;
        return input ^ bits;
    }

    public static int WideAndNarrow(int input)
    {
        Overlay cell = default;
        cell.Before = 0xab;
        cell.After = 0xcd;
        cell.Floating = -1.5;
        int bits = cell.Wide == unchecked((long)0xbff8000000000000UL) ? 1 : 0;
        cell.SignedByte = (sbyte)input;
        cell.UnsignedWord = (ushort)~input;
        if (cell.Low == ((input & 255) | (~input << 16))) bits |= 2;
        cell.High = (uint)input;
        if (cell.Wide >> 32 == input && cell.Before == 0xab && cell.After == 0xcd) bits |= 4;
        cell.Character = (char)input;
        if (cell.UnsignedWord == (ushort)input && cell.SignedByte == (sbyte)input) bits |= 8;
        return input ^ bits;
    }

    public static int ByteStore(int input)
    {
        Overlay cell = default;
        cell.Low = 0x76543210;
        cell.SignedByte = (sbyte)(input ^ 0x80);
        return cell.Low ^ cell.SignedByte;
    }

    public static int WordStore(int input)
    {
        Overlay cell = default;
        cell.Low = 0x76543210;
        cell.SignedWord = (short)(input ^ 0x8000);
        return cell.Low ^ cell.SignedWord;
    }

    [StructLayout(LayoutKind.Explicit)]
    private struct Invalid
    {
        [FieldOffset(0)] public object? Root;
        [FieldOffset(0)] public long Data;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Overlap(int input)
    {
        Invalid cell = default;
        cell.Data = input;
        return cell.Root == null ? 0 : 1;
    }

    private static void Write(string name, Func<int, int> method)
    {
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("PackedFields\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method.Invoke)));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Sizes), Sizes);
        Write(nameof(Offsets), Offsets);
        Write(nameof(CopyPacked), CopyPacked);
        Write(nameof(SignedViews), SignedViews);
        Write(nameof(WideAndNarrow), WideAndNarrow);
        Write(nameof(ByteStore), ByteStore);
        Write(nameof(WordStore), WordStore);
        try { Console.WriteLine(Overlap(1)); }
        catch (TypeLoadException) { Console.WriteLine(nameof(TypeLoadException)); }
    }
}
