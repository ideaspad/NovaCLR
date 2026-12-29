extern alias Twin;

using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using ExplicitDeps;
using Other = Twin::ExplicitDeps;

[StructLayout(LayoutKind.Explicit, Pack = 1, Size = 13)]
public struct LocalUnion
{
    [FieldOffset(0)] public double D;
    [FieldOffset(0)] public long L;
    [FieldOffset(0)] public ulong UL;
    [FieldOffset(0)] public float F0;
    [FieldOffset(4)] public float F1;
    [FieldOffset(0)] public int I0;
    [FieldOffset(4)] public int I1;
    [FieldOffset(0)] public uint U0;
    [FieldOffset(1)] public short UnalignedI2;
    [FieldOffset(2)] public ushort U2;
    [FieldOffset(3)] public sbyte S1;
    [FieldOffset(8)] public byte B8;
    [FieldOffset(9)] public int Tail;
}

[StructLayout(LayoutKind.Explicit)]
public struct LocalNativeUnion
{
    [FieldOffset(0)] public nint Signed;
    [FieldOffset(0)] public nuint Unsigned;
    [FieldOffset(0)] public long Wide;
    [FieldOffset(8)] public char Ch;
    [FieldOffset(10)] public bool Flag;
}

public struct LocalPair
{
    public int X;
    public int Y;
}

[StructLayout(LayoutKind.Explicit, Size = 12)]
public struct LocalOverlapPairs
{
    [FieldOffset(0)] public LocalPair Left;
    [FieldOffset(4)] public LocalPair Right;
    [FieldOffset(0)] public int W0;
    [FieldOffset(4)] public int W1;
    [FieldOffset(8)] public int W2;
}

public sealed class LocalTracked
{
    public int Value;
    public LocalTracked(int v) => Value = v;
}

public delegate int LocalCallback();

[StructLayout(LayoutKind.Sequential)]
public struct LocalSeqLeaf
{
    public int Tag;
    public object Item;
}

[StructLayout(LayoutKind.Explicit, Size = 64)]
public struct LocalExplicitRefs
{
    [FieldOffset(0)] public object Any;
    [FieldOffset(8)] public string Text;
    [FieldOffset(16)] public int[] Arr;
    [FieldOffset(24)] public LocalTracked Tracked;
    [FieldOffset(32)] public LocalCallback Callback;
    [FieldOffset(40)] public LocalSeqLeaf Leaf;
    [FieldOffset(56)] public int Count;
    [FieldOffset(56)] public short LowCount;
    [FieldOffset(58)] public byte MidByte;
}

[StructLayout(LayoutKind.Explicit, Size = 17)]
public struct LocalRefOddSize
{
    [FieldOffset(0)] public object Obj;
    [FieldOffset(8)] public int Stamp;
}

[StructLayout(LayoutKind.Explicit, Size = 88)]
public struct LocalEmbeddingCross
{
    [FieldOffset(0)] public int Prefix;
    [FieldOffset(8)] public CrossTagBox Tag;
    [FieldOffset(16)] public CrossUnion Union;
    [FieldOffset(32)] public CrossExplicitRefs Refs;
}

[StructLayout(LayoutKind.Explicit)]
public struct FloatOnlyExplicit
{
    [FieldOffset(0)] public float F;
    [FieldOffset(4)] public double D;
}

// Local illegal explicit layouts (loaded lazily only by refusal tests).
[StructLayout(LayoutKind.Explicit)]
public struct BadLocalRefOverScalar
{
    [FieldOffset(0)] public int I;
    [FieldOffset(0)] public object O;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalRefOverScalarPartial
{
    [FieldOffset(4)] public int I;
    [FieldOffset(0)] public string S;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalRefOverRef
{
    [FieldOffset(0)] public string A;
    [FieldOffset(0)] public int[] B;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalRefOverRefObjStr
{
    [FieldOffset(0)] public object A;
    [FieldOffset(0)] public string B;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalRefMisaligned4
{
    [FieldOffset(4)] public object O;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalRefMisaligned1
{
    [FieldOffset(1)] public string S;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalNestedMisaligned
{
    [FieldOffset(4)] public LocalSeqLeaf Leaf;
}

[StructLayout(LayoutKind.Explicit)]
public struct BadLocalScalarOverNestedRef
{
    [FieldOffset(0)] public LocalSeqLeaf Leaf;
    [FieldOffset(0)] public long Raw0;
    [FieldOffset(8)] public long Raw1;
}

public static class ExplicitStructCases
{
    private static int Mix(int a, int b) => unchecked(a * 31 + b);

    public static int Control(int x) => x ^ 0x1357;

    public static int LocalScalarFloatUnion(int x)
    {
        LocalUnion u = default;
        u.F0 = (float)(x & 0xFFFF) + 0.5f;
        int f0Bits = u.I0;
        u.D = (double)(x & 0x7FFF) + 0.25;
        long dBits = u.L;
        u.Tail = unchecked(x + 17);
        u.B8 = unchecked((byte)(x ^ 0xA5));
        int acc = Mix(f0Bits, Mix((int)dBits, Mix((int)(dBits >> 32),
            Mix(u.UnalignedI2, Mix(u.U2, Mix(u.S1, Mix(u.B8, u.Tail)))))));

        LocalNativeUnion n = default;
        n.Signed = (nint)((long)x << 13);
        n.Ch = (char)(x & 0xFF);
        n.Flag = (x & 1) != 0;
        int nativeAcc = Mix((int)((long)n.Unsigned >> 13), Mix(n.Ch, n.Flag ? 7 : 3));
        return Mix(acc, nativeAcc);
    }

    public static int LocalNestedOverlapCopy(int x)
    {
        LocalOverlapPairs p = default;
        p.Left = new LocalPair { X = x, Y = unchecked(x + 3) };
        p.Right.Y = unchecked(x + 9);
        var snap = p.Left;
        p.Right = snap;
        int a = Mix(p.W0, Mix(p.W1, p.W2));
        p.Right = new LocalPair { X = unchecked(x ^ 5), Y = unchecked(x ^ 11) };
        p.Left = p.Right;
        int b = Mix(p.Left.X, Mix(p.Left.Y, Mix(p.Right.X, p.Right.Y)));
        p = default;
        return Mix(a, b) + p.W0 + p.W1 + p.W2;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedLocalArr(ref LocalExplicitRefs r, int x)
    {
        var arr = new int[] { x, unchecked(x + 2) };
        r.Any = arr;
        r.Text = "local-kept";
        r.Arr = new int[] { unchecked(x + 8) };
        r.Count = x;
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedLocalObj(ref LocalExplicitRefs r, int x)
    {
        var obj = new LocalTracked(unchecked(x + 4));
        r.Tracked = obj;
        r.Leaf.Tag = unchecked(x + 10);
        r.Leaf.Item = obj;
        return new WeakReference(obj);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedLocalCallback(ref LocalExplicitRefs r, int x)
    {
        var cbOwner = new LocalTracked(unchecked(x + 6));
        r.Callback = () => cbOwner.Value;
        return new WeakReference(cbOwner);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadLocalRefs(ref LocalExplicitRefs copy)
    {
        return Mix(((int[])copy.Any)[0], Mix(copy.Text.Length,
            Mix(copy.Arr[0], Mix(copy.Tracked.Value, Mix(copy.Callback(),
            Mix(copy.Leaf.Tag, Mix(((LocalTracked)copy.Leaf.Item).Value, Mix(copy.LowCount, copy.MidByte))))))));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunLocalGcCycle(int x, ref int kept)
    {
        LocalExplicitRefs r = default;
        var wArr = SeedLocalArr(ref r, x);
        var wObj = SeedLocalObj(ref r, x);
        var wTarget = SeedLocalCallback(ref r, x);
        GC.Collect(0);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (!wArr.IsAlive || !wObj.IsAlive || !wTarget.IsAlive) { kept = -1; return wObj; }
        var copy = r;
        kept = ReadLocalRefs(ref copy);
        r.Any = null;
        copy.Any = null;
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (wArr.IsAlive || !wObj.IsAlive || !wTarget.IsAlive) { kept = -2; return wObj; }
        r = default;
        copy = default;
        return wObj;
    }

    public static int LocalGcWriteBarrierAndCollect(int x)
    {
        int kept = 0;
        var wObj = RunLocalGcCycle(x, ref kept);
        if (kept < 0 && kept >= -2) return kept;
        GC.Collect();
        GC.WaitForPendingFinalizers();
        if (wObj.IsAlive) return -3;
        return kept;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedBoxedLocalRef(ref LocalExplicitRefs r, int x)
    {
        var arr = new int[] { unchecked(x + 19) };
        r.Any = arr;
        r.Text = "boxed";
        r.Count = x;
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int MutateViaUnboxRef(object boxed, int x)
    {
        ref LocalExplicitRefs r = ref Unsafe.Unbox<LocalExplicitRefs>(boxed);
        boxed = null;
        GC.Collect();
        r.Count = unchecked(r.Count + 5);
        return Mix(((int[])r.Any)[0], Mix(r.Text.Length, r.Count));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunBoxedLocalRefCycle(int x, ref int s2, ref int s3)
    {
        LocalExplicitRefs r = default;
        var weak = SeedBoxedLocalRef(ref r, x);
        object boxedRef = r;
        r = default;
        s2 = MutateViaUnboxRef(boxedRef, x);
        if (!weak.IsAlive) { s2 = -1; return weak; }
        var unboxed = (LocalExplicitRefs)boxedRef;
        s3 = unboxed.Count;
        return weak;
    }

    public static int LocalBoxUnboxMutate(int x)
    {
        LocalUnion u = default;
        u.I0 = x;
        u.I1 = unchecked(x + 3);
        object b = u;
        u.I0 = 999;
        ref LocalUnion ru = ref Unsafe.Unbox<LocalUnion>(b);
        ru.I0 = unchecked(ru.I0 + 7);
        var copy = (LocalUnion)b;
        int s1 = Mix(copy.I0, Mix(copy.I1, u.I0));

        int s2 = 0, s3 = 0;
        var weak = RunBoxedLocalRefCycle(x, ref s2, ref s3);
        if (s2 == -1) return -1;
        GC.Collect();
        if (weak.IsAlive) return -4;

        int wrongCast = 0;
        try { _ = (LocalOverlapPairs)b; } catch (InvalidCastException) { wrongCast += 1; }
        try { _ = Unsafe.Unbox<LocalOverlapPairs>(b); } catch (InvalidCastException) { wrongCast += 2; }
        try { _ = (LocalUnion)(object)null; } catch (NullReferenceException) { wrongCast += 4; }
        try { _ = Unsafe.Unbox<LocalUnion>(null); } catch (NullReferenceException) { wrongCast += 8; }
        if (wrongCast != 15) return -2;
        return Mix(s1, Mix(s2, s3));
    }

    public static int LocalBoxedEqualsAndObjectOps(int x)
    {
        LocalUnion a = default; a.I0 = x; a.I1 = unchecked(x + 1); a.Tail = 5;
        LocalUnion b = default; b.I0 = x; b.I1 = unchecked(x + 1); b.Tail = 5;
        LocalUnion c = default; c.I0 = x; c.I1 = unchecked(x + 2); c.Tail = 5;
        object oa = a, ob = b, oc = c;
        int flags = 0;
        if (oa.Equals(ob)) flags |= 1;
        if (object.Equals(oa, ob)) flags |= 2;
        if (!object.ReferenceEquals(oa, ob)) flags |= 4;
        if (object.ReferenceEquals(oa, oa)) flags |= 8;
        if (!oa.Equals(oc)) flags |= 16;
        if (oa.GetHashCode() == ob.GetHashCode()) flags |= 256;

        // Overlapping long + float: -0.0f vs +0.0f differ in long bits -> Equals is false.
        LocalUnion nz = default; nz.F0 = -0.0f;
        LocalUnion pz = default; pz.F0 = +0.0f;
        if (!((object)nz).Equals((object)pz)) flags |= 32;

        // Float-only explicit struct: -0.0f vs +0.0f and NaN vs NaN -> Equals is true!
        FloatOnlyExplicit fnz = default; fnz.F = -0.0f; fnz.D = double.NaN;
        FloatOnlyExplicit fpz = default; fpz.F = +0.0f; fpz.D = double.NaN;
        if (((object)fnz).Equals((object)fpz)) flags |= 64;

        // Reference-bearing explicit struct equality (value-equal strings, same int[] ref).
        var shared = new int[] { x };
        LocalExplicitRefs r1 = default; r1.Text = new string(new[] { 'a', 'b' }); r1.Arr = shared; r1.Count = x;
        LocalExplicitRefs r2 = default; r2.Text = "ab"; r2.Arr = shared; r2.Count = x;
        if (((object)r1).Equals((object)r2)) flags |= 128;

        int nameLen = oa.ToString().Length;
        return Mix(x, Mix(flags, nameLen));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadViaInteriorFieldRef(ref int flagRef, int add)
    {
        GC.Collect();
        flagRef = unchecked(flagRef + add);
        return flagRef;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedRefsArray0(LocalExplicitRefs[] arr, int x)
    {
        var a0 = new int[] { x };
        arr[0].Any = a0; arr[0].Text = "zero"; arr[0].Count = x;
        return new WeakReference(a0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedRefsArray1(LocalExplicitRefs[] arr, int x)
    {
        var a1 = new int[] { unchecked(x + 3) };
        arr[1].Any = a1; arr[1].Text = "one"; arr[1].Count = unchecked(x + 1);
        return new WeakReference(a1);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunLocalArrayCycle(int x, ref int res, ref int err)
    {
        var arr = new LocalExplicitRefs[4];
        var w0 = SeedRefsArray0(arr, x);
        var w1 = SeedRefsArray1(arr, x);
        // Overlapping same-array Array.Copy (shift [0..1] -> [1..2])
        Array.Copy(arr, 0, arr, 1, 2);
        Array.Clear(arr, 0, 1);
        GC.Collect();
        if (!w0.IsAlive || !w1.IsAlive) { err = -1; return w0; }
        var cloned = (LocalExplicitRefs[])arr.Clone();
        int interior = ReadViaInteriorFieldRef(ref arr[1].Count, 7);
        res = Mix(((int[])cloned[1].Any)[0], Mix(((int[])cloned[2].Any)[0],
            Mix(cloned[1].Text.Length, Mix(cloned[2].Text.Length, Mix(interior, arr[0].Count)))));
        int exc = 0;
        int neg = -1;
        try { _ = new LocalUnion[neg]; } catch (OverflowException) { exc |= 1; }
        try { _ = arr[4]; } catch (IndexOutOfRangeException) { exc |= 2; }
        LocalUnion[] nil = null;
        try { _ = nil.Length; } catch (NullReferenceException) { exc |= 4; }
        if (exc != 7) { err = -3; return w0; }
        Array.Clear(arr, 0, arr.Length);
        Array.Clear(cloned, 0, cloned.Length);
        return w1;
    }

    public static int LocalArrayOpsAndGc(int x)
    {
        int res = 0, err = 0;
        var w1 = RunLocalArrayCycle(x, ref res, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (w1.IsAlive) return -2;
        return res;
    }

    public static int LocalSizeAndRefQuery(int x)
    {
        return unchecked(x +
            Unsafe.SizeOf<LocalUnion>() +
            Unsafe.SizeOf<LocalRefOddSize>() * 10 +
            Unsafe.SizeOf<LocalExplicitRefs>() * 100 +
            (RuntimeHelpers.IsReferenceOrContainsReferences<LocalUnion>() ? 1000 : 0) +
            (RuntimeHelpers.IsReferenceOrContainsReferences<LocalRefOddSize>() ? 2000 : 0) +
            (RuntimeHelpers.IsReferenceOrContainsReferences<LocalExplicitRefs>() ? 4000 : 0));
    }

    public static int CrossScalarFloatUnion(int x)
    {
        CrossUnion u = default;
        u.LoFloat = (float)(x & 0x7FFF) + 0.5f;
        int fb = u.Lo;
        u.AsDouble = (double)(x & 0x3FFF) + 0.25;
        long db = u.Whole;
        u.Extra = unchecked((uint)(x + 5));
        u.Tail = unchecked((byte)(x ^ 0x3C));
        var copy = u;
        u = default;
        return Mix(fb, Mix((int)db, Mix((int)(db >> 32), Mix(copy.Mid, Mix((int)copy.Extra, Mix(copy.Tail, u.Lo))))));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedEmbeddedBox(ref LocalEmbeddingCross e, int x)
    {
        var box = new CrossTagBox(unchecked(x + 7), "emb");
        e.Prefix = x;
        e.Tag = box;
        e.Union = new CrossUnion(x, unchecked(x + 2));
        e.Refs.Text = "inner";
        e.Refs.Box = box;
        e.Refs.Leaf.Code = unchecked(x + 13);
        e.Refs.Leaf.Label = "sub";
        e.Refs.Inner.Left = unchecked(x + 17);
        e.Refs.Flag = x;
        return new WeakReference(box);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedEmbeddedArr(ref LocalEmbeddingCross e, int x)
    {
        var arr = new int[] { unchecked(x + 11) };
        e.Refs.Any = arr;
        e.Refs.Numbers = arr;
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunEmbeddedCycle(int x, ref int val, ref int err)
    {
        LocalEmbeddingCross outer = default;
        var wBox = SeedEmbeddedBox(ref outer, x);
        var wArr = SeedEmbeddedArr(ref outer, x);
        GC.Collect();
        if (!wBox.IsAlive || !wArr.IsAlive) { err = -1; return wBox; }
        var copy = outer;
        outer = default;
        GC.Collect();
        if (!wBox.IsAlive || !wArr.IsAlive) { err = -2; return wBox; }
        val = Mix(copy.Prefix, Mix(copy.Tag.Value, Mix(copy.Union.Mix(),
            Mix(((int[])copy.Refs.Any)[0], Mix(copy.Refs.Text.Length,
            Mix(copy.Refs.Box.Tag.Length, Mix(copy.Refs.Leaf.Code,
            Mix(copy.Refs.Leaf.Label.Length, Mix(copy.Refs.Inner.Left, copy.Refs.LowFlag)))))))));
        return wBox;
    }

    public static int CrossNestedAndLocalEmbed(int x)
    {
        int val = 0, err = 0;
        var wBox = RunEmbeddedCycle(x, ref val, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (wBox.IsAlive) return -3;
        return val;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedCrossRefsBox(ref CrossExplicitRefs r, int x)
    {
        var box = new CrossTagBox(unchecked(x + 29), "crossbox");
        CrossUnion nestedBox = new CrossUnion(x, unchecked(x ^ 3));
        r.Any = nestedBox; // boxed CrossUnion stored inside object field!
        r.Text = "cross-refs";
        r.Box = box;
        r.Leaf.Code = unchecked(x + 31);
        r.Leaf.Label = "cleaf";
        r.Inner.Left = unchecked(x + 37);
        r.Inner.RightFloat = 1.25f;
        r.Inner.Extra = 9;
        r.Flag = x;
        return new WeakReference(box);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedCrossRefsArr(ref CrossExplicitRefs r, int x)
    {
        var arr = new int[] { unchecked(x + 23) };
        r.Numbers = arr;
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBoxedCrossRefs(object boxed)
    {
        ref CrossExplicitRefs unboxedRef = ref Unsafe.Unbox<CrossExplicitRefs>(boxed);
        int fromBoxedUnion = ((CrossUnion)unboxedRef.Any).Mix();
        int ans = Mix(fromBoxedUnion, Mix(unboxedRef.Text.Length, Mix(unboxedRef.Numbers[0],
            Mix(unboxedRef.Box.Value, Mix(unboxedRef.Leaf.Code, Mix(unboxedRef.Inner.Left,
            Mix(unboxedRef.LowFlag, unboxedRef.HighByte)))))));
        unboxedRef = default;
        return ans;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunCrossRefsCycle(int x, ref int ans, ref int err)
    {
        CrossExplicitRefs r = default;
        var wBox = SeedCrossRefsBox(ref r, x);
        var wArr = SeedCrossRefsArr(ref r, x);
        object boxed = r;
        r = default;
        GC.Collect();
        if (!wArr.IsAlive || !wBox.IsAlive) { err = -1; return wBox; }
        ans = ReadBoxedCrossRefs(boxed);
        return wBox;
    }

    public static int CrossRefsGcLiveness(int x)
    {
        int ans = 0, err = 0;
        var wBox = RunCrossRefsCycle(x, ref ans, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (wBox.IsAlive) return -2;
        return ans;
    }

    public static int CrossBoxUnboxTwinIdentity(int x)
    {
        var a = new CrossUnion(x, unchecked(x + 5));
        var b = new CrossUnion(x, unchecked(x + 5));
        var twin = new Other.CrossUnion(x, unchecked(x + 5));
        object oa = a, ob = b, ot = twin;

        int flags = 0;
        if (oa is CrossUnion && !(oa is Other.CrossUnion)) flags |= 1;
        if (ot is Other.CrossUnion && !(ot is CrossUnion)) flags |= 2;
        if (oa.Equals(ob) && !object.ReferenceEquals(oa, ob)) flags |= 4;
        if (!oa.Equals(ot)) flags |= 8;

        ref CrossUnion ra = ref Unsafe.Unbox<CrossUnion>(oa);
        ra.Lo = unchecked(ra.Lo + 11);
        if (!oa.Equals(ob)) flags |= 16;

        int casts = 0;
        try { _ = (CrossUnion)ot; } catch (InvalidCastException) { casts |= 1; }
        try { _ = Unsafe.Unbox<CrossUnion>(ot); } catch (InvalidCastException) { casts |= 2; }
        try { _ = (Other.CrossUnion)oa; } catch (InvalidCastException) { casts |= 4; }
        if (casts != 7) return -1;

        var u1 = (CrossUnion)oa;
        var u2 = (Other.CrossUnion)ot;
        return Mix(flags, Mix(u1.Mix(), Mix(u2.Mix(), oa.ToString().Length)));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedCrossArray(CrossExplicitRefs[] arr, int x)
    {
        var box = new CrossTagBox(unchecked(x + 41), "arr");
        arr[0].Box = box;
        arr[0].Text = "elem0";
        arr[0].Numbers = new int[] { x };
        arr[0].Flag = x;
        return new WeakReference(box);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunCrossArrayCycle(int x, ref int rVal, ref int err)
    {
        var rArr = new CrossExplicitRefs[3];
        var w = SeedCrossArray(rArr, x);
        Array.Copy(rArr, 0, rArr, 2, 1);
        Array.Clear(rArr, 0, 1);
        // Box a cross-assembly explicit struct into an object[] and verify GC liveness.
        var objArr = new object[] { rArr[2] };
        Array.Clear(rArr, 0, rArr.Length);
        GC.Collect();
        if (!w.IsAlive) { err = -1; return w; }
        var recovered = (CrossExplicitRefs)objArr[0];
        rVal = Mix(recovered.Box.Value, Mix(recovered.Text.Length, recovered.Numbers[0]));
        objArr[0] = null;
        return w;
    }

    public static int CrossArrayOpsAndGc(int x)
    {
        var uArr = new CrossUnion[3];
        uArr[0] = new CrossUnion(x, unchecked(x + 1));
        uArr[1] = new CrossUnion(unchecked(x + 2), unchecked(x + 3));
        Array.Copy(uArr, 0, uArr, 1, 2);
        var uClone = (CrossUnion[])uArr.Clone();
        int uSum = CrossOps.SumArray(uClone);

        int rVal = 0, err = 0;
        var w = RunCrossArrayCycle(x, ref rVal, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (w.IsAlive) return -2;
        return Mix(uSum, rVal);
    }

    public static int CrossConstructorsAndMethods(int x)
    {
        var u = CrossOps.Make(x);
        CrossOps.Mutate(ref u, 7);
        int m1 = CrossOps.ReadMix(u);
        int m2 = u.Mix();
        int m3 = CrossOps.BoxRoundtrip(u);
        var seed = default(CrossExplicitRefs);
        seed.Flag = unchecked(x + 19);
        seed.Inner.Left = unchecked(x ^ 23);
        int m4 = CrossOps.GcSurvive(seed, x);
        return Mix(m1, Mix(m2, Mix(m3, m4)));
    }

    public static int CrossSizeAndRefQuery(int x)
    {
        return unchecked(x +
            Unsafe.SizeOf<CrossUnion>() +
            Unsafe.SizeOf<CrossRefOddSize>() * 10 +
            Unsafe.SizeOf<CrossExplicitRefs>() * 100 +
            (RuntimeHelpers.IsReferenceOrContainsReferences<CrossUnion>() ? 1000 : 0) +
            (RuntimeHelpers.IsReferenceOrContainsReferences<CrossRefOddSize>() ? 2000 : 0) +
            (RuntimeHelpers.IsReferenceOrContainsReferences<CrossExplicitRefs>() ? 4000 : 0));
    }

    // Refusal entries (never included in positive Main run; run individually with Control recovery).
    public static int RefuseLocalRefOverScalar(int x) { BadLocalRefOverScalar v = default; v.I = x; return v.I; }
    public static int RefuseLocalRefOverScalarPartial(int x) { BadLocalRefOverScalarPartial v = default; v.I = x; return v.I; }
    public static int RefuseLocalRefOverRef(int x) { BadLocalRefOverRef v = default; v.A = "a"; return v.B == null ? x : 1; }
    public static int RefuseLocalRefOverRefObjStr(int x) { BadLocalRefOverRefObjStr v = default; v.A = "a"; return v.B.Length + x; }
    public static int RefuseLocalRefMisaligned4(int x) { BadLocalRefMisaligned4 v = default; return v.O == null ? x : 1; }
    public static int RefuseLocalRefMisaligned1(int x) { BadLocalRefMisaligned1 v = default; return v.S == null ? x : 1; }
    public static int RefuseLocalNestedMisaligned(int x) { BadLocalNestedMisaligned v = default; return v.Leaf.Tag + x; }
    public static int RefuseLocalScalarOverNestedRef(int x) { BadLocalScalarOverNestedRef v = default; v.Raw0 = x; return (int)v.Raw0; }
    public static int RefuseLocalArrayRefOverRef(int x) { var a = new BadLocalRefOverRef[1]; return a.Length + x; }
    public static int RefuseCrossRefOverScalar(int x) { BadCrossRefOverScalar v = default; v.Scalar = x; return v.Scalar; }
    public static int RefuseCrossRefOverRef(int x) { BadCrossRefOverRef v = default; v.First = "a"; return v.Second == null ? x : 1; }
    public static int RefuseCrossRefMisaligned(int x) { BadCrossRefMisaligned v = default; return v.Misaligned == null ? x : 1; }
    public static int RefuseCrossNestedMisaligned(int x) { BadCrossNestedMisaligned v = default; return v.Leaf.Code + x; }
    public static int RefuseCrossArrayRefOverScalar(int x) { var a = new BadCrossRefOverScalar[1]; return a.Length + x; }

    public static void Main()
    {
        var positive = new Func<int, int>[] {
            Control,
            LocalScalarFloatUnion,
            LocalNestedOverlapCopy,
            LocalGcWriteBarrierAndCollect,
            LocalBoxUnboxMutate,
            LocalBoxedEqualsAndObjectOps,
            LocalArrayOpsAndGc,
            LocalSizeAndRefQuery,
            CrossScalarFloatUnion,
            CrossNestedAndLocalEmbed,
            CrossRefsGcLiveness,
            CrossBoxUnboxTwinIdentity,
            CrossArrayOpsAndGc,
            CrossConstructorsAndMethods,
            CrossSizeAndRefQuery,
        };
        foreach (var test in positive)
        {
            Console.Write("ExplicitStructCases\t" + test.Method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
    }
}
