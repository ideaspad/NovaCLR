using System;
using System.Runtime.CompilerServices;
using System.Threading;

#if STANDALONE_BITS
// The signed Single/Double bit-conversion entry points require CoreLib IL.
// For the separate no-framework probe compose the same conversion through
// the byte-array overloads so the atomic operations and all bit checks stay intact.
using BitConverter = StandaloneBits;

public static class StandaloneBits
{
    public static int SingleToInt32Bits(float value) =>
        System.BitConverter.ToInt32(System.BitConverter.GetBytes(value), 0);
    public static long DoubleToInt64Bits(double value) =>
        System.BitConverter.ToInt64(System.BitConverter.GetBytes(value), 0);
    public static float Int32BitsToSingle(int value) => System.BitConverter.Int32BitsToSingle(value);
    public static double Int64BitsToDouble(long value) => System.BitConverter.Int64BitsToDouble(value);
}
#endif

public enum Mode32 : int
{
    None = 0,
    Alpha = 1,
    Beta = 2,
    Gamma = 7,
}

public enum SmallMode : byte
{
    Zero = 0,
    One = 1,
    Two = 2,
}

public enum WideMode : long
{
    Empty = 0,
    High = 0x1_0000_0005L,
    Other = 0x2_0000_000AL,
}

public struct PairValue
{
    public int A;
    public int B;
}

public sealed class Node
{
    public int Value;
    public Node Next;

    public Node(int value)
    {
        Value = value;
    }
}

public sealed class AtomicHolder
{
    public int I32;
    public uint U32;
    public long I64;
    public ulong U64;
    public float F32;
    public double F64;
    public nint Native;
    public object Obj;
    public string Text;
    public Node Link;
}

public struct AtomicStructBox
{
    public int I32;
    public long I64;
    public double F64;
    public object Obj;
    public Node Link;
}

public static class StaticCell<T>
{
    public static T Value;
}

public static class InterlockedCases
{
    private static int s_i32;
    private static long s_i64;
    private static ulong s_u64;
    private static float s_f32;
    private static double s_f64;
    private static object s_obj;
    private static string s_text;
    private static Node s_node;

    private static T SwapHelper<T>(ref T slot, T next, T comparand) where T : class
    {
        T cur = Volatile.Read(ref slot);
        T miss = Interlocked.CompareExchange(ref slot, next, comparand);
        if (!ReferenceEquals(miss, cur)) return null;
        Volatile.Write(ref slot, cur);
        return Interlocked.Exchange(ref slot, next);
    }

    public static int IntAndUIntLocals(int x)
    {
        int i = x;
        int inc = Interlocked.Increment(ref i);
        int dec = Interlocked.Decrement(ref i);
        int add = Interlocked.Add(ref i, 13);
        int ex = Interlocked.Exchange(ref i, x ^ 0x55);
        int casMiss = Interlocked.CompareExchange(ref i, 999, (x ^ 0x55) + 1);
        int casHit = Interlocked.CompareExchange(ref i, 0x3A5, x ^ 0x55);
        int andOld = Interlocked.And(ref i, 0x0FF);
        int orOld = Interlocked.Or(ref i, 0x100);
        int vRead = Volatile.Read(ref i);
        Volatile.Write(ref i, x + 3);

        uint u = unchecked((uint)x);
        uint uInc = Interlocked.Increment(ref u);
        uint uDec = Interlocked.Decrement(ref u);
        uint uAdd = Interlocked.Add(ref u, 17u);
        uint uEx = Interlocked.Exchange(ref u, unchecked((uint)x) ^ 0xAAu);
        uint uCasHit = Interlocked.CompareExchange(ref u, 0x1234u, unchecked((uint)x) ^ 0xAAu);
        uint uAndOld = Interlocked.And(ref u, 0x0FFFu);
        uint uOrOld = Interlocked.Or(ref u, 0x8000u);
        uint uVRead = Volatile.Read(ref u);
        Volatile.Write(ref u, 42u);

        bool b = (x & 1) != 0;
        bool bRead = Volatile.Read(ref b);
        Volatile.Write(ref b, !bRead);

        sbyte sb = unchecked((sbyte)x);
        sbyte sbOld = Interlocked.Exchange(ref sb, (sbyte)-17);
        sbyte sbCas = Interlocked.CompareExchange(ref sb, (sbyte)23, (sbyte)-17);
        Volatile.Write(ref sb, (sbyte)-5);
        sbyte sbRead = Volatile.Read(ref sb);

        byte ub = unchecked((byte)x);
        byte ubOld = Interlocked.Exchange(ref ub, (byte)200);
        byte ubCas = Interlocked.CompareExchange(ref ub, (byte)250, (byte)200);
        Volatile.Write(ref ub, (byte)13);
        byte ubRead = Volatile.Read(ref ub);

        short s16 = unchecked((short)x);
        short s16Old = Interlocked.Exchange(ref s16, (short)-321);
        short s16Cas = Interlocked.CompareExchange(ref s16, (short)123, (short)-321);
        Volatile.Write(ref s16, (short)-9);
        short s16Read = Volatile.Read(ref s16);

        ushort u16 = unchecked((ushort)x);
        ushort u16Old = Interlocked.Exchange(ref u16, (ushort)50000);
        ushort u16Cas = Interlocked.CompareExchange(ref u16, (ushort)60000, (ushort)50000);
        Volatile.Write(ref u16, (ushort)77);
        ushort u16Read = Volatile.Read(ref u16);

        Interlocked.MemoryBarrier();
        Interlocked.MemoryBarrierProcessWide();
        Volatile.ReadBarrier();
        Volatile.WriteBarrier();

        int h = inc ^ (dec * 3) ^ (add * 5) ^ (ex * 7) ^ (casMiss * 11) ^ (casHit * 13)
              ^ (andOld * 17) ^ (orOld * 19) ^ (vRead * 23) ^ (i * 29);
        h ^= unchecked((int)(uInc ^ (uDec * 3) ^ (uAdd * 5) ^ (uEx * 7) ^ (uCasHit * 11)
              ^ (uAndOld * 13) ^ (uOrOld * 17) ^ (uVRead * 19) ^ (u * 23)));
        h ^= (b ? 101 : 202) ^ (bRead ? 303 : 404);
        h ^= (sbOld + sbCas * 3 + sbRead * 5) ^ (ubOld + ubCas * 7 + ubRead * 11);
        h ^= (s16Old + s16Cas * 13 + s16Read * 17) ^ (u16Old + u16Cas * 19 + u16Read * 23);
        return h;
    }

    public static int LongAndULongAndNative(int x)
    {
        long l = ((long)x << 32) | unchecked((uint)(x ^ 0x13579BDF));
        long lInc = Interlocked.Increment(ref l);
        long lDec = Interlocked.Decrement(ref l);
        long lAdd = Interlocked.Add(ref l, 0x0000_0001_0000_0005L);
        long lRead = Interlocked.Read(ref l);
        long lEx = Interlocked.Exchange(ref l, 0x7FFF_FFFF_FFFF_FFFEL);
        long lCasMiss = Interlocked.CompareExchange(ref l, 1L, 0L);
        long lCasHit = Interlocked.CompareExchange(ref l, 0x0F0F_0F0F_00FF_00FFL, 0x7FFF_FFFF_FFFF_FFFEL);
        long lAnd = Interlocked.And(ref l, 0x00FF_00FF_000F_000FL);
        long lOr = Interlocked.Or(ref l, 0x1000_0000_0000_00F0L);
        long lVRead = Volatile.Read(ref l);
        Volatile.Write(ref l, -12345678901234L);
        long lAfter = Interlocked.Read(ref l);

        ulong ul = unchecked((ulong)(((long)(x + 7) << 32) | (uint)(x ^ 0x2468ACE0)));
        ulong ulInc = Interlocked.Increment(ref ul);
        ulong ulDec = Interlocked.Decrement(ref ul);
        ulong ulAdd = Interlocked.Add(ref ul, 0x0000_0002_0000_0003UL);
        ulong ulRead = Interlocked.Read(ref ul);
        ulong ulEx = Interlocked.Exchange(ref ul, 0xF0F0_F0F0_0F0F_0F0FUL);
        ulong ulCas = Interlocked.CompareExchange(ref ul, 0xAAAA_5555_1111_2222UL, 0xF0F0_F0F0_0F0F_0F0FUL);
        ulong ulAnd = Interlocked.And(ref ul, 0xFFFF_0000_FFFF_0000UL);
        ulong ulOr = Interlocked.Or(ref ul, 0x0000_0000_0000_00FFUL);
        ulong ulVRead = Volatile.Read(ref ul);
        Volatile.Write(ref ul, 999999999999UL);

        nint n = (nint)(((long)x << 16) ^ 0x777);
        nint nEx = Interlocked.Exchange(ref n, (nint)(x + 55));
        nint nCasMiss = Interlocked.CompareExchange(ref n, (nint)1, (nint)(x + 56));
        nint nCasHit = Interlocked.CompareExchange(ref n, (nint)(x - 77), (nint)(x + 55));
        nint nVRead = Volatile.Read(ref n);
        Volatile.Write(ref n, (nint)(x * 3));

        nuint nu = unchecked((nuint)(uint)(x ^ 0x5A5A));
        nuint nuEx = Interlocked.Exchange(ref nu, (nuint)0x12345u);
        nuint nuCas = Interlocked.CompareExchange(ref nu, (nuint)0x54321u, (nuint)0x12345u);
        nuint nuVRead = Volatile.Read(ref nu);
        Volatile.Write(ref nu, (nuint)0x99u);

        long mix = lInc ^ (lDec * 3) ^ lAdd ^ lRead ^ lEx ^ lCasMiss ^ lCasHit ^ lAnd ^ lOr ^ lVRead ^ lAfter;
        mix ^= unchecked((long)(ulInc ^ ulDec ^ ulAdd ^ ulRead ^ ulEx ^ ulCas ^ ulAnd ^ ulOr ^ ulVRead ^ ul));
        mix ^= (long)nEx ^ (long)nCasMiss ^ (long)nCasHit ^ (long)nVRead ^ (long)n;
        mix ^= unchecked((long)(nuEx ^ nuCas ^ nuVRead ^ nu));
        return unchecked((int)(mix ^ (mix >> 32)));
    }

    public static int FloatAndDoubleBits(int x)
    {
        float f = -0.0f;
        float fMiss = Interlocked.CompareExchange(ref f, 1.0f, +0.0f);
        int fBitsAfterMiss = BitConverter.SingleToInt32Bits(f);
        float fHit = Interlocked.CompareExchange(ref f, 2.5f, -0.0f);
        int fBitsAfterHit = BitConverter.SingleToInt32Bits(f);

        float fnan1 = BitConverter.Int32BitsToSingle(0x7fc00001);
        float fnan2 = BitConverter.Int32BitsToSingle(0x7fc00002);
        Volatile.Write(ref f, fnan1);
        int fVolBits = BitConverter.SingleToInt32Bits(Volatile.Read(ref f));
        float fNanMiss = Interlocked.CompareExchange(ref f, 9.0f, fnan2);
        int fAfterNanMiss = BitConverter.SingleToInt32Bits(f);
        float fNanHit = Interlocked.CompareExchange(ref f, (float)(x & 255), fnan1);
        int fExBits = BitConverter.SingleToInt32Bits(Interlocked.Exchange(ref f, -0.0f));

        double d = -0.0;
        double dMiss = Interlocked.CompareExchange(ref d, 1.0, +0.0);
        long dBitsAfterMiss = BitConverter.DoubleToInt64Bits(d);
        double dHit = Interlocked.CompareExchange(ref d, 3.25, -0.0);
        long dBitsAfterHit = BitConverter.DoubleToInt64Bits(d);

        double dnan1 = BitConverter.Int64BitsToDouble(0x7ff8000000000001L);
        double dnan2 = BitConverter.Int64BitsToDouble(0x7ff8000000000002L);
        Volatile.Write(ref d, dnan1);
        long dVolBits = BitConverter.DoubleToInt64Bits(Volatile.Read(ref d));
        double dNanMiss = Interlocked.CompareExchange(ref d, 9.0, dnan2);
        long dAfterNanMiss = BitConverter.DoubleToInt64Bits(d);
        double dNanHit = Interlocked.CompareExchange(ref d, (double)x, dnan1);
        long dExBits = BitConverter.DoubleToInt64Bits(Interlocked.Exchange(ref d, -0.0));

        int rf = fBitsAfterMiss ^ fBitsAfterHit ^ fVolBits ^ fAfterNanMiss ^ fExBits
               ^ BitConverter.SingleToInt32Bits(fMiss) ^ BitConverter.SingleToInt32Bits(fHit)
               ^ BitConverter.SingleToInt32Bits(fNanMiss) ^ BitConverter.SingleToInt32Bits(fNanHit);
        long rd = dBitsAfterMiss ^ dBitsAfterHit ^ dVolBits ^ dAfterNanMiss ^ dExBits
                ^ BitConverter.DoubleToInt64Bits(dMiss) ^ BitConverter.DoubleToInt64Bits(dHit)
                ^ BitConverter.DoubleToInt64Bits(dNanMiss) ^ BitConverter.DoubleToInt64Bits(dNanHit);
        return unchecked(rf ^ (int)(rd ^ (rd >> 32)));
    }

    public static int ObjectAndStringLocals(int x)
    {
        object a = x;
        object equalBox = x;
        object slot = a;
        object next = x + 10;
        object miss = Interlocked.CompareExchange(ref slot, next, equalBox);
        object hit = Interlocked.CompareExchange(ref slot, next, a);
        GC.Collect();
        object vRead = Volatile.Read(ref slot);
        object ex = Interlocked.Exchange(ref slot, a);
        Volatile.Write(ref slot, next);
        GC.Collect();

        string s1 = new string('k', 3 + (x & 3));
        string sEq = new string('k', 3 + (x & 3));
        string sNext = new string('m', 4);
        string sSlot = s1;
        string sMiss = Interlocked.CompareExchange(ref sSlot, sNext, sEq);
        string sHit = Interlocked.CompareExchange(ref sSlot, sNext, s1);
        string sVRead = Volatile.Read(ref sSlot);
        string sEx = Interlocked.Exchange(ref sSlot, s1);
        Volatile.Write(ref sSlot, sNext);
        GC.Collect();

        int res = 0;
        if (ReferenceEquals(miss, a)) res |= 1;
        if (ReferenceEquals(hit, a)) res |= 2;
        if (ReferenceEquals(vRead, next)) res |= 4;
        if (ReferenceEquals(ex, next)) res |= 8;
        if (ReferenceEquals(slot, next) && (int)slot == x + 10) res |= 16;
        if (ReferenceEquals(sMiss, s1)) res |= 32;
        if (ReferenceEquals(sHit, s1)) res |= 64;
        if (ReferenceEquals(sVRead, sNext)) res |= 128;
        if (ReferenceEquals(sEx, sNext)) res |= 256;
        if (ReferenceEquals(sSlot, sNext) && sSlot.Length == 4) res |= 512;
        return res + (int)a;
    }

    public static int GenericClassAndEnum(int x)
    {
        Node n1 = new Node(x + 1);
        Node nEq = new Node(x + 1);
        Node n2 = new Node(x + 2);
        Node n3 = new Node(x + 3);
        Node slot = n1;
        Node miss = Interlocked.CompareExchange(ref slot, n2, nEq);
        Node hit = Interlocked.CompareExchange(ref slot, n2, n1);
        Node vRead = Volatile.Read(ref slot);
        Node ex = Interlocked.Exchange(ref slot, n3);
        Volatile.Write(ref slot, n2);
        GC.Collect();

        Node helperOld = SwapHelper(ref slot, n3, nEq);
        string s1 = new string('z', 2);
        string s2 = new string('y', 5);
        string sSlot = s1;
        string sOld = SwapHelper(ref sSlot, s2, new string('z', 2));

        Mode32 m32 = Mode32.Alpha;
        Mode32 m32Old = Interlocked.Exchange(ref m32, Mode32.Beta);
        Mode32 m32Cas = Interlocked.CompareExchange(ref m32, Mode32.Gamma, Mode32.Beta);

        SmallMode sm = SmallMode.One;
        SmallMode smOld = Interlocked.Exchange(ref sm, SmallMode.Two);
        SmallMode smCas = Interlocked.CompareExchange(ref sm, SmallMode.Zero, SmallMode.Two);

        WideMode wm = WideMode.High;
        WideMode wmOld = Interlocked.Exchange(ref wm, WideMode.Other);
        WideMode wmCas = Interlocked.CompareExchange(ref wm, WideMode.Empty, WideMode.Other);

        int notSupported = 0;
        PairValue pv = new PairValue { A = 1, B = 2 };
        try { Interlocked.Exchange(ref pv, new PairValue { A = 3, B = 4 }); }
        catch (NotSupportedException e) { if (e.Message.Length > 0) notSupported |= 1; }
        try { Interlocked.CompareExchange(ref pv, new PairValue { A = 5, B = 6 }, pv); }
        catch (NotSupportedException e) { if (e.Message.Length > 0) notSupported |= 2; }

        int ok = 0;
        if (ReferenceEquals(miss, n1)) ok |= 1;
        if (ReferenceEquals(hit, n1)) ok |= 2;
        if (ReferenceEquals(vRead, n2)) ok |= 4;
        if (ReferenceEquals(ex, n2)) ok |= 8;
        if (ReferenceEquals(helperOld, n2) && ReferenceEquals(slot, n3)) ok |= 16;
        if (ReferenceEquals(sOld, s1) && ReferenceEquals(sSlot, s2)) ok |= 32;
        return ok + (notSupported << 8) + ((int)m32Old + (int)m32Cas + (int)m32) * 3
             + ((int)smOld + (int)smCas + (int)sm) * 7
             + unchecked((int)(wmOld ^ wmCas ^ wm)) + slot.Value;
    }

    public static int StaticFieldTargets(int x)
    {
        s_i32 = x;
        int iInc = Interlocked.Increment(ref s_i32);
        int iAdd = Interlocked.Add(ref s_i32, 5);
        int iOr = Interlocked.Or(ref s_i32, 0x20);
        Volatile.Write(ref s_i32, iAdd);
        int iVol = Volatile.Read(ref s_i32);

        StaticCell<uint>.Value = unchecked((uint)x);
        uint uInc = Interlocked.Increment(ref StaticCell<uint>.Value);
        uint uCas = Interlocked.CompareExchange(ref StaticCell<uint>.Value, 99u, uInc);
        uint uVol = Volatile.Read(ref StaticCell<uint>.Value);

        s_i64 = ((long)x << 32) | 0x55L;
        long lInc = Interlocked.Increment(ref s_i64);
        long lRead = Interlocked.Read(ref s_i64);
        long lAnd = Interlocked.And(ref s_i64, 0xFFL);
        Volatile.Write(ref s_i64, lInc);
        long lVol = Volatile.Read(ref s_i64);

        s_u64 = 100UL;
        ulong ulAdd = Interlocked.Add(ref s_u64, 50UL);
        ulong ulRead = Interlocked.Read(ref s_u64);

        s_f32 = -0.0f;
        Interlocked.CompareExchange(ref s_f32, 5.0f, +0.0f);
        int fMissBits = BitConverter.SingleToInt32Bits(Volatile.Read(ref s_f32));
        Interlocked.CompareExchange(ref s_f32, 5.0f, -0.0f);
        int fHitBits = BitConverter.SingleToInt32Bits(s_f32);

        s_f64 = -0.0;
        Interlocked.CompareExchange(ref s_f64, 6.0, +0.0);
        long dMissBits = BitConverter.DoubleToInt64Bits(Volatile.Read(ref s_f64));
        Interlocked.CompareExchange(ref s_f64, 6.0, -0.0);
        long dHitBits = BitConverter.DoubleToInt64Bits(s_f64);

        object o1 = x;
        object o2 = x + 100;
        Volatile.Write(ref s_obj, o1);
        object oOld = Interlocked.CompareExchange(ref s_obj, o2, o1);
        GC.Collect();
        object oVol = Volatile.Read(ref s_obj);

        string t1 = new string('s', 3);
        string t2 = new string('t', 4);
        Volatile.Write(ref s_text, t1);
        string tOld = Interlocked.Exchange(ref s_text, t2);
        GC.Collect();
        string tVol = Volatile.Read(ref s_text);

        Node n1 = new Node(x + 11);
        Node n2 = new Node(x + 22);
        Volatile.Write(ref s_node, n1);
        Node ndOld = Interlocked.CompareExchange(ref s_node, n2, n1);
        GC.Collect();
        Node ndVol = Volatile.Read(ref s_node);

        // Clean up static refs for isolation.
        Volatile.Write(ref s_obj, null);
        Volatile.Write(ref s_text, null);
        Volatile.Write(ref s_node, null);

        int h = iInc ^ iAdd ^ iOr ^ iVol ^ unchecked((int)(uInc ^ uCas ^ uVol));
        h ^= unchecked((int)((lInc ^ lRead ^ lAnd ^ lVol ^ (long)ulAdd ^ (long)ulRead) >> 1));
        h ^= fMissBits ^ fHitBits ^ unchecked((int)(dMissBits ^ (dMissBits >> 32) ^ dHitBits ^ (dHitBits >> 32)));
        if (ReferenceEquals(oOld, o1) && ReferenceEquals(oVol, o2) && (int)oVol == x + 100) h ^= 0x101;
        if (ReferenceEquals(tOld, t1) && ReferenceEquals(tVol, t2) && tVol.Length == 4) h ^= 0x202;
        if (ReferenceEquals(ndOld, n1) && ReferenceEquals(ndVol, n2) && ndVol.Value == x + 22) h ^= 0x404;
        return h;
    }

    public static int InstanceFieldTargets(int x)
    {
        AtomicHolder h = new AtomicHolder
        {
            I32 = x,
            U32 = unchecked((uint)x),
            I64 = ((long)x << 32) | 7L,
            U64 = 10UL,
            F32 = -0.0f,
            F64 = -0.0,
            Native = (nint)x,
        };
        int iInc = Interlocked.Increment(ref h.I32);
        int iCas = Interlocked.CompareExchange(ref h.I32, x + 50, iInc);
        uint uAdd = Interlocked.Add(ref h.U32, 3u);
        long lAdd = Interlocked.Add(ref h.I64, 9L);
        long lRead = Interlocked.Read(ref h.I64);
        ulong ulInc = Interlocked.Increment(ref h.U64);
        Interlocked.CompareExchange(ref h.F32, 4.0f, +0.0f);
        int fMiss = BitConverter.SingleToInt32Bits(Volatile.Read(ref h.F32));
        Interlocked.CompareExchange(ref h.F32, 4.0f, -0.0f);
        Interlocked.CompareExchange(ref h.F64, 8.0, +0.0);
        long dMiss = BitConverter.DoubleToInt64Bits(Volatile.Read(ref h.F64));
        Interlocked.CompareExchange(ref h.F64, 8.0, -0.0);
        nint nEx = Interlocked.Exchange(ref h.Native, (nint)(x + 5));

        object o1 = x;
        object o2 = x + 77;
        Volatile.Write(ref h.Obj, o1);
        object oOld = Interlocked.CompareExchange(ref h.Obj, o2, o1);
        string t1 = new string('p', 2);
        string t2 = new string('q', 6);
        Volatile.Write(ref h.Text, t1);
        string tOld = Interlocked.Exchange(ref h.Text, t2);
        Node n1 = new Node(x + 3);
        Node n2 = new Node(x + 9);
        Volatile.Write(ref h.Link, n1);
        Node ndOld = Interlocked.CompareExchange(ref h.Link, n2, n1);
        GC.Collect();

        AtomicStructBox sb = new AtomicStructBox
        {
            I32 = x,
            I64 = (long)x * 1000L,
            F64 = -0.0,
            Obj = o1,
            Link = n1,
        };
        int sbInc = Interlocked.Increment(ref sb.I32);
        long sbAdd = Interlocked.Add(ref sb.I64, 5L);
        Interlocked.CompareExchange(ref sb.F64, 2.0, -0.0);
        Node sbOld = Interlocked.Exchange(ref sb.Link, n2);
        object sbObjOld = Interlocked.CompareExchange(ref sb.Obj, o2, o1);
        GC.Collect();

        int res = iInc ^ iCas ^ unchecked((int)uAdd) ^ unchecked((int)(lAdd ^ lRead ^ (long)ulInc));
        res ^= fMiss ^ BitConverter.SingleToInt32Bits(h.F32) ^ unchecked((int)(dMiss ^ (dMiss >> 32)))
             ^ unchecked((int)BitConverter.DoubleToInt64Bits(h.F64)) ^ unchecked((int)(long)nEx) ^ unchecked((int)(long)Volatile.Read(ref h.Native));
        res ^= sbInc ^ unchecked((int)sbAdd) ^ unchecked((int)BitConverter.DoubleToInt64Bits(sb.F64));
        if (ReferenceEquals(oOld, o1) && ReferenceEquals(Volatile.Read(ref h.Obj), o2) && (int)h.Obj == x + 77) res ^= 0x11;
        if (ReferenceEquals(tOld, t1) && ReferenceEquals(Volatile.Read(ref h.Text), t2) && h.Text.Length == 6) res ^= 0x22;
        if (ReferenceEquals(ndOld, n1) && ReferenceEquals(Volatile.Read(ref h.Link), n2) && h.Link.Value == x + 9) res ^= 0x44;
        if (ReferenceEquals(sbOld, n1) && ReferenceEquals(sb.Link, n2) && ReferenceEquals(sbObjOld, o1) && ReferenceEquals(sb.Obj, o2)) res ^= 0x88;
        return res;
    }

    public static int ArrayElementTargets(int x)
    {
        int[] ia = new int[] { 10, x };
        int iOld = Interlocked.Exchange(ref ia[1], x + 4);
        int iAdd = Interlocked.Add(ref ia[1], 6);
        int iVol = Volatile.Read(ref ia[1]);

        uint[] ua = new uint[] { 1u, unchecked((uint)x) };
        uint uInc = Interlocked.Increment(ref ua[1]);
        uint uOr = Interlocked.Or(ref ua[1], 0x40u);

        long[] la = new long[] { 0L, ((long)x << 32) | 3L };
        long lAdd = Interlocked.Add(ref la[1], 11L);
        long lRead = Interlocked.Read(ref la[1]);
        Volatile.Write(ref la[0], lRead);
        long lVol = Volatile.Read(ref la[0]);

        ulong[] ula = new ulong[] { 20UL, 30UL };
        ulong ulDec = Interlocked.Decrement(ref ula[1]);
        ulong ulRead = Interlocked.Read(ref ula[1]);

        float[] fa = new float[] { -0.0f, 1.0f };
        Interlocked.CompareExchange(ref fa[0], 7.0f, +0.0f);
        int fMiss = BitConverter.SingleToInt32Bits(Volatile.Read(ref fa[0]));
        Interlocked.CompareExchange(ref fa[0], 7.0f, -0.0f);

        double[] da = new double[] { -0.0, 2.0 };
        Interlocked.CompareExchange(ref da[0], 9.0, +0.0);
        long dMiss = BitConverter.DoubleToInt64Bits(Volatile.Read(ref da[0]));
        Interlocked.CompareExchange(ref da[0], 9.0, -0.0);

        byte[] ba = new byte[] { 1, 2 };
        byte bOld = Interlocked.Exchange(ref ba[1], 99);
        byte bVol = Volatile.Read(ref ba[1]);

        object[] oa = new object[] { x, "init" };
        object oNew = x + 33;
        object oOld = Interlocked.Exchange(ref oa[0], oNew);
        object oCas = Interlocked.CompareExchange(ref oa[0], "done", oNew);

        string[] sa = new string[] { new string('a', 3), "b" };
        string sNew = new string('c', 5);
        string sOld = Interlocked.Exchange(ref sa[0], sNew);
        string sVol = Volatile.Read(ref sa[0]);

        Node[] na = new Node[] { new Node(x + 1), new Node(x + 2) };
        Node nNew = new Node(x + 99);
        Node nOld = Interlocked.CompareExchange(ref na[1], nNew, na[1]);
        GC.Collect();
        Node nVol = Volatile.Read(ref na[1]);

        int res = iOld ^ iAdd ^ iVol ^ unchecked((int)(uInc ^ uOr));
        res ^= unchecked((int)((lAdd ^ lRead ^ lVol ^ (long)ulDec ^ (long)ulRead) >> 1));
        res ^= fMiss ^ BitConverter.SingleToInt32Bits(fa[0]) ^ unchecked((int)(dMiss ^ (dMiss >> 32)))
             ^ unchecked((int)BitConverter.DoubleToInt64Bits(da[0])) ^ (bOld * 7 + bVol);
        if ((int)oOld == x && ReferenceEquals(oCas, oNew) && ReferenceEquals(oa[0], "done")) res ^= 0x111;
        if (sOld.Length == 3 && ReferenceEquals(sVol, sNew) && sa[0].Length == 5) res ^= 0x222;
        if (nOld.Value == x + 2 && ReferenceEquals(nVol, nNew) && na[1].Value == x + 99) res ^= 0x444;
        return res;
    }

    public static int NullByRefExceptions(int x)
    {
        int mask = 0;
        try { Interlocked.Increment(ref Unsafe.NullRef<int>()); }
        catch (NullReferenceException) { mask |= 1 << 0; }
        try { Interlocked.Exchange(ref Unsafe.NullRef<int>(), x); }
        catch (NullReferenceException) { mask |= 1 << 1; }
        try { Interlocked.CompareExchange(ref Unsafe.NullRef<long>(), x, 0); }
        catch (NullReferenceException) { mask |= 1 << 2; }
        try { Interlocked.And(ref Unsafe.NullRef<int>(), x); }
        catch (NullReferenceException) { mask |= 1 << 3; }
        try { Interlocked.Exchange(ref Unsafe.NullRef<object>(), "v"); }
        catch (NullReferenceException) { mask |= 1 << 4; }
        try { Interlocked.CompareExchange<Node>(ref Unsafe.NullRef<Node>(), null, null); }
        catch (NullReferenceException) { mask |= 1 << 5; }
        try { Volatile.Read(ref Unsafe.NullRef<int>()); }
        catch (NullReferenceException) { mask |= 1 << 6; }
        try { Volatile.Write(ref Unsafe.NullRef<long>(), x); }
        catch (NullReferenceException) { mask |= 1 << 7; }
        try { Volatile.Read(ref Unsafe.NullRef<double>()); }
        catch (NullReferenceException) { mask |= 1 << 8; }
        try { Volatile.Read<Node>(ref Unsafe.NullRef<Node>()); }
        catch (NullReferenceException) { mask |= 1 << 9; }
        try { Volatile.Write<string>(ref Unsafe.NullRef<string>(), "s"); }
        catch (NullReferenceException) { mask |= 1 << 10; }
        return mask ^ (x & 7);
    }

    private static WeakReference StoreAndDropHolder(AtomicHolder holder, int val)
    {
        Node transient = new Node(val);
        WeakReference wr = new WeakReference(transient);
        Volatile.Write(ref holder.Link, transient);
        Interlocked.Exchange(ref holder.Link, new Node(val + 1000));
        return wr;
    }

    private static WeakReference StoreAndDropArray(Node[] arr, int val)
    {
        Node transient = new Node(val);
        WeakReference wr = new WeakReference(transient);
        Interlocked.CompareExchange(ref arr[0], transient, null);
        Interlocked.CompareExchange(ref arr[0], new Node(val + 2000), transient);
        return wr;
    }

    public static int GCRootAndWriteBarrier(int x)
    {
        AtomicHolder holder = new AtomicHolder();
        Node[] arr = new Node[1];
        WeakReference wr1 = StoreAndDropHolder(holder, x + 1);
        WeakReference wr2 = StoreAndDropArray(arr, x + 2);
        GC.Collect();
        int res = 0;
        if (!wr1.IsAlive) res |= 1;
        if (!wr2.IsAlive) res |= 2;
        Node live1 = Volatile.Read(ref holder.Link);
        Node live2 = Volatile.Read(ref arr[0]);
        if (live1 != null && live1.Value == x + 1001) res |= 4;
        if (live2 != null && live2.Value == x + 2002) res |= 8;
        return res + live1.Value + live2.Value;
    }
}
