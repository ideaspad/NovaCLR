public static partial class Language14
{
    private static int Retarget(int delta)
    {
        int[] data = { delta, 5 };
        ref int slot = ref data[0];
        slot += 1;
        slot = ref data[1];
        slot += delta;
        return data[0] * 10 + data[1];
    }

    public static int Positive73() => Retarget(3);
    public static int Negative73() => Retarget(-8);
}
