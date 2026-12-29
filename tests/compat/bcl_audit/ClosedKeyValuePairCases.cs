using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

internal sealed class Payload
{
    internal readonly int Id;
    internal readonly string Tag;
    internal Payload(int id, string tag) { Id = id; Tag = tag; }
}

internal struct Cell
{
    internal int Tag;
    internal Payload Item;
}

internal struct Witness
{
    internal WeakReference<Payload> Watch;
}

internal enum Color : byte { None = 0, Red = 1, Blue = 200 }
internal enum Flag64 : long { Zero = 0, High = 0x123456789ABCDEF0L }

public static class Entry
{
    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    private static int HashText(string s)
    {
        if (s == null) return -17;
        int h = 23;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 31 + s[i]);
        return h;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell MakeCell(int x, string tag)
    {
        Cell c;
        c.Tag = x;
        c.Item = new Payload(x ^ 0x55, tag);
        return c;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static KeyValuePair<long, int> PassWide(KeyValuePair<long, int> pair) =>
        new KeyValuePair<long, int>(pair.Key + 1, pair.Value ^ 3);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static KeyValuePair<string, int> ReassignByVal(KeyValuePair<string, int> pair)
    {
        var saved = pair;
        pair = default;
        return saved;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ReplaceByRef(ref KeyValuePair<string, int> pair, string k, int v)
    {
        pair = new KeyValuePair<string, int>(k, v);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadIn(in KeyValuePair<string, Cell> pair) =>
        unchecked(HashText(pair.Key) ^ pair.Value.Tag ^ (pair.Value.Item == null ? -1 : pair.Value.Item.Id));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static KeyValuePair<K, V> MakeGeneric<K, V>(K k, V v) => new KeyValuePair<K, V>(k, v);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static KeyValuePair<K, V> CreateGeneric<K, V>(K k, V v) => KeyValuePair.Create(k, v);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SplitGeneric<K, V>(KeyValuePair<K, V> pair, out K k, out V v) =>
        pair.Deconstruct(out k, out v);

    public static int IntInt(int x)
    {
        var a = new KeyValuePair<int, int>(x, ~x);
        var b = KeyValuePair.Create(x + 3, x - 7);
        a.Deconstruct(out int k, out int v);
        var (bk, bv) = b;
        return unchecked(a.Key * 3 + a.Value * 5 + k * 7 + v * 11 + bk * 13 + bv * 17);
    }

    public static int WidePairs(int x)
    {
        long hi = ((long)(x ^ 0x13572468) << 32) | (uint)(x + 19);
        var a = new KeyValuePair<long, int>(hi, x - 5);
        var b = KeyValuePair.Create(x + 7, ~hi);
        var c = KeyValuePair.Create(hi, hi ^ 0x55AA55AA55AA55AAL);
        var d = PassWide(a);
        a.Deconstruct(out long ak, out int av);
        b.Deconstruct(out int bk, out long bv);
        c.Deconstruct(out long ck, out long cv);
        return unchecked((int)(ak >> 32) ^ (int)ak ^ (av * 3) ^ (bk * 5) ^
                         (int)(bv >> 32) ^ (int)bv ^ (int)(ck >> 32) ^ (int)(cv >> 32) ^
                         (int)(d.Key >> 32) ^ d.Value);
    }

    public static int NarrowSigned(int x)
    {
        var a = new KeyValuePair<sbyte, byte>((sbyte)x, (byte)(x ^ 0xA5));
        var b = KeyValuePair.Create((short)(x * 3), (ushort)(x ^ 0x5A5A));
        var c = new KeyValuePair<bool, char>((x & 1) != 0, (char)('A' + ((x & 15))));
        a.Deconstruct(out sbyte sb, out byte ub);
        b.Deconstruct(out short s16, out ushort u16);
        c.Deconstruct(out bool flg, out char ch);
        return unchecked(a.Key + a.Value * 3 + sb * 5 + ub * 7 +
                         b.Key * 11 + b.Value * 13 + s16 * 17 + u16 * 19 +
                         (c.Key ? 23 : 29) + (flg ? 31 : 37) + c.Value * 41 + ch * 43);
    }

    public static int FloatDouble(int x)
    {
        float f = (x & 255) * 0.5f - 32.25f;
        double d = (x & 1023) * 0.125 + 1.5;
        var a = new KeyValuePair<float, double>(f, d);
        var b = KeyValuePair.Create((uint)x, (ulong)(uint)~x | ((ulong)(uint)(x + 9) << 32));
        a.Deconstruct(out float af, out double ad);
        b.Deconstruct(out uint bu, out ulong bul);
        int fa = BitConverter.SingleToInt32Bits(a.Key) ^ BitConverter.SingleToInt32Bits(af);
        long da = BitConverter.DoubleToInt64Bits(a.Value) ^ BitConverter.DoubleToInt64Bits(ad);
        return unchecked(fa ^ (int)da ^ (int)(da >> 32) ^
                         (int)b.Key ^ (int)bu ^ (int)(b.Value >> 32) ^ (int)bul ^
                         BitConverter.SingleToInt32Bits(af) ^ (int)(BitConverter.DoubleToInt64Bits(ad) >> 32));
    }

    public static int StringInt(int x)
    {
        string label = (x & 1) == 0 ? "even" : "odd";
        var a = new KeyValuePair<string, int>(label, x + 11);
        var b = KeyValuePair.Create(x - 13, x == 0 ? (string)null : "nz");
        var empty = default(KeyValuePair<string, int>);
        a.Deconstruct(out string ak, out int av);
        b.Deconstruct(out int bk, out string bv);
        return unchecked(HashText(a.Key) * 3 + a.Value * 5 + HashText(ak) * 7 + av * 11 +
                         b.Key * 13 + HashText(b.Value) * 17 + bk * 19 + HashText(bv) * 23 +
                         HashText(empty.Key) * 29 + empty.Value * 31);
    }

    public static int StringString(int x)
    {
        string k = x < 0 ? "neg" : "pos";
        string v = (x & 1) == 0 ? "zero" : "one";
        var a = new KeyValuePair<string, string>(k, v);
        var b = KeyValuePair.Create(v, k);
        a.Deconstruct(out string k1, out string v1);
        string aliased = "init";
        b.Deconstruct(out aliased, out aliased);
        return unchecked(HashText(a.Key) * 3 + HashText(a.Value) * 5 +
                         HashText(k1) * 7 + HashText(v1) * 11 +
                         HashText(aliased) * 13);
    }

    public static int ClassAndArray(int x)
    {
        var p = x == 0 ? null : new Payload(x, "pay");
        var arr = new int[] { x, ~x, x + 5 };
        var a = new KeyValuePair<Payload, int[]>(p, arr);
        var b = KeyValuePair.Create<string, object>("obj", p);
        a.Deconstruct(out Payload ap, out int[] aarr);
        b.Deconstruct(out string bk, out object bv);
        int pid = a.Key == null ? -3 : a.Key.Id;
        int apid = ap == null ? -5 : ap.Id;
        int bpid = bv is Payload bp ? bp.Id : -7;
        return unchecked(pid * 3 + apid * 5 + a.Value[0] + aarr[1] * 7 + aarr[2] * 11 +
                         HashText(bk) * 13 + bpid * 17);
    }

    public static int LocalEnum(int x)
    {
        Color c = (x & 1) == 0 ? Color.Red : Color.Blue;
        Flag64 f = x < 0 ? Flag64.Zero : Flag64.High;
        var a = new KeyValuePair<Color, int>(c, x ^ 7);
        var b = KeyValuePair.Create("flag", f);
        a.Deconstruct(out Color ac, out int av);
        b.Deconstruct(out string bk, out Flag64 bf);
        return unchecked((int)a.Key * 3 + (int)ac * 5 + a.Value * 7 + av * 11 +
                         HashText(bk) * 13 + (int)((long)b.Value >> 32) ^ (int)(long)bf);
    }

    public static int StructCopy(int x)
    {
        Cell src = MakeCell(x, "orig");
        var pair = new KeyValuePair<string, Cell>("cell", src);
        src.Tag = x ^ 0x1234567;
        src.Item = null;
        if (pair.Value.Tag != x || pair.Value.Item == null || pair.Value.Item.Id != (x ^ 0x55)) return -1;

        var copy = pair;
        pair = default;
        if (pair.Key != null || pair.Value.Tag != 0 || pair.Value.Item != null) return -2;
        if (copy.Key != "cell" || copy.Value.Tag != x || copy.Value.Item.Id != (x ^ 0x55)) return -3;

        Cell readOut = copy.Value;
        readOut.Tag = ~x;
        readOut.Item = null;
        if (copy.Value.Tag != x || copy.Value.Item == null) return -4;

        copy.Deconstruct(out string dk, out Cell dv);
        dv.Tag = x + 999;
        if (copy.Value.Tag != x || dk != "cell" || dv.Item.Id != (x ^ 0x55)) return -5;

        return unchecked(HashText(dk) ^ copy.Value.Tag ^ copy.Value.Item.Id ^ 19);
    }

    public static int NestedPair(int x)
    {
        var inner = KeyValuePair.Create(x + 1, "in");
        var outer = new KeyValuePair<string, KeyValuePair<int, string>>("out", inner);
        inner = default;
        outer.Deconstruct(out string ok, out KeyValuePair<int, string> ov);
        ov.Deconstruct(out int ik, out string iv);

        var wide = new KeyValuePair<int, long>(x, ((long)x << 32) | 0x1234u);
        var outer2 = KeyValuePair.Create(wide, new Payload(x ^ 9, "np"));
        outer2.Deconstruct(out var w2, out var p2);
        return unchecked(HashText(ok) * 3 + ik * 5 + HashText(iv) * 7 +
                         outer.Value.Key * 11 + w2.Key * 13 + (int)(w2.Value >> 32) + p2.Id * 17);
    }

    public static int GenericHelpers(int x)
    {
        var p1 = MakeGeneric("gen", x + 2);
        var p2 = CreateGeneric(x - 2, "gen2");
        var p3 = MakeGeneric(x, (uint)(~x));
        var p4 = CreateGeneric(x, MakeCell(x, "gc"));
        var p5 = CreateGeneric(x, x ^ 31);
        SplitGeneric(p1, out string s1, out int i1);
        SplitGeneric(p2, out int i2, out string s2);
        SplitGeneric(p3, out int i3, out uint u3);
        SplitGeneric(p4, out int i4, out Cell c4);
        SplitGeneric(p5, out int a5, out int b5);
        return unchecked(HashText(s1) + i1 * 3 + i2 * 5 + HashText(s2) +
                         i3 * 7 + (int)u3 * 11 + i4 * 13 + c4.Tag * 17 + c4.Item.Id +
                         a5 * 19 + b5 * 23);
    }

    public static int ByRefPass(int x)
    {
        var p = new KeyValuePair<string, int>("first", x);
        var kept = ReassignByVal(p);
        if (p.Key != "first" || p.Value != x || kept.Key != "first") return -1;
        ReplaceByRef(ref p, "second", ~x);
        if (p.Key != "second" || p.Value != ~x) return -2;
        var cellPair = new KeyValuePair<string, Cell>("in", MakeCell(x, "in"));
        return unchecked(HashText(p.Key) ^ p.Value ^ ReadIn(in cellPair));
    }

    public static int ClosedIdentity(int x)
    {
        var p1 = new KeyValuePair<int, string>(x, "id");
        object b1 = p1;
        object b2 = p1;
        if (ReferenceEquals(b1, b2)) return -1;
        if (!(b1 is KeyValuePair<int, string>)) return -2;
        if (b1 is KeyValuePair<uint, string>) return -3;
        if (b1 is KeyValuePair<string, int>) return -4;
        if (b1 is KeyValuePair<int, object>) return -5;
        if (b1 is KeyValuePair<int, int>) return -6;

        var u1 = (KeyValuePair<int, string>)b1;
        if (u1.Key != x || u1.Value != "id") return -7;

        int caught = 0;
        try { var bad = (KeyValuePair<uint, string>)b1; return bad.Value.Length; }
        catch (InvalidCastException) { caught |= 1; }
        try { var bad = (KeyValuePair<int, object>)b1; return bad.Key; }
        catch (InvalidCastException) { caught |= 2; }
        try { var bad = (KeyValuePair<string, int>)b1; return bad.Value; }
        catch (InvalidCastException) { caught |= 4; }
        try { object nil = null; var bad = (KeyValuePair<int, string>)nil; return bad.Key; }
        catch (NullReferenceException) { caught |= 8; }

        object bEnum = new KeyValuePair<Color, int>(Color.Red, x);
        if (bEnum is KeyValuePair<byte, int>) return -8;
        try { var bad = (KeyValuePair<byte, int>)bEnum; return bad.Value; }
        catch (InvalidCastException) { caught |= 16; }

        var uEnum = (KeyValuePair<Color, int>)bEnum;
        if (uEnum.Key != Color.Red || uEnum.Value != x) return -9;

        return unchecked((caught << 16) ^ (x & 0xFFFF) ^ HashText(u1.Value));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static KeyValuePair<string, Payload> SeedPayload(ref Witness witness, int x)
    {
        var p = new Payload(x, "live");
        witness.Watch = new WeakReference<Payload>(p);
        return new KeyValuePair<string, Payload>("k", p);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static KeyValuePair<int, Cell> SeedCell(ref Witness witness, int x)
    {
        var c = MakeCell(x, "cell-live");
        witness.Watch = new WeakReference<Payload>(c.Item);
        return KeyValuePair.Create(x, c);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool InspectPayload(KeyValuePair<string, Payload> pair, ref Witness witness, int x) =>
        witness.Watch.TryGetTarget(out var item) && ReferenceEquals(item, pair.Value) && item.Id == x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool InspectCell(KeyValuePair<int, Cell> pair, ref Witness witness, int x) =>
        witness.Watch.TryGetTarget(out var item) && ReferenceEquals(item, pair.Value.Item) &&
        pair.Key == x && pair.Value.Tag == x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Released(ref Witness witness)
    {
        Collect();
        return !witness.Watch.TryGetTarget(out var item) && item == null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldLocal(ref Witness witness, int x)
    {
        var pair = SeedPayload(ref witness, x);
        Collect();
        if (!InspectPayload(pair, ref witness, x)) return false;
        var copy = pair;
        pair = default;
        Collect();
        return pair.Key == null && pair.Value == null && InspectPayload(copy, ref witness, x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldCellLocal(ref Witness witness, int x)
    {
        var pair = SeedCell(ref witness, x);
        Collect();
        if (!InspectCell(pair, ref witness, x)) return false;
        var copy = pair;
        pair = default;
        Collect();
        return pair.Key == 0 && pair.Value.Item == null && InspectCell(copy, ref witness, x);
    }

    public static int GcLocalAndCopy(int x)
    {
        Witness w1 = default, w2 = default;
        if (!HoldLocal(ref w1, x) || !Released(ref w1)) return -1;
        if (!HoldCellLocal(ref w2, x) || !Released(ref w2)) return -2;
        return x ^ 41;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int TriggerCollect(int x)
    {
        Collect();
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool KeepArg(KeyValuePair<string, Payload> pair, ref Witness witness, int x)
    {
        Collect();
        return InspectPayload(pair, ref witness, x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldEvalStack(ref Witness witness, int x) =>
        InspectPayload(SeedPayload(ref witness, x), ref witness, TriggerCollect(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldArgPass(ref Witness witness, int x) =>
        KeepArg(SeedPayload(ref witness, x), ref witness, x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldDeconstruct(ref Witness witness, int x)
    {
        var pair = SeedPayload(ref witness, x);
        pair.Deconstruct(out _, out Payload extracted);
        pair = default;
        Collect();
        return witness.Watch.TryGetTarget(out var live) && ReferenceEquals(live, extracted);
    }

    public static int GcStackAndArg(int x)
    {
        Witness w1 = default, w2 = default, w3 = default;
        if (!HoldEvalStack(ref w1, x) || !Released(ref w1)) return -1;
        if (!HoldArgPass(ref w2, x) || !Released(ref w2)) return -2;
        if (!HoldDeconstruct(ref w3, x) || !Released(ref w3)) return -3;
        return x ^ 43;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool HoldBox(ref Witness witness, int x)
    {
        object box = SeedPayload(ref witness, x);
        Collect();
        var unboxed = (KeyValuePair<string, Payload>)box;
        return InspectPayload(unboxed, ref witness, x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ThrowWithPair(ref Witness witness, int x)
    {
        var pair = SeedPayload(ref witness, x);
        try
        {
            throw new InvalidOperationException();
        }
        finally
        {
            Collect();
            if (!InspectPayload(pair, ref witness, x)) throw new ArgumentException();
        }
    }

    public static int GcBoxAndUnwind(int x)
    {
        Witness w1 = default, w2 = default;
        if (!HoldBox(ref w1, x) || !Released(ref w1)) return -1;
        try { ThrowWithPair(ref w2, x); return -2; }
        catch (InvalidOperationException)
        {
            return Released(ref w2) ? x ^ 47 : -3;
        }
    }

    public static int AliasDeconstruct(int x)
    {
        var ip = new KeyValuePair<int, int>(x - 14, x + 27);
        int iv = 0;
        ip.Deconstruct(out iv, out iv);
        var sp = new KeyValuePair<string, string>("left", "right");
        string sv = "";
        sp.Deconstruct(out sv, out sv);
        return unchecked(iv * 17 + HashText(sv));
    }

    public static int FrameworkValues(int x)
    {
        decimal d = new decimal(x, 0, 0, x < 0, 2);
        TimeSpan ts = TimeSpan.FromTicks((long)x * 1000L);
        var a = new KeyValuePair<int, decimal>(x, d);
        var b = KeyValuePair.Create("ts", ts);
        a.Deconstruct(out int ak, out decimal ad);
        b.Deconstruct(out string bk, out TimeSpan bts);
        return unchecked(ak ^ decimal.GetBits(ad)[0] ^ decimal.GetBits(a.Value)[3] ^
                         HashText(bk) ^ (int)(bts.Ticks >> 32) ^ (int)b.Value.Ticks);
    }

    public static int Control(int x) => unchecked(x * 3 + 7);

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases = [
            IntInt, WidePairs, NarrowSigned, FloatDouble, StringInt, StringString,
            ClassAndArray, LocalEnum, StructCopy, NestedPair, GenericHelpers, ByRefPass,
            ClosedIdentity, GcLocalAndCopy, GcStackAndArg, GcBoxAndUnwind,
            AliasDeconstruct, FrameworkValues, Control
        ];
        foreach (var method in cases)
        {
            Console.WriteLine($"Entry\t{method.Method.Name}\t" +
                string.Join("\t", Array.ConvertAll(inputs, method)));
        }
    }
}
