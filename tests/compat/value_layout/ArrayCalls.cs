public static class ArrayCalls
{
    private static Payload? savedObject;
    private static int[]? savedNumbers;
    private static References[]? escaped;

    private static References Take(References[] slots, int index)
    {
        var prior = slots[index];
        slots[index] = default;
        return prior;
    }

    private static void Restore(ref References slot, References snapshot)
    {
        slot = snapshot;
        snapshot.Data.Child.Code = -17;
        snapshot.Data.Items = null;
        snapshot.Target = null;
    }

    public static int Publish(int x, int y)
    {
        var slots = new References[65];
        ref Leaf alias = ref slots[64].Data.Child;
        var target = new Payload { Code = x };
        slots[64].Target = target;
        slots[64].Data.Items = new int[1];
        slots[64].Data.Items![0] = y;
        alias.Code = x ^ y;
        alias.Item = target;
        var snapshot = Take(slots, 64);
        if (alias.Item != null || alias.Code != 0 || slots[64].Data.Items != null)
            return -101;
        Restore(ref slots[64], snapshot);
        if (alias.Item != snapshot.Target || alias.Code != snapshot.Data.Child.Code)
            return -102;
        savedObject = slots[64].Target;
        savedNumbers = slots[64].Data.Items;
        alias.Code = ~alias.Code;
        slots[64] = default;
        return snapshot.Data.Child.Code + 3 * savedObject!.Code + 5 * savedNumbers![0];
    }

    public static int Change(int x, int y)
    {
        if (savedObject == null || savedNumbers == null) return -103;
        var slots = new References[2];
        slots[0].Target = savedObject;
        slots[0].Data.Items = savedNumbers;
        slots[0].Data.Child.Item = savedObject;
        slots[0].Data.Child.Code = x;
        slots[1] = slots[0];
        ref Leaf held = ref slots[1].Data.Child;
        var snapshot = Take(slots, 1);
        if (held.Item != null || held.Code != 0) return -104;
        Restore(ref slots[1], snapshot);
        held.Code += y;
        slots[1].Target!.Code += x;
        slots[0].Data.Items![0] ^= y;
        slots[1].Data.Items = null;
        slots[1].Target = null;
        if (held.Item != slots[0].Target) return -105;
        return held.Code + 7 * snapshot.Data.Child.Code +
               11 * snapshot.Target!.Code + 13 * snapshot.Data.Items![0];
    }

    public static int Observe(int x, int y)
    {
        if (savedObject == null || savedNumbers == null) return x ^ y;
        int result = savedObject.Code + 17 * savedNumbers[0] + 19 * x + y;
        savedObject = null;
        savedNumbers = null;
        return result;
    }

    public static int Escape(int x, int y)
    {
        escaped = new References[1];
        return escaped.Length + x + y;
    }
}
