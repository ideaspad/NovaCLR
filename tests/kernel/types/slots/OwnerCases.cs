namespace ClosedSlots;

public interface IPair<X, Y>
{
    int Apply<M>(int x);
}

public interface IThree<X, Y, Z>
{
    int Resolve<M>(int x);
}

public sealed class Swapped<A, B> : IPair<B, A>
{
    public int Apply<M>(int x) => x + 70;
}

public sealed class Rotate<A, B, C> : IThree<C, A, B>
{
    int IThree<C, A, B>.Resolve<M>(int x) => x + 71;
}

public class Ancestor<A, B>
{
    public virtual int Read<M>(int x) => x + 72;
}

public class ParentSlot<A, B> : Ancestor<B, A> {}

public sealed class ChildSlot<A, B> : ParentSlot<B, A>
{
    public override int Read<M>(int x) => x + 73;
}

public interface IDefault<A, B> : IPair<B, A>
{
    int IPair<B, A>.Apply<M>(int x) => x + 74;
}

public struct ValueSlot<A, B> : IDefault<B, A>
{
    public int State;
}

public sealed class Stable<A, B> : IPair<B, A>
{
    public int Apply<M>(int x)
    {
        if (x <= 0)
            return 75;
        IPair<A[], int> next = new Stable<int, A[]>();
        return next.Apply<M>(x - 1) + 1;
    }
}

public sealed class Growing<A, B> : IPair<B, A>
{
    public int Apply<M>(int x)
    {
        if (x <= 0)
            return 76;
        IPair<int, A[]> next = new Growing<A[], int>();
        return next.Apply<M>(x - 1) + 1;
    }
}

public sealed class Wrapped<A, B> : IPair<A[], B>
{
    public int Apply<M>(int x) => x - 70;
}

public sealed class Repeated<A, B> : IPair<A, A>
{
    public int Apply<M>(int x) => x - 71;
}

public sealed class Fixed<A, B> : IPair<int, long>
{
    public int Apply<M>(int x) => x - 72;
}

public interface IView<out V>
{
    int Read<M>(int x);
}

public sealed class Covariant<A> : IView<A>
{
    public int Read<M>(int x) => x - 73;
}

public static class Owners
{
    private static int entered;
    public static int Read(int x) => entered + x;

    private static int Forward<T, U, V>(IPair<U, T> op, int x) => op.Apply<V>(x);

    public static int Swap(int x) => Forward<int, long, int>(new Swapped<int, long>(), x);

    public static int Cycle(int x)
    {
        IThree<long, int, object> op = new Rotate<int, object, long>();
        return op.Resolve<long>(x);
    }

    public static int Direct(int x)
    {
        Ancestor<int, long> op = new Ancestor<int, long>();
        return op.Read<long>(x);
    }

    public static int Path(int x)
    {
        Ancestor<int, long> op = new ChildSlot<int, long>();
        return op.Read<long>(x);
    }

    public static int Default(int x)
    {
        IPair<int, long> op = new ValueSlot<int, long>();
        return op.Apply<long>(x);
    }

    public static int Bounded(int x)
    {
        IPair<int, int> op = new Stable<int, int>();
        return op.Apply<int>(x & 3);
    }

    public static int Growth(int x)
    {
        entered++;
        IPair<int, int> op = new Growing<int, int>();
        return op.Apply<int>(x);
    }

    public static int Wrap(int x)
    {
        entered++;
        IPair<int[], long> op = new Wrapped<int, long>();
        return op.Apply<int>(x);
    }

    public static int Duplicate(int x)
    {
        entered++;
        IPair<int, int> op = new Repeated<int, int>();
        return op.Apply<int>(x);
    }

    public static int Constant(int x)
    {
        entered++;
        IPair<int, long> op = new Fixed<int, long>();
        return op.Apply<int>(x);
    }

    public static int Variant(int x)
    {
        entered++;
        IView<object> op = new Covariant<string>();
        return op.Read<int>(x);
    }
}
