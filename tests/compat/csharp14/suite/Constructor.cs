public sealed partial class Sample
{
    public int Value;
    public partial Sample(int value);
}

public sealed partial class Sample
{
    private Sample() => Value = 5;
    public partial Sample(int value) : this() => Value += value;
}

public static partial class Language14
{
    public static int PartialConstructor() => new Sample(8).Value;
}
