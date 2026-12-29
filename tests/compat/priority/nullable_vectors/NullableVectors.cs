using System;

public static class NullableVectors
{
    private static int? Fetch(int?[] values, int i) => values[i];

    private static int?[] Fill(int?[] values, int? value)
    {
        values[1] = value;
        return values;
    }

    private static long? Change(long?[] values, long? value)
    {
        long? prior = values[1];
        values[1] = value;
        return prior;
    }

    public static int Copy(int x)
    {
        int?[] values = new int?[2];
        values[1] = x;
        int? copy = values[1];
        return copy.GetValueOrDefault(~x);
    }

    public static int Parameter(int x)
    {
        int?[] values = new int?[2];
        values[1] = x;
        int? item = Fetch(values, 1);
        int? empty = Fetch(values, 0);
        return unchecked(item.Value + empty.GetValueOrDefault(11));
    }

    public static int Return(int x)
    {
        int?[] values = new int?[2];
        int?[] alias = Fill(values, x);
        int? prior = alias[1];
        Fill(alias, null);
        return unchecked(prior.Value + Fetch(values, 1).GetValueOrDefault(17));
    }

    public static int Element(int x)
    {
        int?[] values = new int?[2];
        values[0] = x;
        return values[0].HasValue && !values[1].HasValue
            ? unchecked(values[0].Value + values[1].GetValueOrDefault(13)) : 19;
    }

    public static int Reset(int x)
    {
        int?[] values = new int?[1];
        values[0] = x;
        int? prior = values[0];
        values[0] = null;
        return unchecked(prior.Value + (values[0].HasValue ? 7 : values[0].GetValueOrDefault(-23)));
    }

    public static int Wide(int x)
    {
        long?[] values = new long?[2];
        long n = ((long)x << 32) | (uint)~x;
        long? empty = Change(values, n);
        long? old = Change(values, 0L);
        if (empty.HasValue || old.Value != n || !values[1].HasValue || values[1].Value != 0L)
            return 19;
        values[1] = default;
        return unchecked((int)(old.Value >> 32) + (int)values[1].GetValueOrDefault(-31L));
    }

    public static int Missing(int x)
    {
        int?[] values = new int?[1];
        try { return values[0].Value; }
        catch (InvalidOperationException)
        {
            values[0] = x;
            return unchecked(values[0].Value - 41);
        }
    }

    public static int Bounds(int x)
    {
        int?[] values = new int?[1];
        values[0] = x;
        try { values[(x & 1) == 0 ? 1 : -1] = default; }
        catch (IndexOutOfRangeException) { return unchecked(values[0].Value + 43); }
        return 0;
    }

    public static int NullArray(int x)
    {
        try { return Fetch(null, x).GetValueOrDefault(); }
        catch (NullReferenceException) { return unchecked(x - 47); }
    }

    private static int Install(int?[] values, int x)
    {
        int?[] scratch = new int?[1];
        scratch[0] = x;
        values[1] = scratch[0];
        GC.Collect();
        return ~x;
    }

    public static int Nested(int x)
    {
        int?[] values = new int?[2];
        // The receiver is evaluated before Install mutates the same element.
        return values[1].GetValueOrDefault(Install(values, x));
    }

    public static int Zero(int x)
    {
        long?[] values = new long?[2];
        values[1] = 0;
        return !values[0].HasValue && values[1].HasValue && values[0].GetValueOrDefault() == 0
            ? unchecked(x + (int)values[1].GetValueOrDefault(7)) : ~x;
    }

    public static int Alias(int x)
    {
        int?[] values = new int?[2];
        ref int? current = ref values[1];
        current = x;
        int? copy = current;
        Fill(values, null);
        return unchecked(copy.Value + current.GetValueOrDefault(61));
    }

    public static int WideAlias(int x)
    {
        long?[] values = new long?[2];
        ref long? cell = ref values[1];
        long n = ((long)x << 32) | 0x80000000L;
        cell = n;
        long? previous = cell;
        Change(values, null);
        if (cell.HasValue || previous.Value != n) return ~x;
        cell = 0L;
        return values[1].HasValue && values[1].Value == 0 ? unchecked(x + 67) : ~x;
    }

    public static int NullElement(int x)
    {
        int?[] values = x == 0 ? new int?[1] : null;
        try { return values[0].GetValueOrDefault(71); }
        catch (NullReferenceException) { return unchecked(x - 73); }
    }

    public static int Empty(int x)
    {
        long?[] values = new long?[0];
        try { return (int)values[x].GetValueOrDefault(79); }
        catch (IndexOutOfRangeException) { return values.Length + (x ^ 83); }
    }
}
