namespace Projects;

public class Router
{
    private readonly int seed;

    public Router(int value)
    {
#if WEST
        seed = value ^ 89;
#else
        seed = value ^ 23;
#endif
    }

#if INVALID
    // Same assembly name and MethodDef order. The client still carries
    // the MemberRefs and MethodSpecs from the public unconstrained image.
    public virtual uint Echo<T>(uint value) => value;
    public virtual int Apply<T>(int value) => unchecked(value + seed);
    public static T Show<T>(T value) where T : class => value;
    private T Plain<T>(T value) => value;
#else
    public virtual T Echo<T>(T value) => value;
    public virtual int Apply<T>(int value) => unchecked(value + seed);
    public static T Show<T>(T value) => value;
    public T Plain<T>(T value) => value;
#endif
}

public sealed class Derived : Router
{
    public Derived(int value) : base(value) { }
    public override int Apply<T>(int value) => value ^ 113;
}

public class Handler<T>
{
    public virtual U Echo<U>(U value) => value;
    public virtual T Concurrent<A, B>(T value) => value;
}

public class Pair<T, U>
{
    public virtual int Pick<A>(int value) => value ^ 71;
}
