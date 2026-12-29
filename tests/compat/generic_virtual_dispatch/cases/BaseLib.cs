namespace DispatchLib;

public interface IGenericRoute<in T>
{
    int Route<U>(U value);
    U Echo<U>(U value);
    int Join<U>(T first, U second, int x);
    int CheckedRef<U>(U value, int x) where U : class;
}

public class BaseWorker : IGenericRoute<int>
{
    private readonly int _seed;

    public BaseWorker(int value)
    {
#if TWIN
        _seed = value - 137;
#else
        _seed = value + 13;
#endif
    }

    public virtual int Step(int x) => x * 3 + _seed;
    public virtual int Route<U>(U value) => Step(11);
    public virtual U Echo<U>(U value) => value;
    public virtual int Join<U>(int first, U second, int x) => Step(first + x);
    public virtual int CheckedRef<U>(U value, int x) where U : class =>
        value == null ? _seed - x : _seed + x + 17;
}

public abstract class AbstractWorker
{
    private readonly int _bias;

    protected AbstractWorker(int bias) => _bias = bias;

    public int GetBias() => _bias;
    public abstract int Compute<U>(U value, int x);
}

public class Selector<T>
{
    public virtual U Pick<U>(T seed, U left, U right) => left;
    public virtual U Relay<U>(T seed, U value) => value;
}

public abstract class AbstractSelector<T>
{
    private readonly T _tag;

    protected AbstractSelector(T tag) => _tag = tag;

    public T ReadTag() => _tag;
    public abstract U Transform<U>(T seed, U value);
    public virtual U Combine<U>(T seed, U left, U right) => left;
}
