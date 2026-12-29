using System;

public static class TypedRefCases
{
    public static int RoundTrip(int x) => (int)TypedReference.ToObject(__makeref(x))!;

    public static int Local(int x)
    {
        int copy = ~x;
        return (int)TypedReference.ToObject(__makeref(copy))!;
    }

    public static int Snapshot(int x)
    {
        object before = TypedReference.ToObject(__makeref(x))!;
        __refvalue(__makeref(x), int) = unchecked(x + 7);
        int after = (int)TypedReference.ToObject(__makeref(x))!;
        return unchecked(3 * (int)before + after);
    }

    private static int ReadAndWrite(ref int value)
    {
        __refvalue(__makeref(value), int) ^= 37;
        return (int)TypedReference.ToObject(__makeref(value))!;
    }

    public static int CallerAddress(int x)
    {
        int read = ReadAndWrite(ref x);
        return unchecked(read + 3 * x);
    }

    public static int SeparateBoxes(int x)
    {
        object first = TypedReference.ToObject(__makeref(x))!;
        object second = TypedReference.ToObject(__makeref(x))!;
        return first == second ? 0 : 1;
    }

    public static int LocalAlias(int x)
    {
        TypedReference address = __makeref(x);
        TypedReference copy = address;
        __refvalue(copy, int) = unchecked(x * 19 + 7);
        return unchecked((int)TypedReference.ToObject(address)! + x);
    }

    public static int LocalRebind(int x)
    {
        int other = ~x;
        TypedReference first = __makeref(x);
        TypedReference current = first;
        if (x < 0) current = __makeref(other);
        __refvalue(current, int) ^= 41;
        return unchecked((int)TypedReference.ToObject(first)! * 3 + other);
    }

    public static int ElementAlias(int x)
    {
        int[] values = new int[2];
        values[0] = x;
        values[1] = ~x;
        TypedReference element = __makeref(values[x & 1]);
        __refvalue(element, int) ^= 73;
        return unchecked((int)TypedReference.ToObject(element)! + values[0] * 7 + values[1]);
    }

    public static int TargetPresent(int x) =>
        TypedReference.GetTargetType(__makeref(x)) is null ? 0 : 1;

    public static int TypeHash(int x)
    {
        int other = ~x;
        TypedReference first = __makeref(x);
        TypedReference second = __makeref(other);
        // Type identity is process-local. Compare relationships, not raw hashes.
        int before = first.GetHashCode();
        __refvalue(first, int) ^= 73;
        if (before != first.GetHashCode()) return 1;
        if (before != second.GetHashCode()) return 2;
        return x;
    }

    public static int RejectEquals(int x)
    {
        TypedReference address = __makeref(x);
        object candidate = x < 0 ? null : x == 0 ? new object() : (object)x;
        try { return address.Equals(candidate) ? 1 : 0; }
        catch (NotSupportedException error)
        {
            return error.Message == "This feature is not implemented." ? error.HResult : 0;
        }
    }

    public static int TargetIdentity(int x)
    {
        int other = ~x;
        return (object)TypedReference.GetTargetType(__makeref(x)) ==
               (object)TypedReference.GetTargetType(__makeref(other)) ? 1 : 0;
    }

    public static int TokenIdentity(int x) =>
        (object)Type.GetTypeFromHandle(TypedReference.TargetTypeToken(__makeref(x)))! ==
        (object)TypedReference.GetTargetType(__makeref(x)) ? 1 : 0;

    public static int RejectSet(int x)
    {
        try
        {
            TypedReference.SetTypedReference(__makeref(x), ~x);
            return 0;
        }
        catch (NotSupportedException)
        {
            return (int)TypedReference.ToObject(__makeref(x))! ^ 73;
        }
    }
}
