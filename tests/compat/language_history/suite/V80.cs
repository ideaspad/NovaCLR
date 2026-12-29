public static partial class Language14
{
    private static int Classify(int value) => value switch
    {
        3 => value + 10,
        _ => value * 2
    };

    public static int Positive80() => Classify(3);
    public static int Negative80() => Classify(-4);
}
