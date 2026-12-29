using System;
using System.Collections.Generic;

public struct Point2
{
    public int X;
    public int Y;
    public Point2(int x, int y) { X = x; Y = y; }
}

public class NodeBase
{
    public int Val;
    public virtual int Score { get; set; }
    public long Wide;
    public double Ratio;
    public string? Name;
    public int[]? Data;
    public NodeBase? Child;
    public int SideCalls;

    public int Step(int delta)
    {
        SideCalls++;
        return delta + SideCalls;
    }

    public string NextTag(string prefix)
    {
        SideCalls++;
        return prefix + (SideCalls > 1 ? "2" : "1");
    }
}

public sealed class NodeDerived : NodeBase
{
    private int _score;
    public override int Score
    {
        get => _score;
        set => _score = value * 2;
    }
}

public interface IPropTarget
{
    int Level { get; set; }
    int this[int index] { get; set; }
}

public sealed class PropTarget : IPropTarget
{
    public int Level { get; set; }
    private readonly int[] _buf = new int[4];
    public int this[int index]
    {
        get => _buf[index];
        set => _buf[index] = value;
    }
}

// Group 2: partial constructors (base, derived with :base/:this, struct)
public partial class PartialBase
{
    public int BaseVal;
    public partial PartialBase(int seed);
}

public partial class PartialBase
{
    public partial PartialBase(int seed) => BaseVal = seed + 5;
}

public sealed partial class PartialDerived : PartialBase
{
    public int Extra;
    public partial PartialDerived(int seed, int extra);
    public partial PartialDerived(int single);
}

public sealed partial class PartialDerived
{
    public partial PartialDerived(int seed, int extra) : base(seed) => Extra = extra * 3;
    public partial PartialDerived(int single) : this(single + 1, single + 2) { }
}

public partial struct PartialStruct
{
    public int A;
    public int B;
    public partial PartialStruct(int a, int b);
}

public partial struct PartialStruct
{
    public partial PartialStruct(int a, int b)
    {
        A = a + 2;
        B = b * 4;
    }
}

// Group 2: partial events (instance, static, interface, ref delegate)
delegate void RefDelta(ref int acc, in int step);

public interface IPartialEventHost
{
    event Action<int>? Tick;
}

public sealed partial class PartialEventHost : IPartialEventHost
{
    public partial event Action<int>? Tick;
    public static partial event Action<int>? StaticTick;
    internal partial event RefDelta? Delta;
}

public sealed partial class PartialEventHost
{
    private Action<int>? _tick;
    private static Action<int>? _staticTick;
    private RefDelta? _delta;
    public int AddCount;
    public int RemoveCount;

    public partial event Action<int>? Tick
    {
        add { AddCount++; _tick += value; }
        remove { RemoveCount++; _tick -= value; }
    }

    public static partial event Action<int>? StaticTick
    {
        add { _staticTick += value; }
        remove { _staticTick -= value; }
    }

    internal partial event RefDelta? Delta
    {
        add { AddCount += 10; _delta += value; }
        remove { RemoveCount += 10; _delta -= value; }
    }

    public void Fire(int v) => _tick?.Invoke(v);
    public static void FireStatic(int v) => _staticTick?.Invoke(v);
    public static void ClearStatic() => _staticTick = null;
    public void FireDelta(ref int acc, in int step) => _delta?.Invoke(ref acc, in step);
}

// Group 4: local generic types for unbound nameof
public sealed class LocalBox<T>
{
    public T Value = default!;
    public sealed class InnerSlot<U> { }
}
public sealed class LocalMap<K, V> { }

// Group 3: delegates for simple lambda parameters with modifiers
delegate bool TryMapInt(int input, out int output);
delegate void ModInt(scoped ref int x, in int step, out int before, ref readonly int cap);
delegate void ModUInt(ref uint x, in uint step, out uint before);
delegate void ModByte(ref byte x, in byte step, out byte before);
delegate void ModSByte(ref sbyte x, in sbyte step, out sbyte before);
delegate void ModShort(ref short x, in short step, out short before);
delegate void ModUShort(ref ushort x, in ushort step, out ushort before);
delegate void ModChar(ref char x, in char step, out char before);
delegate void ModBool(ref bool x, in bool flip, out bool before);
delegate void ModNInt(ref nint x, in nint step, out nint before);
delegate void ModNUInt(ref nuint x, in nuint step, out nuint before);
delegate void ModLong(ref long x, in long step, out long before);
delegate void ModULong(ref ulong x, in ulong step, out ulong before);
delegate void ModDouble(scoped ref double x, in double step, out double before);
delegate void ModFloat(ref float x, ref readonly float step, out float before);
delegate void ModStruct(ref Point2 p, in Point2 d, out int sum);
delegate bool ModString(in string src, ref string acc, out string result);
delegate bool ModObject(scoped ref object slot, in object tag, out object prev);
delegate bool ModSpan(ReadOnlySpan<int> span, out int total);

public static class CSharp14Matrix
{
    private const string ConstListName = nameof(List<>);
    private const string ConstDictName = nameof(Dictionary<,>);

    private static int DefaultNameLen(string s = nameof(ReadOnlySpan<>)) => s.Length;

    // 1. Null-conditional field & property assignment (plain, virtual, interface, chained, short-circuit)
    public static int NullCondFieldsAndProps(int x)
    {
        int m = x & 15;
        NodeBase? empty = null;
        var side = new NodeBase();
        empty?.Val = side.Step(10);
        empty?.Score = side.Step(20);
        empty?.Wide = side.Step(30);
        empty?.Ratio = side.Step(40) * 0.5;
        empty?.Name = side.NextTag("no");
        empty?.Child?.Val = side.Step(50);
        int zeroSide = side.SideCalls; // must be 0

        NodeBase? b = new NodeDerived();
        b?.Val = side.Step(5 + m);
        b?.Score = side.Step(3);
        b?.Wide = side.Step(100) + 1000L;
        b?.Ratio = side.Step(2) * 1.5;
        b?.Name = side.NextTag("ok");
        b.Child = new NodeBase();
        b?.Child?.Val = side.Step(7);

        IPropTarget? itNull = null;
        itNull?.Level = side.Step(99);
        IPropTarget? itLive = new PropTarget();
        itLive?.Level = side.Step(4);

        return zeroSide * 100000
             + side.SideCalls * 1000
             + b.Val * 10
             + b.Score
             + (int)(b.Wide - 1000L)
             + (int)(b.Ratio * 2.0)
             + (b.Name?.Length ?? 0)
             + b.Child!.Val
             + itLive.Level;
    }

    // 2. Null-conditional compound assignment, ++, and ??= short-circuit
    public static int NullCondCompoundAndCoalesce(int x)
    {
        int m = x & 15;
        NodeBase? empty = null;
        var side = new NodeBase();
        empty?.Val += side.Step(10);
        empty?.Score -= side.Step(10);
        empty?.Score *= side.Step(2);
        empty?.Name ??= side.NextTag("skip");
        empty?.Data ??= new int[] { side.Step(1) };
        int zeroSide = side.SideCalls; // must be 0

        NodeBase? n = new NodeBase { Val = 10 + m, Score = 20 };
        n?.Val += side.Step(5);
        n?.Score -= side.Step(2);
        n?.Score *= 2;
        n?.Val += 1;
        n?.Score += 1;
        n?.Name ??= side.NextTag("a");    // Name was null -> runs RHS
        n?.Name ??= side.NextTag("b");    // Name is now non-null -> short-circuits RHS!
        n?.Name += side.NextTag("c");
        n?.Data ??= new int[] { side.Step(3), 9 };
        n?.Data ??= new int[] { side.Step(99) }; // already non-null -> short-circuits!
        GC.Collect();

        return zeroSide * 100000
             + side.SideCalls * 1000
             + n!.Val * 10
             + n.Score
             + (n.Name?.Length ?? 0) * 3
             + (n.Data?[0] ?? 0);
    }

    // 3. Null-conditional array element assignment, compound, ??=, and IndexOutOfRangeException semantics
    public static int NullCondArraysAndExceptions(int x)
    {
        int m = x & 15;
        var side = new NodeBase();
        int[]? iaNull = null;
        string?[]? saNull = null;
        object?[]? oaNull = null;
        long[]? laNull = null;
        double[]? daNull = null;
        byte[]? baNull = null;

        iaNull?[side.Step(0)] = side.Step(1);
        iaNull?[side.Step(0)] += side.Step(2);
        saNull?[side.Step(0)] ??= side.NextTag("no");
        oaNull?[side.Step(0)] ??= side.NextTag("no");
        laNull?[side.Step(0)] += side.Step(3);
        daNull?[side.Step(0)] += side.Step(4);
        baNull?[side.Step(0)] += (byte)side.Step(5);
        int zeroSide = side.SideCalls; // must be 0

        int[] ia = new int[] { 5, 10, 15 };
        ia?[1] = 20 + m;
        ia?[2] += side.Step(3);

        long[] la = new long[] { 100L, 200L };
        la?[0] += 50L + m;

        double[] da = new double[] { 1.5, 2.5 };
        da?[1] += 3.5;

        byte[] ba = new byte[] { 4, 8 };
        ba?[0] += (byte)(3 + (m & 7));

        string?[] sa = new string?[] { "hi", null, "z" };
        sa?[0] ??= side.NextTag("no");    // non-null -> short-circuits!
        sa?[1] ??= side.NextTag("fill");  // null -> evaluates & assigns!
        sa?[2] += "!";
        GC.Collect();

        object?[] oa = new object?[] { "keep", null };
        oa?[0] ??= side.NextTag("no");    // non-null -> short-circuits!
        oa?[1] ??= side.NextTag("obj");   // null -> evaluates & assigns!
        GC.Collect();

        int oobSimple = 0;
        int beforeSimple = side.SideCalls;
        try { ia?[9] = side.Step(1); }
        catch (IndexOutOfRangeException) { oobSimple = 1; }
        int afterSimple = side.SideCalls - beforeSimple;

        int oobCompound = 0;
        int beforeCompound = side.SideCalls;
        try { ia?[9] += side.Step(1); }
        catch (IndexOutOfRangeException) { oobCompound = 1; }
        int afterCompound = side.SideCalls - beforeCompound;

        int oobStringCoalesce = 0;
        try { sa?[9] ??= side.NextTag("bad"); }
        catch (IndexOutOfRangeException) { oobStringCoalesce = 1; }

        return zeroSide * 1000000
             + side.SideCalls * 10000
             + ia![1] * 10 + ia[2]
             + (int)la![0]
             + (int)(da![1] * 2.0)
             + ba![0]
             + (sa![1]?.Length ?? 0) * 7
             + (sa[2]?.Length ?? 0) * 5
             + (oa![1] is string os ? os.Length : 0) * 3
             + oobSimple * 100 + afterSimple * 10
             + oobCompound * 200 + afterCompound * 20
             + oobStringCoalesce * 300;
    }

    // 4. Null-conditional indexer & event subscription
    public static int NullCondIndexerAndEvents(int x)
    {
        int m = x & 15;
        var side = new NodeBase();
        IPropTarget? tNull = null;
        tNull?[side.Step(0)] = side.Step(1);
        tNull?[side.Step(0)] += side.Step(2);
        int zeroSide = side.SideCalls;

        IPropTarget t = new PropTarget();
        t?[0] = 10 + m;
        t?[0] += side.Step(5);
        t?[1] = 20;
        int oob = 0;
        try { t?[9] = 1; } catch (IndexOutOfRangeException) { oob = 1; }

        int sum = 0;
        Action<int> h = v => sum += v;
        PartialEventHost? hostNull = null;
        hostNull?.Tick += h;
        hostNull?.Tick -= h;

        var host = new PartialEventHost();
        host?.Tick += h;
        host!.Fire(7 + m);
        host?.Tick -= h;
        host!.Fire(99);

        return zeroSide * 100000 + side.SideCalls * 1000 + t![0] * 10 + t[1] + oob * 50 + sum * 3 + host.AddCount + host.RemoveCount;
    }

    // 5. Partial constructors (base, derived :base/:this, struct)
    public static int PartialCtorHierarchyAndStruct(int x)
    {
        int m = x & 15;
        var d1 = new PartialDerived(m, 3);
        var d2 = new PartialDerived(m + 2);
        var s = new PartialStruct(m, 4);
        return d1.BaseVal * 100 + d1.Extra * 10 + d2.BaseVal + d2.Extra + s.A + s.B;
    }

    // 6. Partial events (instance, static, multicast, interface, null handler)
    public static int PartialEventsInstanceAndStatic(int x)
    {
        int m = x & 15;
        PartialEventHost.ClearStatic();
        var host = new PartialEventHost();
        int total = 0;
        Action<int> h1 = v => total += v;
        Action<int> h2 = v => total += v * 2 + m;
        IPartialEventHost iface = host;
        iface.Tick += h1;
        host.Tick += h2;
        host.Tick += null;
        host.Fire(5);
        iface.Tick -= h1;
        host.Tick -= null;
        host.Fire(3);

        int stat = 0;
        Action<int> hs = v => stat += v + 1;
        PartialEventHost.StaticTick += hs;
        PartialEventHost.FireStatic(4 + m);
        PartialEventHost.StaticTick -= hs;
        PartialEventHost.FireStatic(99);

        return total * 100 + stat * 10 + host.AddCount + host.RemoveCount;
    }

    // 7. Partial events with ref/in delegate and subscriber exception unwind
    public static int PartialEventsByRefAndException(int x)
    {
        int m = x & 15;
        var host = new PartialEventHost();
        RefDelta d1 = (ref acc, in step) => acc += step;
        RefDelta d2 = (ref acc, in step) => acc += step * 3 + m;
        host.Delta += d1;
        host.Delta += d2;
        int acc = 10;
        int st = 4;
        host.FireDelta(ref acc, in st);

        int caught = 0;
        RefDelta dThrow = (ref a, in s) => { a += s; throw new InvalidOperationException(); };
        RefDelta dAfter = (ref a, in s) => a += 999;
        var host2 = new PartialEventHost();
        host2.Delta += dThrow;
        host2.Delta += dAfter;
        int acc2 = 5;
        int st2 = 6;
        try { host2.FireDelta(ref acc2, in st2); }
        catch (InvalidOperationException) { caught = 1; }

        return acc * 100 + acc2 * 10 + caught * 5 + host.AddCount;
    }

    // 8. Simple lambda parameter modifiers: int, uint, byte, sbyte, short, ushort, char, bool, nint, nuint
    public static int LambdaModifiersIntAndNarrow(int x)
    {
        int m = x & 15;
        TryMapInt parse = (val, out res) => { res = val * 3 + m; return val >= 0; };
        bool ok = parse(m + 1, out int mapped);

        ModInt mi = (scoped ref a, in s, out b, ref readonly cap) =>
        {
            b = a;
            int nxt = a + s;
            a = nxt > cap ? cap : nxt;
        };
        int iv = 4, is_ = 10, icap = 9 + m;
        mi(ref iv, in is_, out int ibef, in icap);

        ModUInt mu = (ref a, in s, out b) => { b = a; a += s; };
        uint uv = 7u, us = 5u;
        mu(ref uv, in us, out uint ubef);

        ModByte mby = (ref a, in s, out b) => { b = a; a = (byte)(a + s); };
        byte byv = 10, bys = 6;
        mby(ref byv, in bys, out byte bybef);

        ModSByte msb = (ref a, in s, out b) => { b = a; a = (sbyte)(a - s); };
        sbyte sbv = 12, sbs = 5;
        msb(ref sbv, in sbs, out sbyte sbbef);

        ModShort msh = (ref a, in s, out b) => { b = a; a = (short)(a + s); };
        short shv = 20, shs = 7;
        msh(ref shv, in shs, out short shbef);

        ModUShort mush = (ref a, in s, out b) => { b = a; a = (ushort)(a + s); };
        ushort ushv = 30, ushs = 8;
        mush(ref ushv, in ushs, out ushort ushbef);

        ModChar mch = (ref a, in s, out b) => { b = a; a = (char)(a + (s - '0')); };
        char chv = 'A', chs = '2';
        mch(ref chv, in chs, out char chbef);

        ModBool mbo = (ref a, in flip, out b) => { b = a; if (flip) a = !a; };
        bool bov = (m & 1) == 0, bof = true;
        mbo(ref bov, in bof, out bool bobef);

        ModNInt mni = (ref a, in s, out b) => { b = a; a += s; };
        nint niv = 11, nis = 4;
        mni(ref niv, in nis, out nint nibef);

        ModNUInt mnui = (ref a, in s, out b) => { b = a; a += s; };
        nuint nuiv = 13, nuis = 6;
        mnui(ref nuiv, in nuis, out nuint nuibef);

        return (ok ? 10000 : 0) + mapped * 10 + iv + ibef
             + (int)(uv + ubef) + byv + bybef + sbv + sbbef
             + shv + shbef + ushv + ushbef + (chv - 'A') + (chbef - 'A')
             + (bov ? 1 : 0) + (bobef ? 2 : 0)
             + (int)(niv + nibef) + (int)(nuiv + nuibef);
    }

    // 9. Simple lambda parameter modifiers: long, ulong, double, float
    public static int LambdaModifiersWideAndFloat(int x)
    {
        int m = x & 15;
        ModLong ml = (ref a, in s, out b) => { b = a; a += s * 2L + m; };
        long lv = 100L, ls = 15L;
        ml(ref lv, in ls, out long lbef);

        ModULong mul = (ref a, in s, out b) => { b = a; a += s + 3UL; };
        ulong ulv = 50UL, uls = 7UL;
        mul(ref ulv, in uls, out ulong ulbef);

        ModDouble md = (scoped ref a, in s, out b) => { b = a; a += s + m * 0.5; };
        double dv = 2.5, ds = 1.5;
        md(ref dv, in ds, out double dbef);

        ModFloat mf = (ref a, ref readonly s, out b) => { b = a; a += s * 2.0f; };
        float fv = 3.25f, fs = 1.25f;
        mf(ref fv, in fs, out float fbef);

        return (int)(lv - lbef) * 100
             + (int)(ulv - ulbef) * 10
             + (int)((dv + dbef) * 2.0)
             + (int)((fv + fbef) * 4.0f);
    }

    // 10. Simple lambda parameter modifiers: struct, string, object + GC.Collect
    public static int LambdaModifiersStructAndRef(int x)
    {
        int m = x & 15;
        ModStruct ms = (ref p, in d, out sum) =>
        {
            p.X += d.X + m;
            p.Y += d.Y;
            sum = p.X + p.Y;
        };
        var p = new Point2(2, 3);
        var d = new Point2(4, 5);
        ms(ref p, in d, out int psum);

        string suffix = (m & 1) == 0 ? "!" : "??";
        ModString mstr = (in src, ref acc, out result) =>
        {
            acc = acc + src;
            result = acc + suffix;
            return result.Length > 0;
        };
        string acc = "seed";
        string srcVal = "in";
        GC.Collect();
        bool sok = mstr(in srcVal, ref acc, out string sres);
        GC.Collect();

        ModObject mobj = (scoped ref slot, in tag, out prev) =>
        {
            prev = slot;
            slot = tag;
            return prev != null;
        };
        object oslot = "old";
        object otag = "newer";
        bool ook = mobj(ref oslot, in otag, out object oprev);
        GC.Collect();

        return psum * 1000
             + (sok ? 100 : 0) + acc.Length * 10 + sres.Length
             + (ook ? 50 : 0)
             + (oslot is string ns ? ns.Length : 0) * 3
             + (oprev is string ps ? ps.Length : 0);
    }

    // 11. Simple lambda parameter modifiers: ReadOnlySpan<int>, multicast ref/out, exception unwind
    public static int LambdaModifiersSpanMulticastAndThrow(int x)
    {
        int m = x & 15;
        ModSpan ms = (span, out total) =>
        {
            int s = 0;
            for (int i = 0; i < span.Length; i++) s += span[i];
            total = s;
            return span.Length > 0;
        };
        int[] arr = new int[] { 1, 2, m };
        bool spanOk = ms(arr, out int spanTotal);

        ModInt c1 = (scoped ref a, in s, out b, ref readonly cap) => { b = a; a += s; };
        ModInt c2 = (scoped ref a, in s, out b, ref readonly cap) => { b = a; a = a * 2 > cap ? cap : a * 2; };
        ModInt combined = c1 + c2;
        int cv = 3, cs = 4, ccap = 100;
        combined(ref cv, in cs, out int cbef, in ccap);

        ModInt throwing = (scoped ref a, in s, out b, ref readonly cap) =>
        {
            b = a;
            a += s;
            throw new InvalidOperationException();
        };
        int tv = 8, ts = 5, tbef = -1, caught = 0;
        try { throwing(ref tv, in ts, out tbef, in ccap); }
        catch (InvalidOperationException) { caught = 1; }

        return (spanOk ? 10000 : 0) + spanTotal * 100 + cv * 10 + cbef + caught * 50 + tv + tbef;
    }

    // 12. Unbound generic nameof(...)
    public static int UnboundNameofAll(int x)
    {
        int acc = 0;
        if (ConstListName == "List") acc += 1;
        if (ConstDictName == "Dictionary") acc += 2;
        if (nameof(ReadOnlySpan<>) == "ReadOnlySpan") acc += 4;
        if (nameof(Span<>) == "Span") acc += 8;
        if (nameof(Func<,,>) == "Func") acc += 16;
        if (nameof(Action<,>) == "Action") acc += 32;
        if (nameof(ValueTuple<,,>) == "ValueTuple") acc += 64;
        if (nameof(Nullable<>) == "Nullable") acc += 128;
        if (nameof(LocalBox<>) == "LocalBox") acc += 256;
        if (nameof(LocalMap<,>) == "LocalMap") acc += 512;
        if (nameof(LocalBox<>.InnerSlot<>) == "InnerSlot") acc += 1024;
        string pick = (x & 1) == 0 ? nameof(LocalBox<>) : nameof(LocalMap<,>);
        int sw = pick switch
        {
            nameof(LocalBox<>) => 10,
            nameof(LocalMap<,>) => 20,
            _ => 0,
        };
        return acc + DefaultNameLen() + sw;
    }

    // Group 5 helpers
    private static int SumInts(params ReadOnlySpan<int> items)
    {
        int s = items.Length * 100;
        for (int i = 0; i < items.Length; i++) s += items[i];
        return s;
    }

    private static int PickOverload(params ReadOnlySpan<int> items) => 10 + items.Length;
    private static int PickOverload(params int[] items) => 99 + items.Length;

    private static int SumLongs(params ReadOnlySpan<long> items) { long s = items.Length * 10L; for (int i = 0; i < items.Length; i++) s += items[i]; return (int)s; }
    private static int SumULongs(params ReadOnlySpan<ulong> items) { ulong s = (ulong)items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return (int)s; }
    private static int SumBytes(params ReadOnlySpan<byte> items) { int s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return s; }
    private static int SumSBytes(params ReadOnlySpan<sbyte> items) { int s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return s; }
    private static int SumShorts(params ReadOnlySpan<short> items) { int s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return s; }
    private static int SumUShorts(params ReadOnlySpan<ushort> items) { int s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return s; }
    private static int SumUInts(params ReadOnlySpan<uint> items) { uint s = (uint)items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return (int)s; }
    private static int SumChars(params ReadOnlySpan<char> items) { int s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i] - 'A'; return s; }
    private static int SumDoubles(params ReadOnlySpan<double> items) { double s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return (int)(s * 2.0); }
    private static int SumFloats(params ReadOnlySpan<float> items) { float s = items.Length; for (int i = 0; i < items.Length; i++) s += items[i]; return (int)(s * 2.0f); }
    private static int CountBools(params ReadOnlySpan<bool> items) { int s = items.Length * 10; for (int i = 0; i < items.Length; i++) if (items[i]) s++; return s; }

    private static int JoinLens(params ReadOnlySpan<string?> items)
    {
        GC.Collect();
        int s = items.Length * 10;
        for (int i = 0; i < items.Length; i++) s += items[i] == null ? 0 : items[i]!.Length;
        return s;
    }

    private static int CountObjects(params ReadOnlySpan<object?> items)
    {
        GC.Collect();
        int s = items.Length * 10;
        for (int i = 0; i < items.Length; i++)
        {
            if (items[i] is string st) s += st.Length;
            else if (items[i] is int iv) s += iv;
        }
        return s;
    }

    private static int BumpInts(params Span<int> items)
    {
        int s = 0;
        for (int i = 0; i < items.Length; i++) { items[i] += 1; s += items[i]; }
        return s;
    }

    private static int BumpDoubles(params Span<double> items)
    {
        double s = 0;
        for (int i = 0; i < items.Length; i++) { items[i] += 0.5; s += items[i]; }
        return (int)(s * 2.0);
    }

    private static int BumpBytes(params Span<byte> items)
    {
        int s = 0;
        for (int i = 0; i < items.Length; i++) { items[i] = (byte)(items[i] + 2); s += items[i]; }
        return s;
    }

    private static int GenericSpanLen<T>(params ReadOnlySpan<T> items) => items.Length;

    // 13. params ReadOnlySpan<int>: 0, 1, 3 const, 4 runtime, 6 runtime, array, spread, overload priority
    public static int ParamsSpanIntFull(int x)
    {
        int v = x & 15;
        int r0 = SumInts();
        int r1 = SumInts(v);
        int r3 = SumInts(10, 20, 30);
        int r4 = SumInts(v, v + 1, v + 2, v + 3);
        int r6 = SumInts(1, v, 3, v + 2, 5, v + 4);
        int[] arr = new int[] { 4, 5 };
        int rArr = SumInts(arr);
        int rSpread = SumInts([.. arr, v]);
        int rOver = PickOverload(1, 2);
        return r0 + r1 + r3 + r4 + r6 + rArr + rSpread + rOver;
    }

    // 14. params ReadOnlySpan<T> runtime InlineArray + 0-arg + 1-arg across all primitives
    public static int ParamsSpanPrimitivesRuntime(int x)
    {
        int v = x & 7;
        long lv = v + 10L;
        ulong ulv = (ulong)(v + 2);
        byte bv = (byte)(v + 1);
        sbyte sbv = (sbyte)(v - 2);
        short shv = (short)(v + 3);
        ushort ushv = (ushort)(v + 4);
        uint uiv = (uint)(v + 5);
        char chv = (char)('A' + v);
        double dv = v + 0.5;
        float fv = v + 0.5f;
        bool fl = (v & 1) != 0;

        int acc = 0;
        acc += SumLongs() + SumLongs(lv) + SumLongs(10L, lv, 30L);
        acc += SumULongs() + SumULongs(ulv) + SumULongs(1UL, ulv);
        acc += SumBytes() + SumBytes(bv) + SumBytes(1, bv, 5);
        acc += SumSBytes() + SumSBytes(sbv) + SumSBytes(-1, sbv, 2);
        acc += SumShorts() + SumShorts(shv) + SumShorts(2, shv);
        acc += SumUShorts() + SumUShorts(ushv) + SumUShorts(3, ushv);
        acc += SumUInts() + SumUInts(uiv) + SumUInts(4u, uiv);
        acc += SumChars() + SumChars(chv) + SumChars('A', chv);
        acc += SumDoubles() + SumDoubles(dv) + SumDoubles(1.5, dv, 2.0);
        acc += SumFloats() + SumFloats(fv) + SumFloats(1.5f, fv);
        acc += CountBools() + CountBools(fl) + CountBools(fl, true, false);
        return acc;
    }

    // 15. params ReadOnlySpan<T> all-constant RuntimeHelpers.CreateSpan<T> across primitives
    public static int ParamsSpanPrimitivesConst(int x)
    {
        int m = x & 7;
        int acc = SumInts(2, 4, 6);
        acc += SumLongs(10L, 20L, 30L);
        acc += SumULongs(5UL, 15UL);
        acc += SumBytes(1, 2, 3, 4);
        acc += SumSBytes(-2, 3, 5);
        acc += SumShorts(10, -4, 6);
        acc += SumUShorts(7, 8);
        acc += SumUInts(3u, 6u, 9u);
        acc += SumChars('A', 'C', 'E');
        acc += SumDoubles(1.5, 2.5, 3.0);
        acc += SumFloats(1.5f, 2.5f);
        acc += CountBools(true, false, true, true);
        return acc + m;
    }

    // 16. params ReadOnlySpan<string> and params ReadOnlySpan<object> + GC.Collect + covariance
    public static int ParamsSpanRefsAndGC(int x)
    {
        string? s = (x & 1) == 0 ? "abcd" : null;
        string s1 = "xy";
        object o1 = "hi";
        int r0 = JoinLens();
        int r1 = JoinLens(s1);
        int r3 = JoinLens("a", s, "ccc");

        int o0 = CountObjects();
        int oSingle = CountObjects(o1);
        int o3 = CountObjects("hi", x & 15, s);

        string[] sa = new string[] { "aa", "bbb" };
        int sArr = JoinLens(sa);
        object[] oa = new object[] { "aa", "bbb", 7 };
        int oArr = CountObjects(oa);

        return r0 + r1 + r3 * 10 + sArr + o0 + oSingle + o3 + oArr;
    }

    // 17. params Span<T> writable (0, 1, InlineArrayAsSpan, array mutation) & generic params ReadOnlySpan<T>
    public static int ParamsSpanWritableAndGeneric(int x)
    {
        int v = x & 15;
        int w0 = BumpInts();
        int one = v;
        int w1 = BumpInts(one); // passes temp copy of one
        int w2 = BumpInts(v, v + 1);
        int[] buf = new int[] { 10, 20 };
        int wArr = BumpInts(buf); // mutates buf in place -> 11, 21

        double dv = v + 1.0;
        int wd = BumpDoubles(dv, 2.5);
        byte bv = (byte)(v + 3);
        int wb = BumpBytes(bv, 4);

        int gen = GenericSpanLen<int>()
                + GenericSpanLen(v)
                + GenericSpanLen(1, 2, 3)
                + GenericSpanLen(v, v + 1, v + 2, v + 3);

        return w0 + w1 * 10 + w2 + wArr + buf[0] + buf[1] + wd + wb + gen * 100;
    }
}
