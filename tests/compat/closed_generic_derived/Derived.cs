namespace Projected;

public class Router<T>
{
    public virtual U Choose<U>(T key, U first, U last) => first;
    public virtual U Forward<U>(T key, U first, U last) => Choose<U>(key, first, last);
}

public class Ledger<T>
{
    public readonly T Initial;
    public T Last;
    public int Count;
    protected int Gate;

    public Ledger(T initial, int seed)
    {
        Initial = initial;
        Last = initial;
        Gate = seed;
        Count = seed + 2;
    }

    public virtual U Choose<U>(T key, U first, U last)
    {
        Last = key;
        Count += 3;
        return Gate == 0 ? first : last;
    }

    public virtual U Forward<U>(T key, U first, U last) => Choose<U>(key, first, last);
}

public class Options<T>
{
    public T Current = default!;

    public virtual B Pick<A, B>(A marker, B first, B last) => first;
    public virtual B Forward<A, B>(A marker, B first, B last) => Pick<A, B>(marker, first, last);
    public virtual A Reverse<A, B>(B marker, A first, A last) => Pick<B, A>(marker, first, last);
    public virtual B Bound<A, B>(A marker, B first, B last) where A : class => first;
    public virtual B Route<A, B>(T key, A marker, B first, B last) => first;
    public virtual C Third<A, B, C>(A first, B second, C value) => value;
    public virtual H Wide<A, B, C, D, E, F, G, H>(A a, B b, C c, D d, E e, F f, G g, H h) => h;

    public virtual B Store<A, B>(T key, A marker, B value)
    {
        Current = key;
        return value;
    }
}

public class Inventory<T, U>
{
    public readonly T Start;
    public U Last;
    protected T Saved;
    public int Count;

    public Inventory(T initial, U item, int seed)
    {
        Start = initial;
        Last = item;
        Saved = initial;
        Count = seed;
    }

    public virtual B Choose<A, B>(T key, U item, A marker, B first, B last)
    {
        Saved = key;
        Last = item;
        Count += 1;
        return first;
    }

    public virtual B Forward<A, B>(T key, U item, A marker, B first, B last)
        => Choose<A, B>(key, item, marker, first, last);

    public virtual A Replace<A>(T key, U item, A value)
    {
        Last = item;
        Saved = key;
        return value;
    }
}

public class Catalog<T, U>
{
    protected T Keep;
    protected U Value;

    public Catalog(T key, U value)
    {
        Keep = key;
        Value = value;
    }

    public virtual B Route<A, B>(T key, U value, A marker, B first, B last)
    {
        Keep = key;
        Value = value;
        return first;
    }
}

public interface IRoute<X, Y>
{
    B Map<A, B>(X item, Y key, A marker, B first, B last);
    A Recall<A>(Y key, X item, A value);
}

public interface IBranch<X, Y>
{
    B Pick<A, B>(A marker, B first, B last) where A : class;
}

public class Channel<T, U> : IRoute<U, T>, IBranch<T, U>
{
    public T Key;
    public U Item;
    public int Mode;

    public Channel(T key, U item, int mode)
    {
        Key = key;
        Item = item;
        Mode = mode;
    }

    // Only the second open signature implements IRoute<U,T>.
    public virtual B Map<A, B>(T key, U item, A marker, B first, B last) => first;

    public virtual B Map<A, B>(U item, T key, A marker, B first, B last)
    {
        Item = item;
        Key = key;
        return last;
    }

    public virtual A Recall<A>(T key, U item, A value)
    {
        Item = item;
        Key = key;
        return value;
    }

    public virtual B Pick<A, B>(A marker, B first, B last) where A : class
        => Mode == 0 ? first : last;
}

public class Mirror<T, U> : IBranch<U, T>
{
    public virtual B Pick<A, B>(A marker, B first, B last) where A : class => first;
}

// The fixed arguments prevent these interfaces from unifying for any T, U.
// Pick is shared. The two Map slots have distinct implementations.
public class TwoRoutes<T, U> : IBranch<T, string>, IBranch<U, int>, IRoute<string, T>, IRoute<int, U>
{
    public virtual B Pick<A, B>(A marker, B first, B last) where A : class => first;
    public virtual B Map<A, B>(string item, T key, A marker, B first, B last) => first;
    public virtual B Map<A, B>(int item, U key, A marker, B first, B last) => last;
    public virtual A Recall<A>(T key, string item, A value) => value;
    public virtual A Recall<A>(U key, int item, A value) => value;
}
