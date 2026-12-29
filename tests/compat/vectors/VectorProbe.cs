public static class VectorProbe
{
    public static int Length(int length) => new int[length].Length;

    public static int Read(int length, int index)
    {
        int[] values = new int[length];
        return values[index];
    }

    public static int Store(int length, int index, int value)
    {
        int[] values = new int[length];
        values[index] = value;
        return values[index];
    }

    private static int Add(ref int slot, int amount)
    {
        int before = slot;
        slot = unchecked(before + amount);
        return before;
    }

    public static int Element(int length, int index, int amount)
    {
        int[] values = new int[length];
        int before = Add(ref values[index], amount);
        return unchecked(values[index] - before);
    }

    public static int Local(int value, int amount)
    {
        int local = value;
        int before = Add(ref local, amount);
        return unchecked(before + local);
    }

    private static int Observe(ref int first, ref int second, int value)
    {
        first = value;
        second = unchecked(second + 1);
        return first;
    }

    public static int Alias(int index, int value)
    {
        int[] values = new int[2];
        return Observe(ref values[0], ref values[index], value);
    }

    public static int NullRead(int index)
    {
        int[] values = null;
        return values[index];
    }

    public static int NullStore(int index, int value)
    {
        int[] values = null;
        values[index] = value;
        return value;
    }

    public static int NullAddress(int index, int amount)
    {
        int[] values = null;
        return Add(ref values[index], amount);
    }

    public static int NullLength()
    {
        int[] values = null;
        return values.Length;
    }
}
