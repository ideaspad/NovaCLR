namespace Boundary;

public interface INode<T> { }
public sealed class Twin<T> : INode<Twin<T>> { }
public sealed class Pair<T, U> : INode<Pair<U, T>> { }
public sealed class Flip<T> : INode<Clear<T[]>> { }
public sealed class Clear<T> : INode<Flip<int>> { }
public sealed class Grow<T> : INode<Grow<T[]>> { }
public sealed class First<T> : INode<Next<T>> { }
public sealed class Next<T> : INode<First<T[]>> { }
public class Parent<T> { }
public sealed class Branch<T> : Parent<Branch<T[]>> { }

public interface ILeft<T> where T : ILeft<T>, IRight<T> { }
public interface IRight<T> where T : ILeft<T>, IRight<T> { }
public sealed class Both : ILeft<Both>, IRight<Both> { }
public static class Counter<T> {
    private static int state;
    public static int Add(int x) => state += x;
}

public sealed class Partial : Contracts.IStamp<Partial> { }
public sealed class Full : Contracts.IStamp<Full>, Contracts.IExtra { }
public static class Cases {
    private static int Touch<T>(int x) => x + 3;
    private static int Check<T>(int x) where T : ILeft<T>, IRight<T> => x - 5;
    public static int Identity(int x) => Touch<Twin<int>>(x);
    public static int Permutation(int x) => Touch<Pair<int, string>>(x);
    public static int ConstantReset(int x) => Touch<Flip<string>>(x);
    public static int RecursiveBound(int x) => Check<Both>(x);
    public static int TypeGrowth(int x) => Touch<Grow<string>>(x);
    public static int MutualGrowth(int x) => Touch<First<string>>(x);
    public static int BaseGrowth(int x) => Touch<Branch<int>>(x);

    private static int Root<T>(int x) => x <= 0 ? 3 : Pivot<T[]>(x - 1);
    private static int Pivot<T>(int x) => x <= 0 ? 5 : Root<int>(x - 1);
    public static int MethodReset(int x) => Root<string>(x);
    private static int A<T>(int x) => x <= 0 ? 3 : B<T[]>(x - 1);
    private static int B<T>(int x) => x <= 0 ? 5 : A<T>(x - 1);
    public static int MethodGrowth(int x) => A<int>(x);
    public static int Separate(int x) =>
        Counter<int>.Add(x) + Counter<uint>.Add(x + 1) +
        Counter<string>.Add(x + 2) + Counter<object>.Add(x + 3);
    public static int MissingEdge(int x) {
        Contracts.Envelope<Partial> item = default;
        item.Value = x;
        return item.Value;
    }
    public static int MissingFlag(int x) {
        Contracts.OnlyClasses<int> item = default;
        item.Value = x;
        return item.Value;
    }
    public static int Complete(int x) {
        Contracts.Envelope<Full> item = default;
        item.Value = x;
        return item.Value;
    }
}
