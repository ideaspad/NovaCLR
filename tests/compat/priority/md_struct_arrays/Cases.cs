extern alias Twin;

using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using MdDeps;
using Other = Twin::MdDeps;

public struct Inner
{
    public int Z;
    public short Bias;
}

public struct Point
{
    public int X;
    public int Y;
    public Inner Nested;
}

public struct RefPoint
{
    public int Id;
    public string Label;
    public int[] Data;
    public object Tag;
    public Inner Nested;
}

public struct Box<T>
{
    public int Key;
    public T Value;
}

public struct Pair<T1, T2>
{
    public T1 First;
    public T2 Second;

    public Pair(T1 first, T2 second)
    {
        First = first;
        Second = second;
    }
}

public static class MdStructArrayCases
{
    private static int Mix(int a, int b) => unchecked(a * 31 + b);

    public static int Control(int x) => x ^ 0x2468;

    // 1. int[,,] rank-3: newobj, Get, Set, Address, dimension queries, Array.Copy across frames, Array.Clear, exceptions
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MutateInt3Ref(ref int slot, int add)
    {
        slot = unchecked(slot + add);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CopyInt3AcrossFrames(int[,,] src, int[,,] dst)
    {
        Array.Copy(src, 3, dst, 2, 10);
    }

    public static int IntRank3Full(int x)
    {
        var a = new int[2, 3, 4];
        a[0, 0, 3] = x;                  // linear 3
        a[0, 2, 1] = unchecked(x + 7);   // linear 9
        a[1, 0, 0] = unchecked(x ^ 13);  // linear 12
        MutateInt3Ref(ref a[0, 2, 1], 5);

        var b = new int[2, 3, 4];
        CopyInt3AcrossFrames(a, b);
        Array.Clear(a, 2, 11);

        int dims = Mix(b.Rank, Mix(b.Length, Mix((int)b.LongLength,
            Mix(b.GetLength(0), Mix(b.GetLength(1), Mix(b.GetLength(2),
            Mix(b.GetLowerBound(2), b.GetUpperBound(2))))))));

        // Overlapping self-copy on int[,,]
        Array.Copy(b, 2, b, 3, 10);

        int zero = 0;
        var empty = new int[2, 0, 3];
        if (empty.Rank == 3 && empty.Length == 0 && empty.LongLength == 0L &&
            empty.GetLength(1) == 0 && empty.GetLowerBound(1) == 0 && empty.GetUpperBound(1) == -1) zero |= 1;
        try { _ = empty[0, 0, 0]; } catch (IndexOutOfRangeException) { zero |= 2; }

        int ex = 0;
        try { _ = b[2, 0, 0]; } catch (IndexOutOfRangeException) { ex |= 1; }
        try { _ = b[0, -1, 0]; } catch (IndexOutOfRangeException) { ex |= 2; }
        try { _ = b[0, 0, int.MaxValue]; } catch (IndexOutOfRangeException) { ex |= 4; }
        try { _ = b[int.MinValue, 0, 0]; } catch (IndexOutOfRangeException) { ex |= 8; }
        int neg = -1;
        try { _ = new int[2, neg, 4]; } catch (OverflowException) { ex |= 16; }
        var m2 = new int[4, 6];
        try { Array.Copy(b, m2, 4); } catch (RankException) { ex |= 32; }
        try { Array.Clear(b, -1, 1); } catch (IndexOutOfRangeException) { ex |= 64; }
        int[,,] nil = null;
        try { _ = nil[0, 0, 0]; } catch (NullReferenceException) { ex |= 128; }
        if (zero != 3 || ex != 255) return -1;

        return Mix(b[0, 0, 3], Mix(b[0, 2, 1], Mix(b[1, 0, 0], Mix(a[0, 2, 1], dims))));
    }

    // 2. Point[,] and Point[,,] (value-type with nested struct): ref writeback, nested field mutation, Copy/Clear, exceptions
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MutatePointRef(ref Point p, int dx, int dz)
    {
        p.X = unchecked(p.X + dx);
        p.Nested.Z = unchecked(p.Nested.Z + dz);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MutateInnerRef(ref Inner inner, short db)
    {
        inner.Bias = unchecked((short)(inner.Bias + db));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CopyPoint2AcrossFrames(Point[,] src, Point[,] dst)
    {
        Array.Copy(src, 1, dst, 2, 4);
    }

    public static int PointMatrix2DAnd3D(int x)
    {
        var g = new Point[2, 3];
        g[0, 1] = new Point { X = x, Y = unchecked(x + 3), Nested = new Inner { Z = 5, Bias = 2 } };
        g[1, 1].X = unchecked(x ^ 11);
        g[1, 1].Nested.Z = 9;
        MutatePointRef(ref g[0, 1], 7, 13);
        MutateInnerRef(ref g[0, 1].Nested, 4);

        var copy = new Point[2, 3];
        CopyPoint2AcrossFrames(g, copy);
        // Overlapping self-copy
        Array.Copy(copy, 2, copy, 1, 4);
        Array.Clear(g, 0, g.Length);

        var cube = new Point[2, 2, 3];
        cube[1, 0, 2] = copy[0, 1];
        ref Point alias = ref cube[1, 0, 2];
        alias.Y = unchecked(alias.Y + 19);
        alias.Nested.Z = unchecked(alias.Nested.Z + 3);
        var cube2 = new Point[2, 2, 3];
        Array.Copy(cube, cube2, cube.Length);
        Array.Clear(cube);

        int ex = 0;
        var v1 = new Point[6];
        try { Array.Copy(copy, cube2, 1); } catch (RankException) { ex |= 1; }
        try { Array.Copy(copy, v1, 1); } catch (RankException) { ex |= 2; }
        try { _ = cube2[2, 0, 0]; } catch (IndexOutOfRangeException) { ex |= 4; }
        try { _ = cube2[0, -1, 0]; } catch (IndexOutOfRangeException) { ex |= 8; }
        int neg = -1;
        try { _ = new Point[neg, 2]; } catch (OverflowException) { ex |= 16; }
        var z = new Point[0, 3];
        try { _ = z[0, 0]; } catch (IndexOutOfRangeException) { ex |= 32; }
        if (z.Rank != 2 || z.Length != 0 || z.GetUpperBound(0) != -1 || z.GetUpperBound(1) != 2) return -2;
        if (ex != 63) return -1;

        int d = Mix(cube2.Rank, Mix(cube2.Length, Mix((int)cube2.LongLength,
            Mix(cube2.GetLength(2), Mix(cube2.GetLowerBound(1), cube2.GetUpperBound(2))))));
        return Mix(cube2[1, 0, 2].X, Mix(cube2[1, 0, 2].Y, Mix(cube2[1, 0, 2].Nested.Z,
            Mix(cube2[1, 0, 2].Nested.Bias, Mix(g[0, 1].X, Mix(cube[1, 0, 2].Y, d))))));
    }

    // 3. RefPoint[,] and RefPoint[,,]: GC rooting across GC.Collect + interior ref survival + reclamation on Clear/overwrite
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedRefPointCell(RefPoint[,] m, int r, int c, int x)
    {
        var arr = new int[] { x, unchecked(x + 5) };
        m[r, c].Id = x;
        m[r, c].Label = "ref-cell";
        m[r, c].Data = arr;
        m[r, c].Tag = arr;
        m[r, c].Nested.Z = 21;
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int MutateInteriorWhileArrayDropped(ref RefPoint cell, int add)
    {
        GC.Collect();
        cell.Id = unchecked(cell.Id + add);
        cell.Nested.Z = unchecked(cell.Nested.Z + 1);
        return Mix(cell.Id, Mix(cell.Label.Length, Mix(cell.Data[0], Mix(((int[])cell.Tag)[1], cell.Nested.Z))));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunRefPointCycle(int x, ref int score, ref int err)
    {
        var m = new RefPoint[2, 3];
        var w0 = SeedRefPointCell(m, 1, 2, x);
        var w1 = SeedRefPointCell(m, 0, 1, unchecked(x + 3));
        GC.Collect();
        if (!w0.IsAlive || !w1.IsAlive) { err = -1; return w0; }

        var dst = new RefPoint[2, 3];
        Array.Copy(m, 1, dst, 0, 5);
        int s1 = MutateInteriorWhileArrayDropped(ref dst[1, 1], 9);

        // Overwrite m[0,1] and clear dst[0,0] -> w1 must be reclaimed while w0 stays live!
        m[0, 1] = default;
        Array.Clear(dst, 0, 1);
        GC.Collect();
        if (!w0.IsAlive || w1.IsAlive) { err = -2; return w0; }

        // Clear all copies -> w0 reclaimed after frame returns!
        Array.Clear(m);
        Array.Clear(dst);
        score = s1;
        return w0;
    }

    public static int RefPointMatrixGcAndReclaim(int x)
    {
        int score = 0, err = 0;
        var w0 = RunRefPointCycle(x, ref score, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (w0.IsAlive) return -3;
        return score;
    }

    // 4. 1-arg generic struct matrices: Box<int>[,], Box<string>[,], Box<string>[,,] + GC + Copy/Clear + Type identity
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MutateBoxRef(ref Box<string> cell, int add)
    {
        GC.Collect();
        cell.Key = unchecked(cell.Key + add);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CopyBox3(Box<string>[,,] src, Box<string>[,,] dst)
    {
        Array.Copy(src, 1, dst, 0, 7);
    }

    public static int GenericBox1Matrices(int x)
    {
        var mi = new Box<int>[2, 3];
        mi[1, 2].Key = x;
        mi[1, 2].Value = unchecked(x + 11);
        ref Box<int> ri = ref mi[1, 2];
        ri.Value = unchecked(ri.Value + 5);
        var miCopy = (Box<int>[,])mi.Clone();
        Array.Clear(mi);

        var ms = new Box<string>[2, 2, 2];
        ms[1, 0, 1].Key = x;
        ms[1, 0, 1].Value = "box3d";
        MutateBoxRef(ref ms[1, 0, 1], 13);
        var ms2 = new Box<string>[2, 2, 2];
        CopyBox3(ms, ms2);
        Array.Clear(ms);
        GC.Collect();

        int flags = 0;
        if (miCopy.GetType() == typeof(Box<int>[,]) && miCopy.GetType() != typeof(Box<string>[,])) flags |= 1;
        if (ms2.GetType() == typeof(Box<string>[,,]) && ms2.GetType() != typeof(Box<string>[,])) flags |= 2;
        object erased = ms2;
        if (erased is Box<string>[,,] && !(erased is Box<int>[,,]) && !(erased is Box<string>[,])) flags |= 4;
        var castBack = (Box<string>[,,])erased;
        try { _ = (Box<int>[,,])erased; } catch (InvalidCastException) { flags |= 8; }
        var ms1d = new Box<string>[8];
        try { Array.Copy(ms2, ms1d, 1); } catch (RankException) { flags |= 16; }
        var mi3 = new Box<int>[2, 2, 2];
        try { Array.Copy(ms2, mi3, 1); } catch (ArrayTypeMismatchException) { flags |= 32; }
        if (flags != 63) return -1;

        return Mix(miCopy[1, 2].Key, Mix(miCopy[1, 2].Value, Mix(mi[1, 2].Value,
            Mix(castBack[1, 0, 0].Key, Mix(castBack[1, 0, 0].Value.Length,
            Mix(castBack.Rank, Mix(castBack.Length, castBack.GetUpperBound(2))))))));
    }

    // 5. 2-arg generic struct matrices: Pair<int, string>[,] & Pair<int, string>[,,] + ctor + ref writeback + Copy/Clear + identity
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MutatePairRef(ref Pair<int, string> slot, int delta)
    {
        GC.Collect();
        slot.First = unchecked(slot.First + delta);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CopyPair2AcrossFrames(Pair<int, string>[,] src, Pair<int, string>[,] dst)
    {
        Array.Copy(src, 1, dst, 0, 5);
    }

    public static int GenericPair2DAnd3D(int x)
    {
        var g = new Pair<int, string>[2, 3];
        g[0, 1] = new Pair<int, string>(x, "alpha");
        g[1, 2].First = unchecked(x + 9);
        g[1, 2].Second = "omega";
        MutatePairRef(ref g[1, 2], 7);
        GC.Collect();

        var g2 = new Pair<int, string>[2, 3];
        CopyPair2AcrossFrames(g, g2);
        Array.Clear(g, 0, g.Length);

        var cube = new Pair<int, string>[2, 2, 2];
        cube[1, 1, 0] = g2[1, 1]; // was g[1, 2]
        ref Pair<int, string> rc = ref cube[1, 1, 0];
        rc.First = unchecked(rc.First + 3);
        var cube2 = new Pair<int, string>[2, 2, 2];
        Array.Copy(cube, cube2, cube.Length);
        Array.Clear(cube);
        GC.Collect();

        int flags = 0;
        if (g2.GetType() == typeof(Pair<int, string>[,]) && g2.GetType() != typeof(Pair<string, int>[,])) flags |= 1;
        if (cube2.GetType() == typeof(Pair<int, string>[,,]) && cube2.GetType() != typeof(Pair<int, string>[,])) flags |= 2;
        object boxedGrid = g2;
        if (boxedGrid is Pair<int, string>[,] && !(boxedGrid is Pair<string, int>[,])) flags |= 4;
        try { _ = (Pair<string, int>[,])boxedGrid; } catch (InvalidCastException) { flags |= 8; }
        var swapped = new Pair<string, int>[2, 3];
        try { Array.Copy(g2, swapped, 1); } catch (ArrayTypeMismatchException) { flags |= 16; }
        try { Array.Copy(g2, cube2, 1); } catch (RankException) { flags |= 32; }
        try { _ = cube2[2, 0, 0]; } catch (IndexOutOfRangeException) { flags |= 64; }
        int neg = -1;
        try { _ = new Pair<int, string>[2, neg]; } catch (OverflowException) { flags |= 128; }
        if (flags != 255) return -1;

        var z = new Pair<int, string>[2, 0];
        if (z.Length != 0 || z.LongLength != 0L || z.GetUpperBound(1) != -1 || z.Rank != 2) return -2;

        return Mix(g2[0, 0].First, Mix(g2[0, 0].Second.Length,
            Mix(cube2[1, 1, 0].First, Mix(cube2[1, 1, 0].Second.Length,
            Mix(g[1, 2].First, Mix(cube2.Rank, Mix(cube2.Length, (int)cube2.LongLength)))))));
    }

    // 6. Pair<int, int[]>[,] GC liveness + reclamation across Array.Clear & overwrite
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedPairArrCell(Pair<int, int[]>[,] m, int r, int c, int x)
    {
        var arr = new int[] { x, unchecked(x + 17) };
        m[r, c] = new Pair<int, int[]>(x, arr);
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunPairArrGcCycle(int x, ref int val, ref int err)
    {
        var m = new Pair<int, int[]>[2, 2];
        var w0 = SeedPairArrCell(m, 0, 1, x);
        var w1 = SeedPairArrCell(m, 1, 1, unchecked(x + 5));
        GC.Collect();
        if (!w0.IsAlive || !w1.IsAlive) { err = -1; return w0; }

        var copy = new Pair<int, int[]>[2, 2];
        Array.Copy(m, copy, m.Length);
        val = Mix(copy[0, 1].First, Mix(copy[0, 1].Second[1], copy[1, 1].Second[0]));

        // Overwrite slot (1,1) in both arrays -> w1 reclaimed while w0 survives
        m[1, 1] = default;
        copy[1, 1] = default;
        GC.Collect();
        if (!w0.IsAlive || w1.IsAlive) { err = -2; return w0; }

        Array.Clear(m);
        Array.Clear(copy);
        return w0;
    }

    public static int GenericPairGcReclaim(int x)
    {
        int val = 0, err = 0;
        var w0 = RunPairArrGcCycle(x, ref val, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (w0.IsAlive) return -3;
        return val;
    }

    // 7. Cross-assembly struct matrices directly in caller: CrossPoint[,] & CrossPoint[,,] + Twin isolation
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MutateCrossPointRef(ref CrossPoint p, int delta)
    {
        p.X = unchecked(p.X + delta);
        p.Inner.Code = unchecked(p.Inner.Code + delta);
    }

    public static int CrossPoint2DAnd3DDirect(int x)
    {
        var g = new CrossPoint[2, 3];
        g[0, 2] = new CrossPoint(x, unchecked(x + 5), 11);
        g[1, 1].X = unchecked(x ^ 9);
        g[1, 1].Inner.Code = 17;
        MutateCrossPointRef(ref g[0, 2], 7);

        var copy = new CrossPoint[2, 3];
        Array.Copy(g, 2, copy, 0, 4);
        Array.Clear(g, 0, g.Length);

        var cube = new CrossPoint[2, 2, 2];
        cube[1, 0, 1] = copy[0, 0]; // was g[0, 2]
        ref CrossPoint rc = ref cube[1, 0, 1];
        rc.Y = unchecked(rc.Y + 3);
        var cube2 = new CrossPoint[2, 2, 2];
        Array.Copy(cube, cube2, cube.Length);
        Array.Clear(cube);

        // Twin assembly isolation!
        var twin = new Other.CrossPoint[2, 3];
        twin[0, 0] = new Other.CrossPoint(x, unchecked(x + 1), 2);
        int flags = 0;
        if (copy.GetType() == typeof(CrossPoint[,]) && copy.GetType() != typeof(Other.CrossPoint[,])) flags |= 1;
        if (twin.GetType() == typeof(Other.CrossPoint[,]) && twin.GetType() != typeof(CrossPoint[,])) flags |= 2;
        if (cube2.GetType() == typeof(CrossPoint[,,]) && cube2.GetType() != typeof(CrossPoint[,])) flags |= 4;
        object erased = copy;
        if (erased is CrossPoint[,] && !(erased is Other.CrossPoint[,])) flags |= 8;
        try { _ = (Other.CrossPoint[,])erased; } catch (InvalidCastException) { flags |= 16; }
        try { Array.Copy(copy, twin, 1); } catch (ArrayTypeMismatchException) { flags |= 32; }
        try { Array.Copy(copy, cube2, 1); } catch (RankException) { flags |= 64; }
        try { _ = cube2[2, 0, 0]; } catch (IndexOutOfRangeException) { flags |= 128; }
        int neg = -1;
        try { _ = new CrossPoint[neg, 2]; } catch (OverflowException) { flags |= 256; }
        if (flags != 511) return -1;

        int dims = Mix(cube2.Rank, Mix(cube2.Length, Mix((int)cube2.LongLength,
            Mix(cube2.GetLength(2), Mix(cube2.GetLowerBound(0), cube2.GetUpperBound(2))))));
        return Mix(cube2[1, 0, 1].Score(), Mix(twin[0, 0].Score(), Mix(g[0, 2].X, dims)));
    }

    // 8. Cross-assembly methods operating on CrossPoint[,] & CrossRefPoint[,] (audited in bcl_audit_host!)
    public static int CrossMatrixMethodCalls(int x)
    {
        var g = CrossMatrixOps.MakeGrid(x);
        CrossMatrixOps.MutateCell(g, 1, 2, 9);
        int s1 = CrossMatrixOps.SumGrid(g);
        var dst = new CrossPoint[2, 3];
        int s2 = CrossMatrixOps.CopyAndClear(g, dst);
        var rg = CrossMatrixOps.MakeRefGrid(x);
        int s3 = CrossMatrixOps.ReadRefGrid(rg);

        // Twin assembly method call side-by-side
        var tg = Other.CrossMatrixOps.MakeGrid(unchecked(x + 1));
        int s4 = Other.CrossMatrixOps.SumGrid(tg);
        return Mix(s1, Mix(s2, Mix(s3, s4)));
    }

    // 9. Cross-assembly RefPoint[,] GC liveness + reclamation across Clear/overwrite
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SeedCrossRefCell(CrossRefPoint[,] m, int r, int c, int x)
    {
        var arr = new int[] { x, unchecked(x + 23) };
        m[r, c].Tag = x;
        m[r, c].Label = "cross-gc";
        m[r, c].Data = arr;
        m[r, c].Extra = arr;
        m[r, c].Inner.Code = 29;
        return new WeakReference(arr);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference RunCrossRefGcCycle(int x, ref int ans, ref int err)
    {
        var m = new CrossRefPoint[2, 2];
        var w0 = SeedCrossRefCell(m, 1, 0, x);
        var w1 = SeedCrossRefCell(m, 0, 1, unchecked(x + 3));
        GC.Collect();
        if (!w0.IsAlive || !w1.IsAlive) { err = -1; return w0; }

        var copy = new CrossRefPoint[2, 2];
        Array.Copy(m, copy, m.Length);
        ref CrossRefPoint cell = ref copy[1, 0];
        cell.Tag = unchecked(cell.Tag + 5);
        ans = Mix(cell.Tag, Mix(cell.Label.Length, Mix(cell.Data[1], cell.Inner.Code)));

        m[0, 1] = default;
        copy[0, 1] = default;
        GC.Collect();
        if (!w0.IsAlive || w1.IsAlive) { err = -2; return w0; }

        Array.Clear(m);
        Array.Clear(copy);
        return w0;
    }

    public static int CrossRefMatrixGcReclaim(int x)
    {
        int ans = 0, err = 0;
        var w0 = RunCrossRefGcCycle(x, ref ans, ref err);
        if (err != 0) return err;
        GC.Collect();
        if (w0.IsAlive) return -3;
        return ans;
    }

    public static void Main()
    {
        var tests = new Func<int, int>[] {
            Control,
            IntRank3Full,
            PointMatrix2DAnd3D,
            RefPointMatrixGcAndReclaim,
            GenericBox1Matrices,
            GenericPair2DAnd3D,
            GenericPairGcReclaim,
            CrossPoint2DAnd3DDirect,
            CrossMatrixMethodCalls,
            CrossRefMatrixGcReclaim,
        };
        foreach (var test in tests)
        {
            Console.Write("MdStructArrayCases\t" + test.Method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
    }
}
