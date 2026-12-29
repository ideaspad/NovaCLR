using System;

public static class ArrayCases
{
    public static int Shape(int x)
    {
        int[] a = new int[x & 3];
        int value = ((Array)a).Length + 5 * (int)((Array)a).LongLength + 7 * a.Rank;
        value += 11 * a.GetLength(0) + 13 * (int)a.GetLongLength(0);
        value += 17 * a.GetLowerBound(0) + 19 * a.GetUpperBound(0);
        if (a.IsFixedSize) value += 23;
        if (a.IsReadOnly) value += 29;
        if (a.IsSynchronized) value += 31;
        if (a.SyncRoot == a) value += 37;
        return value ^ Array.MaxLength;
    }

    public static int CloneAndInitialize(int x)
    {
        int[] source = new int[2];
        source[0] = x;
        source[1] = 43;
        source.Initialize();
        int[] clone = (int[])source.Clone();
        clone[0] ^= 29;
        source[1] = 5;
        int[] empty = Array.Empty<int>();
        if (source == clone || empty == empty.Clone()) return -9;
        return unchecked(source[0] * 7 + clone[0] * 11 + source[1] * 13 + clone[1]);
    }

    public static int BoxedElements(int x)
    {
        int[] a = new int[4];
        int[] index = new int[1];
        index[0] = 2;
        a.SetValue(x, 0);
        a.SetValue(~x, 1L);
        a.SetValue((byte)(x & 255), index);
        object snapshot = a.GetValue(0);
        a.SetValue(null, 0);
        return unchecked((int)snapshot + 3 * a[0] + 5 * (int)a.GetValue(1L) + 7 * (int)a.GetValue(index));
    }

    public static int Copies(int x)
    {
        int[] a = new int[2];
        a[0] = x;
        a[1] = 17;
        int[] b = new int[6];
        a.CopyTo(b, 1);
        a.CopyTo(b, 3L);
        Array.ConstrainedCopy(b, 1, b, 2, 4);
        Array.Copy(b, a, 2L);
        Array.Copy(b, 2L, b, 0L, 3L);
        return unchecked(a[0] + a[1] * 3 + b[0] * 5 + b[1] * 7 + b[2] * 11 + b[5] * 13);
    }

    public static int ObjectSearch(int x)
    {
        int[] a = new int[4];
        a[0] = x;
        a[2] = x;
        object key = x;
        int value = Array.IndexOf(a, key) + 3 * Array.IndexOf(a, key, 1);
        value += 5 * Array.IndexOf(a, key, 1, 1) + 7 * Array.LastIndexOf(a, key);
        value += 11 * Array.LastIndexOf(a, key, 2) + 13 * Array.LastIndexOf(a, key, 1, 2);
        value += 17 * Array.LastIndexOf(Array.Empty<int>(), key, 5, 3);
        return value + 19 * Array.IndexOf(a, (object)(byte)0);
    }

    public static int SortedSearch(int x)
    {
        int[] a = new int[6];
        a[0] = 12;
        a[1] = x;
        a[2] = -7;
        a[3] = x;
        a[4] = int.MinValue;
        a[5] = 4;
        Array.Sort<int>(a, 1, 4);
        int value = Array.BinarySearch<int>(a, 1, 4, x);
        value = unchecked(value + 3 * a[1] + 5 * a[4]);
        Array.Sort((Array)a);
        value += 7 * Array.BinarySearch(a, (object)x);
        Array.Reverse(a);
        Array.Sort((Array)a, 1, 3);
        value += 11 * Array.BinarySearch(a, 1, 3, (object)3);
        Array.Sort<int>(a);
        return unchecked(value + 13 * Array.BinarySearch<int>(a, 3) + 17 * a[0] + 19 * a[5]);
    }

    public static int InvalidDimensions(int x)
    {
        int[] a = new int[1];
        int value = x;
        try { a.GetLength(1); } catch (IndexOutOfRangeException) { value ^= 1; }
        try { a.GetLongLength(-1); } catch (IndexOutOfRangeException) { value ^= 2; }
        try { a.GetLowerBound(int.MinValue); } catch (IndexOutOfRangeException) { value ^= 4; }
        try { a.GetUpperBound(int.MaxValue); } catch (IndexOutOfRangeException) { value ^= 8; }
        try { a.GetValue(new int[0]); } catch (ArgumentException) { value ^= 16; }
        try { a.SetValue(x, (int[])null); } catch (ArgumentNullException) { value ^= 32; }
        return value;
    }

    public static int DefaultComparers(int x)
    {
        int[] a = new int[6];
        a[0] = 5;
        a[1] = x;
        a[2] = -9;
        a[4] = x;
        a[5] = 17;
        Array.Sort<int>(a, 1, 4, null);
        int value = Array.BinarySearch<int>(a, 1, 4, x, null);
        Array.Sort<int>(a, (System.Collections.Generic.IComparer<int>)null);
        value += 3 * Array.BinarySearch<int>(a, 3, null);
        Array.Reverse(a);
        Array.Sort((Array)a, 1, 4, null);
        value += 5 * Array.BinarySearch(a, 1, 4, (object)x, null);
        Array.Sort((Array)a, (System.Collections.IComparer)null);
        value += 7 * Array.BinarySearch(a, (object)7, null);
        return unchecked(value + 11 * a[0] + 13 * a[5]);
    }

    public static int PairedSort(int x)
    {
        int[] keys = new int[39];
        int[] items = new int[41];
        for (int i = 0; i < keys.Length; ++i)
        {
            keys[i] = unchecked((x + i * 13) % 9);
            items[i] = i * 7;
        }
        Array.Sort<int, int>(keys, items, 2, 31);
        Array.Sort<int, int>(keys, items, 1, 16, null);
        Array.Sort<int, int>(keys, items);
        Array.Sort<int, int>(keys, items, null);
        Array.Reverse(keys);
        Array.Sort((Array)keys, items, 0, 17);
        Array.Sort((Array)keys, items, 15, 3, null);
        Array.Sort((Array)keys, items);
        Array.Sort((Array)keys, items, null);
        int hash = 0;
        for (int i = 0; i < keys.Length; ++i)
            hash = unchecked((hash * 31 + keys[i]) * 37 + items[i]);
        return hash ^ items[39] ^ items[40];
    }

    public static int PairedDuplicateKeys(int x)
    {
        // Equal keys make the partition order observable. Exercise even
        // lengths with repeated values and a symmetric run with deep splits.
        int[] keys = new int[424];
        int[] items = new int[keys.Length];
        for (int i = 0; i < keys.Length; ++i)
        {
            keys[i] = unchecked((i * 17 + x) % 9);
            items[i] = i;
        }
        Array.Sort<int, int>(keys, items, 0, 26);
        for (int i = 0; i < keys.Length; ++i)
            keys[i] = i > keys.Length / 2 ? keys.Length - i : i;
        Array.Sort((Array)keys, items);
        int hash = 0;
        for (int i = 0; i < keys.Length; ++i)
            hash = unchecked(hash * 31 + items[i]);
        return hash;
    }

    public static int PairedBounds(int x)
    {
        int[] keys = new int[3];
        keys[0] = 7;
        keys[1] = -1;
        keys[2] = x;
        int[] shortItems = new int[2];
        int value = 0;
        try { Array.Sort<int, int>(keys, shortItems); } catch (ArgumentException) { value ^= 1; }
        try { Array.Sort((Array)keys, shortItems, 3, 0); } catch (ArgumentException) { value ^= 2; }
        try { Array.Sort<int, int>(keys, shortItems, 0, -1); }
        catch (ArgumentOutOfRangeException) { value ^= 4; }
        value ^= keys[0] << 8;
        Array.Sort<int, int>(keys, null);
        return unchecked(value + keys[0] + keys[2] * 13);
    }

    public static int ReflectedVectors(int x)
    {
        int[] sizes = new int[1];
        sizes[0] = 1 + (x & 3);
        int[] a = (int[])Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), sizes[0]);
        int[] b = (int[])Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), sizes);
        int[] c = (int[])Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), sizes, new int[1]);
        sizes[0] = 0;
        a[0] = x;
        b[0] = ~x;
        return unchecked(a[0] + b[0] * 3 + c[0] * 5 + a.Length + b.Length * 7 + c.Length * 11);
    }

    public static int ReflectedInvalid(int x)
    {
        int value = x;
        try { Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), -1); }
        catch (ArgumentOutOfRangeException) { value ^= 1; }
        try { Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), new int[0]); }
        catch (ArgumentException) { value ^= 2; }
        try { Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), (int[])null); }
        catch (ArgumentNullException) { value ^= 4; }
        try { Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), new int[1], new int[2]); }
        catch (ArgumentException) { value ^= 8; }
        return value;
    }

    public static int InvalidRank(int x)
    {
        int[] a = new int[1];
        int value = x;
        try { a.GetValue(0, 0); } catch (ArgumentException) { value ^= 1; }
        try { a.GetValue(0, 0, 0); } catch (ArgumentException) { value ^= 2; }
        try { a.GetValue(0L, 0L); } catch (ArgumentException) { value ^= 4; }
        try { a.GetValue(0L, 0L, 0L); } catch (ArgumentException) { value ^= 8; }
        try { a.SetValue(x, 0, 0); } catch (ArgumentException) { value ^= 16; }
        try { a.SetValue(x, 0, 0, 0); } catch (ArgumentException) { value ^= 32; }
        try { a.SetValue(x, 0L, 0L); } catch (ArgumentException) { value ^= 64; }
        try { a.SetValue(x, 0L, long.MaxValue, 0L); }
        catch (ArgumentOutOfRangeException) { value ^= 128; }
        return value ^ a[0];
    }

    public static int InvalidRange(int x)
    {
        int[] a = new int[2];
        a[1] = x;
        int value = 0;
        try { a.CopyTo(null, long.MaxValue); } catch (ArgumentOutOfRangeException) { value ^= 1; }
        try { Array.Copy(a, a, long.MinValue); } catch (ArgumentOutOfRangeException) { value ^= 2; }
        try { Array.ConstrainedCopy(a, 0, a, 1, 2); } catch (ArgumentException) { value ^= 4; }
        try { a.GetValue(1L << 32); } catch (ArgumentOutOfRangeException) { value ^= 8; }
        try { a.SetValue(true, 1); } catch (ArgumentException) { value ^= 16; }
        try { Array.Sort(a, 1, int.MaxValue); } catch (ArgumentException) { value ^= 32; }
        try { Array.BinarySearch(a, -1, 0, x); } catch (ArgumentOutOfRangeException) { value ^= 64; }
        return value ^ a[1];
    }
}
