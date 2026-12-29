#nullable disable
using System;

public static class NullableCases
{
    public static int Construct(int x)
    {
        int? value = new int?(x);
        int? absent = default;
        return value.HasValue && !absent.HasValue ? value.Value : 19;
    }

    public static int Defaults(int x)
    {
        int? value = x < 0 ? null : x;
        return unchecked(value.GetValueOrDefault() * 7 + value.GetValueOrDefault(~x));
    }

    public static int Missing(int x)
    {
        int? value = x > 0 ? x : null;
        try { return value.Value; }
        catch (InvalidOperationException) { return 71; }
    }

    public static int CopyReset(int x)
    {
        int? source = x;
        int? copy = source;
        source = null;
        return unchecked(copy.Value * 3 + source.GetValueOrDefault(17));
    }

    public static int Compare(int x)
    {
        int? first = x < 0 ? null : x;
        int? second = x > 0 ? null : x;
        return Nullable.Compare(first, second) + Nullable.Compare(first, (int?)~x) * 3
             + Nullable.Compare((int?)null, (int?)null) * 5
             + (Nullable.Equals(first, second) ? 7 : 0)
             + (Nullable.Equals(first, (int?)null) ? 11 : 0);
    }

    public static int Lifted(int x)
    {
        int? lhs = x == 0 ? null : x;
        int? rhs = x == 1 ? null : ~x;
        int? result = unchecked(lhs + rhs * 7);
        return result.GetValueOrDefault(13) ^ (lhs < rhs ? 43 : 0);
    }

    public static int BoxRoundTrip(int x)
    {
        int? value = x < 0 ? null : x;
        object box = value;
        int? copy = (int?)box;
        return unchecked(copy.GetValueOrDefault(11) + (box is null ? 29 : (int)box));
    }

    public static int BadBox(int x)
    {
        object box = x < 0 ? (object)true : x;
        try { return ((int?)box).GetValueOrDefault(); }
        catch (InvalidCastException) { return 31; }
    }

    public static int EqualsObject(int x)
    {
        int? value = x < 0 ? null : x;
        object box = value;
        return (value.Equals(null) ? 1 : 0) | (value.Equals(box) ? 2 : 0)
             | (value.Equals((object)x) ? 4 : 0) | (value.Equals((object)true) ? 8 : 0);
    }

    public static int Hash(int x)
    {
        int? value = x == 1 ? null : x;
        return value.GetHashCode();
    }

    public static int Text(int x)
    {
        int? value = x == 1 ? null : x;
        string text = value.ToString();
        int hash = 0;
        for (int i = 0; i < text.Length; i++)
            hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int ValueRef(int x)
    {
        int? value = x < 0 ? null : x;
        ref readonly int item = ref Nullable.GetValueRefOrDefaultRef(in value);
        int old = item;
        value = ~x;
        return unchecked(old * 7 + item);
    }

    public static int Underlying(int x)
    {
        return (Nullable.GetUnderlyingType(typeof(int?)) is null ? 1 : 0)
             + (Nullable.GetUnderlyingType(typeof(int)) is null ? 2 : 0)
             + (Nullable.GetUnderlyingType(Nullable.GetUnderlyingType(typeof(int?))) is null ? 4 : 0)
             + x;
    }

    public static int UnderlyingNull(int x)
    {
        try { return Nullable.GetUnderlyingType(null) is null ? 1 : 0; }
        catch (ArgumentNullException) { return x; }
    }
}
