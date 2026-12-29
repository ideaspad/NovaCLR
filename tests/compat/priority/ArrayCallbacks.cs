#nullable disable
using System;

public static class ArrayCallbackCases
{
    private sealed class Visitor
    {
        public int Calls;
        public int Total;
        public int Key;
        public int[] Source;

        public void Record(int value)
        {
            ++Calls;
            Total = unchecked(Total * 17 + value);
        }

        public bool Match(int value)
        {
            Record(value);
            return value == Key;
        }

        public bool Mutate(int value)
        {
            Source[Calls] = unchecked(value + 19);
            ++Calls;
            return true;
        }

        public int Convert(int value)
        {
            Record(value);
            return unchecked(value * 3 + Key);
        }

        public int Compare(int a, int b)
        {
            Total = unchecked(Total * 23 + a * 11 + b);
            if (a < b) return -1;
            return a == b ? 0 : 1;
        }

        public bool ThrowOnKey(int value)
        {
            if (value == Key) throw new FormatException();
            Record(value);
            return false;
        }

        public int ThrowComparison(int a, int b)
        {
            throw new FormatException();
        }
    }

    private static int[] Values(int x)
    {
        int[] values = new int[5];
        values[0] = 17;
        values[1] = x;
        values[2] = -3;
        values[3] = x;
        values[4] = 23;
        return values;
    }

    public static int ShortCircuit(int x)
    {
        int[] a = Values(x);
        var target = new Visitor { Key = x };
        Predicate<int> match = target.Match;
        int value = Array.Exists(a, match) ? 1 : 0;
        if (Array.TrueForAll(a, match)) value ^= 2;
        int first = Array.Find(a, match);
        int last = Array.FindLast(a, match);
        target.Key = 99;
        value += Array.Find(a, match) + Array.FindLast(a, match);
        return unchecked(value + 3 * first + 5 * last + 7 * target.Calls + target.Total);
    }

    public static int IndexRanges(int x)
    {
        int[] a = Values(x);
        var target = new Visitor { Key = x };
        Predicate<int> match = target.Match;
        int result = Array.FindIndex(a, match) + 3 * Array.FindIndex(a, 2, match)
                   + 5 * Array.FindIndex(a, 2, 1, match);
        result += 7 * Array.FindLastIndex(a, match) + 11 * Array.FindLastIndex(a, 2, match)
                + 13 * Array.FindLastIndex(a, 4, 1, match);
        return unchecked(result + 17 * target.Total);
    }

    public static int ForEachAndConvert(int x)
    {
        var visitor = new Visitor { Key = x };
        int[] a = Values(x);
        int[] converted = Array.ConvertAll<int, int>(a, visitor.Convert);
        Array.ForEach(converted, visitor.Record);
        int[] matches = Array.FindAll(a, visitor.Match);
        converted[0] ^= 53;
        return unchecked(matches.Length + 3 * matches[0] + 5 * a[0] + converted[0] +
                         7 * visitor.Total + 11 * visitor.Calls);
    }

    public static int Mutations(int x)
    {
        var visitor = new Visitor { Source = Values(x) };
        int one = Array.Find(visitor.Source, visitor.Mutate);
        visitor.Calls = 0;
        int[] all = Array.FindAll(visitor.Source, visitor.Mutate);
        return unchecked(one + 3 * all[0] + 5 * all[1] + 7 * all[4]);
    }

    public static int Empty(int x)
    {
        int[] e = Array.Empty<int>();
        var visitor = new Visitor { Key = x };
        Predicate<int> match = visitor.Match;
        int result = Array.Exists(e, match) ? 1 : 0;
        if (Array.TrueForAll(e, match)) result |= 2;
        if (Array.FindAll(e, match) == Array.FindAll(e, match)) result |= 4;
        if (Array.FindAll(e, match) != e) result |= 8;
        if (Array.ConvertAll<int, int>(e, visitor.Convert) != e) result |= 16;
        if (Array.FindLastIndex(e, -1, 0, match) == -1) result |= 32;
        if (Array.FindIndex(e, 0, 0, match) == -1) result |= 64;
        Array.ForEach(e, visitor.Record);
        return unchecked(result + visitor.Calls + x);
    }

    public static int InvalidRanges(int x)
    {
        int[] a = Values(x);
        var visitor = new Visitor();
        int result = x;
        try { Array.FindIndex(a, -1, 0, null); } catch (ArgumentOutOfRangeException) { result ^= 1; }
        try { Array.FindLastIndex(a, -1, 0, null); } catch (ArgumentNullException) { result ^= 2; }
        try { Array.FindIndex(a, 1, int.MaxValue, visitor.Match); }
        catch (ArgumentOutOfRangeException) { result ^= 4; }
        try { Array.FindLastIndex(Array.Empty<int>(), 0, visitor.Match); }
        catch (ArgumentOutOfRangeException) { result ^= 8; }
        try { Array.Exists<int>(null, visitor.Match); } catch (ArgumentNullException) { result ^= 16; }
        try { Array.ConvertAll<int, int>(a, null); } catch (ArgumentNullException) { result ^= 32; }
        try { Array.ForEach(a, null); } catch (ArgumentNullException) { result ^= 64; }
        return result ^ visitor.Calls;
    }

    public static int Comparison(int x)
    {
        var visitor = new Visitor();
        int[] a = new int[26];
        for (int i = 0; i < a.Length; ++i) a[i] = unchecked((i * 13 + x) % 17 - 8);
        Array.Sort<int>(a, visitor.Compare);
        return unchecked(visitor.Total + a[0] * 3 + a[12] * 5 + a[25] * 7);
    }

    public static int Exceptions(int x)
    {
        var visitor = new Visitor { Key = x };
        int[] a = Values(x);
        int result = x;
        try { Array.Exists(a, visitor.ThrowOnKey); } catch (FormatException) { result ^= 1; }
        try { Array.Sort<int>(a, visitor.ThrowComparison); }
        catch (InvalidOperationException error) { if (error.InnerException != null) result ^= 2; }
        try { Array.Sort<int>(a, (Comparison<int>)null); } catch (ArgumentNullException) { result ^= 4; }
        return result ^ (visitor.Calls << 8);
    }

    public static int Resize(int x)
    {
        int[] a = null;
        Array.Resize(ref a, 0);
        int result = a == null ? 1 : 0;
        Array.Resize(ref a, 2);
        a[0] = x;
        a[1] = 19;
        int[] original = a;
        Array.Resize(ref a, 2);
        if (original == a) result |= 2;
        Array.Resize(ref a, 4);
        if (original != a && a[2] == 0 && a[3] == 0) result |= 4;
        original[0] ^= 19;
        Array.Resize(ref a, 1);
        try { Array.Resize(ref a, -1); } catch (ArgumentOutOfRangeException) { result |= 8; }
        return unchecked(result + 17 * a.Length + a[0] + original[0] * 3);
    }

    public static int CreateFromType(int x)
    {
        int[] lengths = new int[1];
        lengths[0] = 1 + (x & 3);
        var a = (int[])Array.CreateInstanceFromArrayType(lengths.GetType(), lengths[0]);
        var b = (int[])Array.CreateInstanceFromArrayType(a.GetType(), lengths);
        var c = (int[])Array.CreateInstanceFromArrayType(b.GetType(), lengths, new int[1]);
        a[0] = x;
        b[0] = ~x;
        return unchecked(a[0] + 3 * b[0] + 5 * c[0] + a.Length + 7 * b.Length + 11 * c.Length);
    }

    public static int InvalidArrayType(int x)
    {
        int[] a = new int[1];
        a[0] = 1;
        int result = x;
        try { Array.CreateInstanceFromArrayType(a.GetType(), -1); }
        catch (ArgumentOutOfRangeException) { result ^= 1; }
        try { Array.CreateInstanceFromArrayType(a.GetType(), new int[2]); }
        catch (ArgumentException) { result ^= 2; }
        try { Array.CreateInstanceFromArrayType(a.GetType(), a, a); }
        catch (ArgumentException) { result ^= 4; }
        try { Array.CreateInstanceFromArrayType(a.GetType(), a, null); }
        catch (ArgumentNullException) { result ^= 8; }
        try { Array.CreateInstanceFromArrayType(TypedReference.GetTargetType(__makeref(x)), 2); }
        catch (ArgumentException) { result ^= 16; }
        return result;
    }
}
