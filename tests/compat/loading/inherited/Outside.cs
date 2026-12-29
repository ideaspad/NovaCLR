namespace Sample;

public class OutsideBase
{
#if WRONG
    public static int OtherStep(long value) => 109;
#elif NEIGHBOR
    public static int OtherStep(int value) => value ^ 91;
#else
    public static int OtherStep(int value) => value ^ 37;
#endif
}

#if !NEIGHBOR
public class StaticBase
{
    private static readonly int Value;
    static StaticBase() => Value = 13;
    public static int Read(int ignored) => Value;
}
#endif
