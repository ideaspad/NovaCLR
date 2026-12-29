using System;

public static class Arrays31Cases
{
    public static int LongIndicesRank(int x)
    {
        int[] a = new int[1];
        a[0] = x;
        long[] at = new long[2];
        at[0] = -1;
        at[1] = x < 0 ? long.MinValue : long.MaxValue;
        int result = 0;
        try { _ = a.GetValue(at); }
        catch (ArgumentOutOfRangeException) { result ^= 1; }
        catch (ArgumentException) { result ^= 2; }
        try { a.SetValue(~x, at); }
        catch (ArgumentOutOfRangeException) { result ^= 4; }
        catch (ArgumentException) { result ^= 8; }
        at[1] = 0;
        try { a.SetValue(~x, at); }
        catch (ArgumentOutOfRangeException) { result ^= 16; }
        catch (ArgumentException) { result ^= 32; }
        return result ^ a[0];
    }

    public static int MatrixIndicesRank(int x)
    {
        Array a = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), 2, 2);
        a.SetValue(x, 1, 1);
        long[] at = new long[3];
        at[2] = (long)int.MaxValue + 1;
        int result = 0;
        try { _ = a.GetValue(at); }
        catch (ArgumentOutOfRangeException) { result ^= 1; }
        catch (ArgumentException) { result ^= 2; }
        try { a.SetValue(~x, at); }
        catch (ArgumentOutOfRangeException) { result ^= 4; }
        catch (ArgumentException) { result ^= 8; }
        at[2] = 0;
        try { _ = a.GetValue(at); }
        catch (ArgumentOutOfRangeException) { result ^= 16; }
        catch (ArgumentException) { result ^= 32; }
        return result ^ (int)a.GetValue(1, 1);
    }

    public static int InvalidLengths(int x)
    {
        int result = x;
        int[] lengths = new int[2];
        lengths[1] = -1;
        try { _ = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), lengths); }
        catch (ArgumentOutOfRangeException) { result ^= 1; }
        long[] wide = new long[3];
        wide[2] = (long)int.MinValue - 1;
        try { _ = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), wide); }
        catch (ArgumentOutOfRangeException) { result ^= 2; }
        wide[2] = -1;
        try { _ = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), wide); }
        catch (ArgumentOutOfRangeException) { result ^= 4; }
        return result;
    }
}