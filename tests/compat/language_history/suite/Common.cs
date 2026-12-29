public static partial class Language14
{
    private static int Read(int index)
    {
        int[] data = { 21 };
        try
        {
            return data[index] + 1;
        }
        catch (System.IndexOutOfRangeException)
        {
            return -43;
        }
    }

    public static int InRange() => Read(0);
    public static int OutOfRange() => Read(-1);

    private delegate int Transform(int value);
    private static int Adjust(int value) => value * 2 + 1;

    private static int ConvertGroup(int value)
    {
        Transform transform = Adjust;
        return transform(value);
    }

    public static int GroupPositive() => ConvertGroup(6);
    public static int GroupNegative() => ConvertGroup(-10);
}
