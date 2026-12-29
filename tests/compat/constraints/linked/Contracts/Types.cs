namespace Contracts;

#if REBASED || STRICT_MIDDLE
public class Marker { }
public class Wrapper<T> { }
public class Weave<X, Y> : Depth.Triple<Marker, Y, Wrapper<X[,]>[]> { }
#if STRICT_MIDDLE
public class Reverse<X, Y> : Depth.Numeric<Y, X> where X : class { }
public class Erase<X> : Depth.Stable where X : class { }
public class Relation<X, Y> : Depth.Stable where X : System.IComparable<X> { }
#else
public class Reverse<X, Y> : Depth.Numeric<Y, X> { }
public class Erase<X> : Depth.Stable { }
public class Relation<X, Y> : Depth.Stable { }
#endif
#endif

public sealed class IsByRefLikeAttribute : System.Attribute { }
public interface IPolicy { }
public interface ISource<out T> { T Read(); }
public class Ticket : IPolicy { }
public class Envelope<T> : ISource<T> where T : IPolicy, new()
{
    public T Read() => new T();
}
public class Authority
{
    public class Permit : Ticket { }
}
