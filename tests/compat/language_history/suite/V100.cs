public static partial class Language14
{
    private delegate int Step(int value);

    private static int Apply(int value)
    {
        Step adjust = int (int n) => n * 3 - 2;
        return adjust(value);
    }

    public static int Positive100() => Apply(9);
    public static int Negative100() => Apply(-5);
}
