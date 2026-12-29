namespace Transit;

public interface IRoute<in T>
{
    int Route(T value);
    int Route<U>(U value);
    int Apply<U>(U value);
    int Join<U>(T first, U second, int x);
}

public class Worker : IRoute<int>
{
    private readonly int _seed;
    public Worker(int value)
    {
#if TWIN
        _seed = value - 137;
#else
        _seed = value + 13;
#endif
    }

    public virtual int Step(int x) => x * 7 + _seed;
    public virtual int Route(int value) => Step(value) - 11;
    public virtual int Route<U>(U value) => Step(17);
    public virtual int Apply<U>(U value) => Step(139);
    public virtual int Apply<U>(int value) => Step(value + 149);
    public virtual int Join<U>(int first, U second, int x) => Step(first - x);
    public virtual T Echo<T>(T value) => value;
    public virtual int Stamp<T>(int x) => Step(x) + 19;
    public virtual int Reference<T>(int x) where T : class => x + _seed * 23;
}

public class Revised : Worker
{
    public Revised(int value) : base(value - 29) { }
    public override int Route(int value) => Step(value) - 31;
    public override int Route<U>(U value) => Step(37);
    public override int Apply<U>(U value) => Step(151);
    public override int Apply<U>(int value) => Step(value + 157);
    public override int Join<U>(int first, U second, int x) => Step(first * 41 - x);
    public override int Stamp<T>(int x) => Step(x + 43);
}

public class Shadow : Worker
{
    public Shadow(int value) : base(value + 47) { }
    public new virtual int Route<U>(U value) => Step(53);
}

public sealed class Alternate : Shadow
{
    public Alternate(int value) : base(value + 59) { }
    public override int Route<U>(U value) => Step(61);
}

public sealed class TextWorker : IRoute<object>
{
    public int Route(object value) => value == null ? 67 : 71;
    public int Route<U>(U value) => 73;
    public int Apply<U>(U value) => 163;
    public int Join<U>(object first, U second, int x) => first == null ? x - 79 : x + 83;
}

public abstract class Template
{
    public abstract int Compute<U>(U value);
}

public sealed class Concrete : Template
{
    private readonly int _offset;
    public Concrete(int value) => _offset = value + 167;
    public override int Compute<U>(U value) => _offset;
}
