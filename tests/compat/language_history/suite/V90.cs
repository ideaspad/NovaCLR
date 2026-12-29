public static partial class Language14
{
    private static int InBand(int value) => value is >= 3 and < 8 ? value + 2 : value - 2;

    public static int Positive90() => InBand(3);
    public static int Negative90() => InBand(-7);
    public static int Upper90() => InBand(8);
}
