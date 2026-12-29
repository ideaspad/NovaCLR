using System;
using System.Linq;

public static class LinqCases
{
    private static int[] Build(int key)
    {
        if (key == -1) return null;
        if (key == 0) return new int[0];
        if (key == 2)
        {
            var values = new int[3];
            values[0] = -11;
            values[1] = key;
            values[2] = 17;
            return values;
        }
        if (key == 3 || key == 4 || key == 5)
        {
            var values = new int[3];
            values[0] = key == 4 ? int.MinValue : int.MaxValue;
            values[1] = key == 4 ? -1 : 1;
            values[2] = key == 5 ? -1 : 0;
            return values;
        }
        if (key == 6)
        {
            var values = new int[2];
            values[0] = key;
            values[1] = key;
            return values;
        }
        if (key == 9) return new int[1];
        if (key == 10)
        {
            var values = new int[3];
            values[0] = int.MinValue;
            values[1] = 19;
            values[2] = int.MaxValue;
            return values;
        }
        if (key == 11)
        {
            var values = new int[4];
            values[0] = int.MaxValue;
            values[1] = int.MaxValue;
            values[2] = -1;
            return values;
        }
        var single = new int[1];
        single[0] = key;
        return single;
    }

    public static int First(int x) => Enumerable.First(Build(x));
    public static int Last(int x) => Enumerable.Last(Build(x));
    public static int Single(int x) => Enumerable.Single(Build(x));
    public static int Count(int x) => Enumerable.Count(Build(x));
    public static int Any(int x) => Enumerable.Any(Build(x)) ? 1 : 0;
    public static int Sum(int x) => Enumerable.Sum(Build(x));
    public static int FirstOrDefault(int x) => Enumerable.FirstOrDefault(Build(x));
    public static int LastOrDefault(int x) => Enumerable.LastOrDefault(Build(x));
    public static int SingleOrDefault(int x) => Enumerable.SingleOrDefault(Build(x));
    public static int Contains(int x, int value) => Enumerable.Contains(Build(x), value) ? 1 : 0;
    public static int ElementAt(int x, int index) => Enumerable.ElementAt(Build(x), index);
    public static int ElementAtOrDefault(int x, int index) => Enumerable.ElementAtOrDefault(Build(x), index);
    public static int FirstOrDefault(int x, int value) => Enumerable.FirstOrDefault(Build(x), value);
    public static int LastOrDefault(int x, int value) => Enumerable.LastOrDefault(Build(x), value);
    public static int SingleOrDefault(int x, int value) => Enumerable.SingleOrDefault(Build(x), value);
    public static int Min(int x) => Enumerable.Min(Build(x));
    public static int Max(int x) => Enumerable.Max(Build(x));
    public static int LongCount(int x) => (int)Enumerable.LongCount(Build(x));
    public static int SequenceEqual(int x, int y) => Enumerable.SequenceEqual(Build(x), Build(y)) ? 1 : 0;

    public static int Average(int x)
    {
        double mean = Enumerable.Average(Build(x));
        int whole = (int)mean;
        int fraction = (int)((mean - whole) * 1048576.0);
        return unchecked(whole ^ (fraction * 131));
    }

    public static int ToArray(int x)
    {
        int[] source = Build(x);
        int[] copy = Enumerable.ToArray(source);
        if (copy.Length == 0) return 0;
        int result = copy.Length;
        for (int i = 0; i < copy.Length; ++i)
            result = unchecked(result * 31 + copy[i]);
        copy[0] = ~copy[0];
        return unchecked(result * 17 + source[0]);
    }

    public static int TryGetNonEnumeratedCount(int x)
    {
        int count = -777;
        return Enumerable.TryGetNonEnumeratedCount(Build(x), out count) ? count : -999;
    }

    public static int Caught(int x)
    {
        try
        {
            if (x == 3 || x == 4 || x == 5) return Sum(x);
            if (x == 10) return ElementAt(x, int.MaxValue);
            return Single(x);
        }
        catch (ArgumentNullException) { return -101; }
        catch (InvalidOperationException) { return -102; }
        catch (OverflowException) { return -103; }
        catch (ArgumentOutOfRangeException) { return -104; }
    }
}
