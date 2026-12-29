namespace Chain;

public class Mid<A, B> : Root<A>
#if STRICT
    where B : class
#endif
{
    public new static int Near(int value) => unchecked(value + 23);
}

public class Drop<T> : Stable
#if STRICT
    where T : class
#endif
{
    public static int Step(long value) => 87;
}
