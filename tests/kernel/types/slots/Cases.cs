namespace ClosedSlots;

public interface IOperation
{
    int Choose<T>(T item, int x);
    int Bind<T, U>(T a, U b, int x);
    int Constrained<T>(int x) where T : struct;
}

public class Ordinary : IOperation
{
    // Both pairs are genuine virtual candidates after a naive int substitution.
    public virtual int Choose<T>(int item, int x) => x - 101;
    public int Choose<T>(T item, int x) => x + 11;
    public virtual int Bind<T, U>(U a, T b, int x) => x - 102;
    public int Bind<T, U>(T a, U b, int x) => x + 12;
    public int Constrained<T>(int x) where T : struct => x + 13;
}

public sealed class Explicit : IOperation
{
    int IOperation.Choose<T>(T item, int x) => x + 21;
    int IOperation.Bind<T, U>(T a, U b, int x) => x + 22;
    int IOperation.Constrained<T>(int x) => x + 23;
    public int Choose<T>(T item, int x) => x - 103;
}

public interface IRoot
{
    int Read<T>(int x) => x + 30;
}

public interface ILeft : IRoot
{
    int IRoot.Read<T>(int x) => x + 31;
}

public interface IRight : IRoot
{
    int IRoot.Read<T>(int x) => x + 32;
}

public interface IBottom : ILeft, IRight
{
    int IRoot.Read<T>(int x) => x + 33;
}

public struct Left : ILeft {}
public sealed class Diamond : IBottom {}
public abstract class Parent
{
    public virtual int Map<T>(T item, int x) => x + 40;
}

public class Middle : Parent
{
    public override int Map<T>(T item, int x) => x + 41;
}

public sealed class Leaf : Middle
{
    public override int Map<T>(T item, int x) => x + 42;
}

public sealed class Hidden : Middle
{
    public new int Map<T>(T item, int x) => x - 104;
}

public interface IForward
{
    int Fold<T>(int x);
}

public sealed class Forward : IForward
{
    public int Fold<T>(int x) => x + 63;
}

public interface IVisit
{
    int Measure<T>(int x);
}

public sealed class Visit : IVisit
{
    public int Total;

    public int Measure<T>(int x)
    {
        Total = Total * 10 + 1;
        if (x < 0)
            throw null;
        return x + 1;
    }
}

public interface IWalk
{
    int Step<T>(int depth);
}

public sealed class Walk : IWalk
{
    public int Step<T>(int depth)
    {
        if (depth <= 0)
            return 7;
        IWalk self = this;
        return self.Step<T[]>(depth - 1) + 1;
    }
}

public static class Entry
{
    public static int Effect(int x)
    {
        var receiver = new Visit();
        IVisit op = receiver;
        int answer;
        try
        {
            answer = op.Measure<int>(x);
        }
        catch (System.NullReferenceException)
        {
            answer = 42;
        }
        finally
        {
            receiver.Total = receiver.Total * 10 + 2;
        }
        System.GC.Collect();
        return answer + receiver.Total;
    }

    private static int entered;
    public static int Growth(int depth)
    {
        entered++;
        IWalk instance = new Walk();
        return instance.Step<int>(depth);
    }

    public static int Read(int x) => entered + x;

    public static int Overloads(int x)
    {
        IOperation op = new Ordinary();
        return op.Choose<int>(x, x) + op.Bind<int, int>(x, x, x) + op.Constrained<int>(x);
    }

    public static int Qualified(int x)
    {
        IOperation op = new Explicit();
        return op.Choose<int>(x, x) + op.Bind<int, int>(x, x, x) + op.Constrained<long>(x);
    }

    public static int Join(int x)
    {
        IOperation op = x < 0 ? new Ordinary() : new Explicit();
        return op.Choose<int>(x, x);
    }

    public static int Defaults(int x)
    {
        IRoot root = new Diamond();
        return root.Read<int>(x);
    }

    public static int Boxed(int x)
    {
        IRoot root = new Left();
        return root.Read<int>(x);
    }

    public static int Overrides(int x)
    {
        Parent parent = x < 0 ? new Hidden() : new Leaf();
        return parent.Map<int>(x, x);
    }

    private static int Via<T>(IForward op, int x) => op.Fold<T>(x);
    public static int Forwarded(int x) => Via<int>(new Forward(), x);

    private static int Apply(IForward op, int x) => op.Fold<long>(x);
    public static int Inherited(int x) => Apply(new Forward(), x);
}
