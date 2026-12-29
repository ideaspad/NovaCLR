using System;
using System.Runtime.CompilerServices;
using System.Threading;

// ============================================================================
// Group 1: C# 14 user-defined compound assignment operators
// ============================================================================
public struct CounterStruct
{
    public int Value;
    public int Ops;
    public CounterStruct(int v) { Value = v; Ops = 0; }
    public void operator +=(int delta) { Value += delta; Ops++; }
    public void operator -=(int delta) { Value -= delta; Ops++; }
    public void operator *=(int factor) { Value *= factor; Ops++; }
    public void operator ++() { Value += 1; Ops++; }
    public void operator --() { Value -= 1; Ops++; }
}

public struct BitMaskStruct
{
    public int Bits;
    public int Ops;
    public BitMaskStruct(int b) { Bits = b; Ops = 0; }
    public void operator |=(int m) { Bits |= m; Ops++; }
    public void operator &=(int m) { Bits &= m; Ops++; }
    public void operator ^=(int m) { Bits ^= m; Ops++; }
    public void operator <<=(int s) { Bits <<= s; Ops++; }
    public void operator >>=(int s) { Bits >>= s; Ops++; }
    public void operator /=(int d) { Bits /= d; Ops++; }
    public void operator %=(int d) { Bits %= d; Ops++; }
}

public sealed class CounterClass
{
    public int Value;
    public int Ops;
    public CounterClass(int v) { Value = v; Ops = 0; }
    public void operator +=(int delta) { Value += delta; Ops++; }
    public void operator -=(int delta) { Value -= delta; Ops++; }
    public void operator *=(int factor) { Value *= factor; Ops++; }
    public void operator ++() { Value += 1; Ops++; }
    public void operator --() { Value -= 1; Ops++; }
}

public sealed class CounterHolder
{
    public CounterStruct Counter;
    public CounterHolder(int v) { Counter = new CounterStruct(v); }
}

// ============================================================================
// Group 2: C# 14 first-class Span<T>/ReadOnlySpan<T> conversions & extensions
// ============================================================================
public static class SpanExt14Next
{
    extension(ReadOnlySpan<int> s)
    {
        public int WeightedSum()
        {
            int acc = 0;
            for (int i = 0; i < s.Length; i++) acc += s[i] * (i + 1);
            return acc;
        }
        public int FirstOrZero => s.Length > 0 ? s[0] : 0;
    }

    extension(Span<int> s)
    {
        public void AddAll(int delta)
        {
            for (int i = 0; i < s.Length; i++) s[i] += delta;
        }
    }

    extension(ReadOnlySpan<char> s)
    {
        public int CountLetter(char c)
        {
            int n = 0;
            for (int i = 0; i < s.Length; i++) if (s[i] == c) n++;
            return n;
        }
        public int CharLenProp => s.Length;
    }

    extension(Span<byte> s)
    {
        public void XorAll(byte mask)
        {
            for (int i = 0; i < s.Length; i++) s[i] ^= mask;
        }
    }

    extension(ReadOnlySpan<byte> s)
    {
        public int ByteChecksum()
        {
            int acc = 0;
            for (int i = 0; i < s.Length; i++) acc += s[i] * (i + 1);
            return acc;
        }
    }

    extension(ReadOnlySpan<float> s)
    {
        public int FloatSumInt()
        {
            float acc = 0f;
            for (int i = 0; i < s.Length; i++) acc += s[i];
            return (int)acc;
        }
    }

    public static int ClassicRoIntSum(this ReadOnlySpan<int> s)
    {
        int acc = 0;
        for (int i = 0; i < s.Length; i++) acc += s[i];
        return acc;
    }

    public static int ClassicGenericLen<T>(this ReadOnlySpan<T> s) => s.Length;
    public static int OverloadPick(this ReadOnlySpan<int> s) => 10 + s.Length;
    public static int OverloadPick(this Span<int> s) => 20 + s.Length;
}

// ============================================================================
// Group 3: ref struct implementing interfaces + where T : allows ref struct
// ============================================================================
public interface IMeasurable
{
    int Measure();
    int Add(int delta);
}

public ref struct RefCounter : IMeasurable, IDisposable
{
    private Span<int> _buf;
    private int _bias;
    public RefCounter(Span<int> buf, int bias) { _buf = buf; _bias = bias; }
    public int Measure()
    {
        int s = _bias;
        for (int i = 0; i < _buf.Length; i++) s += _buf[i];
        return s;
    }
    public int Add(int delta)
    {
        if (_buf.Length > 0) _buf[0] += delta;
        _bias += delta;
        return Measure();
    }
    public void Dispose()
    {
        if (_buf.Length > 0) _buf[0] += 100;
    }
}

public ref struct OuterRef : IMeasurable, IDisposable
{
    private RefCounter _inner;
    private ReadOnlySpan<char> _label;
    public OuterRef(Span<int> buf, int bias, ReadOnlySpan<char> label)
    {
        _inner = new RefCounter(buf, bias);
        _label = label;
    }
    public int Measure() => _inner.Measure() + _label.Length;
    public int Add(int delta) => _inner.Add(delta) + _label.Length;
    public void Dispose() => _inner.Dispose();
}

public struct NormalMeasurable : IMeasurable, IDisposable
{
    public int V;
    public NormalMeasurable(int v) { V = v; }
    public int Measure() => V;
    public int Add(int delta) { V += delta; return V; }
    public void Dispose() { V += 50; }
}

public sealed class ClassMeasurable : IMeasurable, IDisposable
{
    public int V;
    public ClassMeasurable(int v) { V = v; }
    public int Measure() => V;
    public int Add(int delta) { V += delta; return V; }
    public void Dispose() { V += 70; }
}

// ============================================================================
// Group 4: User-defined [InlineArray(N)] structs (non-generic & generic)
// ============================================================================
[InlineArray(4)]
public struct IntBuf4 { private int _e0; }

[InlineArray(4)]
public struct StrBuf4 { private string? _e0; }

[InlineArray(3)]
public struct ObjBuf3 { private object? _e0; }

[InlineArray(4)]
public struct ByteBuf4 { private byte _e0; }

[InlineArray(4)]
public struct CharBuf4 { private char _e0; }

[InlineArray(4)]
public struct BoolBuf4 { private bool _e0; }

[InlineArray(3)]
public struct FloatBuf3 { private float _e0; }

[InlineArray(3)]
public struct GenBuf3<T> { private T _e0; }

public sealed class TrackedObj
{
    public int Tag;
    public TrackedObj(int t) { Tag = t; }
}

// ============================================================================
// Main Matrix (14 methods covering all 5 feature groups)
// ============================================================================
public static class CSharp14NextMatrix
{
    // --- Group 1 ---
    public static int G1_CompoundStructBasic(int x)
    {
        int m = x & 15;
        var c = new CounterStruct(10 + m);
        c += 5;
        c -= 2;
        c *= 3;
        var postInc = c;
        c++;
        var preInc = ++c;
        var postDec = c;
        c--;
        var preDec = --c;
        return c.Value * 1000 + c.Ops * 100 + (preInc.Value - postInc.Value) * 10 + (postDec.Value - preDec.Value);
    }

    public static int G1_CompoundClassAndNullCond(int x)
    {
        int m = x & 15;
        var c = new CounterClass(7 + m);
        c += 4;
        c -= 1;
        c *= 2;
        c++;
        --c;
        CounterClass? absent = null;
        absent?.Value += 99;
        CounterClass? present = c;
        present?.Value += 3;
        return c.Value * 100 + c.Ops;
    }

    private static void ApplyRef(ref CounterStruct c, int d)
    {
        c += d;
        c--;
    }

    public static int G1_CompoundFieldArrayRef(int x)
    {
        int m = x & 15;
        var holder = new CounterHolder(5 + m);
        holder.Counter += 4;
        ++holder.Counter;
        var arr = new CounterStruct[2];
        arr[0] = new CounterStruct(3 + m);
        arr[1] = new CounterStruct(8 + m);
        arr[0] += 6;
        arr[0] *= 2;
        arr[1] -= 3;
        arr[1]++;
        ApplyRef(ref arr[1], 5);
        return holder.Counter.Value * 1000 + arr[0].Value * 10 + arr[1].Value + arr[1].Ops;
    }

    public static int G1_CompoundBitwiseShift(int x)
    {
        int m = (x & 7) + 1;
        var b = new BitMaskStruct(0x15 + m);
        b |= 0x22;
        b &= 0x3F;
        b ^= 0x05;
        b <<= 2;
        b >>= 1;
        b /= 3;
        b %= 17;
        return b.Bits * 100 + b.Ops;
    }

    // --- Group 2 ---
    public static int G2_ExtensionBlockSpanReceivers(int x)
    {
        int m = x & 15;
        int[] arr = new int[] { 2 + m, 4, 6 };
        int w1 = arr.WeightedSum();
        int f1 = arr.FirstOrZero;
        arr.AddAll(3);
        int w2 = arr.WeightedSum();
        Span<int> sp = arr;
        int w3 = sp.WeightedSum();
        string txt = (m & 1) == 0 ? "abacaba" : "bbb";
        int cnt = txt.CountLetter('a');
        int clen = txt.CharLenProp;
        return w1 + f1 * 10 + w2 + w3 + cnt * 100 + clen * 10;
    }

    public static int G2_ClassicSpanExtensionsAndInference(int x)
    {
        int m = x & 15;
        int[] ia = new int[] { 1 + m, 2, 3 };
        long[] la = new long[] { 10L, 20L };
        double[] da = new double[] { 1.5, 2.5, 3.5, 4.5 };
        Span<int> sp = ia;
        ReadOnlySpan<int> ro = ia;
        int c1 = ia.ClassicRoIntSum();
        int g1 = ia.ClassicGenericLen();
        int g2 = la.ClassicGenericLen();
        int g3 = da.ClassicGenericLen();
        int g4 = "hello".ClassicGenericLen<char>();
        int p1 = sp.OverloadPick();
        int p2 = ro.OverloadPick();
        int p3 = ia.OverloadPick();
        return c1 + g1 * 10 + g2 * 100 + g3 * 1000 + g4 * 10000 + p1 + p2 + p3;
    }

    public static int G2_ByteAndFloatSpanExtensions(int x)
    {
        int m = x & 15;
        byte[] ba = new byte[] { (byte)(1 + m), 2, 3, 4 };
        int c1 = ba.ByteChecksum();
        ba.XorAll(0x0F);
        int c2 = ba.ByteChecksum();
        float[] fa = new float[] { 1.0f + m, 2.5f, 3.5f };
        int fs = fa.FloatSumInt();
        return c1 + c2 + fs * 100;
    }

    // --- Group 3 ---
    public static int G3_RefStructDirectAndUsing(int x)
    {
        int m = x & 15;
        int[] backing = new int[] { 1 + m, 2, 3 };
        int during;
        using (var rc = new RefCounter(backing, 5))
        {
            during = rc.Measure() + rc.Add(4);
        }
        int unwound = 0;
        try
        {
            using var rc2 = new RefCounter(backing, 1);
            rc2.Add(2);
            throw new InvalidOperationException("unwind");
        }
        catch (InvalidOperationException)
        {
            unwound = backing[0];
        }
        return during * 100 + unwound;
    }

    private static int EvalAllowsRef<T>(T item, int delta) where T : IMeasurable, allows ref struct
    {
        return item.Measure() * 10 + item.Add(delta);
    }

    public static int G3_AllowsRefStructGeneric(int x)
    {
        int m = x & 15;
        int[] backing = new int[] { 3 + m, 4 };
        var rc = new RefCounter(backing, 2);
        int r1 = EvalAllowsRef(rc, 5);
        var nm = new NormalMeasurable(10 + m);
        int r2 = EvalAllowsRef(nm, 3);
        var cm = new ClassMeasurable(20 + m);
        int r3 = EvalAllowsRef(cm, 7);
        return r1 + r2 * 100 + r3 * 1000 + backing[0];
    }

    private static int UseAndMeasure<T>(T item) where T : IMeasurable, IDisposable, allows ref struct
    {
        int v;
        using (item)
        {
            v = item.Measure() + item.Add(2);
        }
        return v;
    }

    public static int G3_AllowsRefStructUsingAndNested(int x)
    {
        int m = x & 15;
        int[] backing = new int[] { 2 + m, 5 };
        string s = "tag" + m;
        var outer = new OuterRef(backing, 3, s.AsSpan());
        GC.Collect();
        int r1 = UseAndMeasure(outer);
        int r2 = UseAndMeasure(new NormalMeasurable(10 + m));
        var cm = new ClassMeasurable(20 + m);
        int r3 = UseAndMeasure(cm);
        return r1 + r2 * 10 + r3 * 100 + backing[0] + cm.V;
    }

    // --- Group 4 ---
    public static int G4_InlineArrayIntOps(int x)
    {
        int m = x & 15;
        IntBuf4 buf = default;
        for (int i = 0; i < 4; i++) buf[i] = m + i * 3;
        int sum = 0;
        foreach (int v in buf) sum += v;
        ReadOnlySpan<int> slice = buf[1..3];
        Span<int> full = buf;
        full[0] += 10;
        int oob = 0;
        try
        {
            int k = 4;
            oob = buf[k];
        }
        catch (IndexOutOfRangeException)
        {
            oob = 7;
        }
        return sum * 1000 + slice[0] * 100 + slice[1] * 10 + buf[0] + oob;
    }

    // End the producer frame before either collection. A JIT may extend
    // the lifetime of temporary references past a source-level null store.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference StoreTrackedObject(ref ObjBuf3 objs, int tag)
    {
        var item = new TrackedObj(tag);
        objs[1] = item;
        return new WeakReference(item);
    }

    private static WeakReference AllocateClearedObjBuf(int m, out int survivedTag)
    {
        ObjBuf3 objs = default;
        var t0 = new TrackedObj(10 + m);
        objs[0] = t0;
        var wr = StoreTrackedObject(ref objs, 20 + m);
        objs[2] = null;
        GC.Collect();
        int aliveBefore = wr.IsAlive ? 1 : 0;
        objs[1] = null;
        GC.Collect();
        int aliveAfter = wr.IsAlive ? 1 : 0;
        survivedTag = ((TrackedObj)objs[0]!).Tag * 100 + aliveBefore * 10 + aliveAfter;
        return wr;
    }

    public static int G4_InlineArrayStringAndObjectGC(int x)
    {
        int m = x & 15;
        StrBuf4 buf = default;
        buf[0] = "a" + m;
        buf[1] = "bb";
        buf[2] = null;
        buf[3] = "cccc";
        GC.Collect();
        int total = 0;
        foreach (string? s in buf) total += s == null ? 0 : s.Length;
        ReadOnlySpan<string?> sp = buf;
        GC.Collect();
        int objScore;
        _ = AllocateClearedObjBuf(m, out objScore);
        return total * 1000 + (sp[0]?.Length ?? 0) * 100 + (buf[3]?.Length ?? 0) * 10 + (objScore % 1000);
    }

    private static int MutateByVal(IntBuf4 copy)
    {
        copy[0] = 999;
        return copy[0];
    }

    private static void MutateByRef(ref IntBuf4 target, int v)
    {
        target[1] = v;
    }

    public static int G4_InlineArrayGenericAndValueCopy(int x)
    {
        int m = x & 15;
        GenBuf3<int> gi = default;
        gi[0] = 1 + m; gi[1] = 2; gi[2] = 3;
        GenBuf3<int> giCopy = gi;
        giCopy[0] = 77;

        GenBuf3<long> gl = default;
        gl[0] = 100L + m; gl[1] = 200L; gl[2] = 300L;
        long lsum = 0;
        foreach (long v in gl) lsum += v;

        GenBuf3<double> gd = default;
        gd[0] = 1.5 + m; gd[1] = 2.5; gd[2] = 3.0;
        double dsum = 0;
        foreach (double v in gd) dsum += v;

        GenBuf3<string?> gs = default;
        gs[0] = "x"; gs[1] = "yy" + m; gs[2] = "zzz";
        GC.Collect();
        int slen = 0;
        foreach (string? s in gs) slen += s?.Length ?? 0;

        IntBuf4 ib = default;
        ib[0] = 5 + m; ib[1] = 6;
        int mv = MutateByVal(ib);
        MutateByRef(ref ib, 42);
        return gi[0] * 10000 + giCopy[0] * 100 + (int)(lsum / 100) + (int)dsum + slen * 10 + ib[0] + ib[1] + (mv == 999 ? 1 : 0);
    }

    public static int G4_InlineArrayByteCharBoolFloat(int x)
    {
        int m = x & 7;
        ByteBuf4 bb = default;
        bb[0] = (byte)(1 + m); bb[1] = 2; bb[2] = 3; bb[3] = 4;
        Span<byte> bsp = bb;
        bsp[0] += 5;
        int bsum = 0;
        foreach (byte b in bb) bsum += b;

        CharBuf4 cb = default;
        cb[0] = 'A'; cb[1] = 'B'; cb[2] = 'C'; cb[3] = (char)('D' + m);
        ReadOnlySpan<char> csp = cb;
        int csum = csp[0] + csp[3];

        BoolBuf4 flags = default;
        flags[0] = true; flags[1] = (m & 1) == 0; flags[2] = false; flags[3] = true;
        int bcnt = 0;
        foreach (bool f in flags) if (f) bcnt++;

        FloatBuf3 fb = default;
        fb[0] = 1.5f + m; fb[1] = 2.5f; fb[2] = 4.0f;
        int fsum = 0;
        foreach (float f in fb) fsum += (int)(f * 2.0f);

        return bsum * 1000 + csum + bcnt * 10 + fsum;
    }

    // --- Group 5 ---
    public static int G5_LockStatementAndReentrancy(int x)
    {
        int m = x & 15;
        var lk = new Lock();
        int acc = m;
        int h0 = lk.IsHeldByCurrentThread ? 1 : 0;
        int h1 = 0, h2 = 0, h3 = 0;
        lock (lk)
        {
            h1 = lk.IsHeldByCurrentThread ? 1 : 0;
            acc += 10;
            lock (lk)
            {
                h2 = lk.IsHeldByCurrentThread ? 1 : 0;
                acc += 20;
            }
            h3 = lk.IsHeldByCurrentThread ? 1 : 0;
        }
        int h4 = lk.IsHeldByCurrentThread ? 1 : 0;
        int h5 = 0;
        try
        {
            lock (lk)
            {
                acc += 5;
                throw new InvalidOperationException("lock-unwind");
            }
        }
        catch (InvalidOperationException)
        {
            h5 = lk.IsHeldByCurrentThread ? 1 : 0;
        }
        return acc * 100 + h0 * 32 + h1 * 16 + h2 * 8 + h3 * 4 + h4 * 2 + h5;
    }

    public static int G5_LockScopeAndTryEnter(int x)
    {
        int m = x & 15;
        var lk = new Lock();
        // default(Lock.Scope).Dispose() is a no-op
        Lock.Scope empty = default;
        empty.Dispose();

        // Explicit EnterScope + double-Dispose idempotent
        var scope = lk.EnterScope();
        int heldInScope = lk.IsHeldByCurrentThread ? 1 : 0;
        scope.Dispose();
        int heldAfterFirst = lk.IsHeldByCurrentThread ? 1 : 0;
        scope.Dispose();
        int heldAfterSecond = lk.IsHeldByCurrentThread ? 1 : 0;

        // Enter / TryEnter / TryEnter(int) / TryEnter(TimeSpan) / Exit
        int t1 = lk.TryEnter() ? 1 : 0;
        int t2 = lk.TryEnter(0) ? 1 : 0;
        int t3 = lk.TryEnter(-1) ? 1 : 0;
        int t4 = lk.TryEnter(TimeSpan.Zero) ? 1 : 0;
#if BARE_LOCK
        // No runtime DLLs are supplied to this host. Keep the same infinite
        // timeout and TryEnter(TimeSpan) overload without calling the factory.
        int t5 = lk.TryEnter(new TimeSpan(-TimeSpan.TicksPerMillisecond)) ? 1 : 0;
#else
        int t5 = lk.TryEnter(TimeSpan.FromMilliseconds(-1)) ? 1 : 0;
#endif
        lk.Enter();
        for (int i = 0; i < 6; i++) lk.Exit();
        int heldEnd = lk.IsHeldByCurrentThread ? 1 : 0;

        return m * 1000 + heldInScope * 100 + heldAfterFirst * 50 + heldAfterSecond * 25 +
               t1 * 16 + t2 * 8 + t3 * 4 + t4 * 2 + t5 + heldEnd * 500;
    }

    public static int G5_LockExceptionParity(int x)
    {
        int m = x & 7;
        var lk = new Lock();
        int score = m;

        // 1. Exit when not held -> SynchronizationLockException with exact CoreLib SR message
        try
        {
            lk.Exit();
        }
        catch (SynchronizationLockException ex)
        {
            score += ex.Message == "The calling thread does not hold the lock." ? 10 : 1;
        }

        // 2. Scope.Dispose after manual Exit -> SynchronizationLockException
        var sc = lk.EnterScope();
        lk.Exit();
        try
        {
            sc.Dispose();
        }
        catch (SynchronizationLockException ex)
        {
            score += ex.Message == "The calling thread does not hold the lock." ? 100 : 10;
        }

        // 3. TryEnter(-2) -> ArgumentOutOfRangeException with paramName millisecondsTimeout
        try
        {
            lk.TryEnter(-2);
        }
        catch (ArgumentOutOfRangeException ex)
        {
            bool ok = ex.ParamName == "millisecondsTimeout" &&
                      ex.Message.Contains("'-2'") && ex.Message.Contains("'-1'");
            score += ok ? 1000 : 200;
        }

        // 4. TryEnter(TimeSpan.FromMilliseconds(-2)) -> ArgumentOutOfRangeException with paramName timeout
        try
        {
            lk.TryEnter(TimeSpan.FromMilliseconds(-2));
        }
        catch (ArgumentOutOfRangeException ex)
        {
            bool ok = ex.ParamName == "timeout" &&
                      ex.Message.Contains("'-2'") && ex.Message.Contains("'-1'");
            score += ok ? 10000 : 2000;
        }

        return score;
    }
}
