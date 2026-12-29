public static partial class Language14
{
    private static int Elements(int value)
    {
        int[] entries = [value, value + 2];
        entries[1] += entries[0];
        return entries[1];
    }

    public static int Positive120() => Elements(12);
    public static int Negative120() => Elements(-6);
}
