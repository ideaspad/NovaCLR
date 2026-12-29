public static class NumberExtensions
{
    extension(int x)
    {
        public int Twice => x * 2;
        public int Shift(int delta) => x + delta;
    }

    extension(int)
    {
        public static int Unit => 7;
        public static int Scale(int x) => x * 6;
    }

    extension(Digit)
    {
        public static int operator +(Digit left, int right) => left.Value * 10 + right;
    }
}

public sealed class Digit
{
    public int Value;
}

public static partial class Language14
{
    public static int ExtensionProperty() => 9.Twice;
    public static int ExtensionMethod() => 8.Shift(5);
    public static int ExtensionStatic() => int.Scale(int.Unit);
    public static int ExtensionOperator() => new Digit { Value = 2 } + 7;
}
