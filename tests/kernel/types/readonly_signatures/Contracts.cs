namespace Positions;

public interface IReader
{
    int Sum(in int first, ref readonly int second);
    ref readonly int Borrow(in int source);
}

public interface IPolicy
{
    static abstract int Sum(in int first, ref readonly int second);
    static abstract ref readonly int Borrow(in int source);
}

public sealed class Reader : IReader
{
    public int Sum(in int first, ref readonly int second) => first + 3 * second;
    public ref readonly int Borrow(in int source) => ref source;
}

public sealed class Policy : IPolicy
{
    public static int Sum(in int first, ref readonly int second) => first - 5 * second;
    public static ref readonly int Borrow(in int source) => ref source;
}

public interface ITransfer<T>
{
    ref readonly T Pick(in T first, in T second);
}

public sealed class Transfer : ITransfer<int>
{
    public ref readonly int Pick(in int first, in int second) => ref first;
}

public static class Entry
{
    static int Select<T>(in int a, ref readonly int b) where T : IPolicy => T.Sum(in a, in b);
    static int Read<T>(in int a) where T : IPolicy => T.Borrow(in a);
    public static int ByInstance(int x)
    {
        IReader reader = new Reader();
        int y = x + 3;
        return reader.Sum(in x, in y);
    }
    public static int ByStatic(int x)
    {
        int y = x + 3;
        return Select<Policy>(in x, in y);
    }
    public static int ReadInstance(int x)
    {
        IReader reader = new Reader();
        return reader.Borrow(in x);
    }
    public static int ReadStatic(int x) => Read<Policy>(in x);
    public static int ReadGeneric(int x)
    {
        ITransfer<int> transfer = new Transfer();
        int y = x + 11;
        return transfer.Pick(in x, in y);
    }
    public static int ReadDirect(int x) => Policy.Borrow(in x);
}
