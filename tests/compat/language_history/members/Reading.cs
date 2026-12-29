public partial struct Reading
{
    public partial Reading(int seed);
    public partial int Level { get; init; }
}

public partial struct Reading
{
    public partial Reading(int seed) : this() => Level = seed;
    public partial int Level
    {
        get => field;
        init => field = value < 0 ? -value : value * 3;
    }
}

public static partial class Language14
{
    public static int InitConstructor() => new Reading(-13).Level;

    public static int InitCopy()
    {
        var original = new Reading(-7);
        var changed = original with { Level = 9 };
        return original.Level * 100 + changed.Level;
    }

    public static int InitObject() => new Reading { Level = 4 }.Level;
}
