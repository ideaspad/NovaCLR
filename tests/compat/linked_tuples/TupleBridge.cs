extern alias Mid;

#if REBASED
public class Lookup<T> : Mid::Pipeline.Step<T, Mid::Shared.Tag> { }
#else
public class Lookup<T>
{
    public static int Pair<U>() => 0;
    public static int Maybe<U>() => 0;
}
#endif
