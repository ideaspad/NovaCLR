public static class Magnitude
{
    extension(int value)
    {
        public int Scaled => value * 4;
    }
}

public static partial class Language14
{
    public static int Positive140() => 8.Scaled;
    public static int Negative140() => (-3).Scaled;
}
