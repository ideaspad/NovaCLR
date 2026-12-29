using System.Diagnostics.CodeAnalysis;

namespace Reflected;

public interface ITag {}
public class Parent {}
public sealed class Child : Parent, ITag {}
public sealed class Hidden : Parent, ITag
{
    private Hidden() {}
}
public struct Point { public int Row; }
public sealed class Pair<A, B> {}

public class Holder<T> where T : class
{
    public T Mirror(T value) => value;
    public static Pair<T, U[]>[] Combine<U, V>(ref U first, out V second, T[,] grid, Pair<U, V[]>[] items)
        where U : T, new() where V : struct
    {
        second = default;
        return new Pair<T, U[]>[0];
    }

    private T[] Collect<U>(U item, T[] values) where U : class, ITag, new() => values;
    public static U Copy<U>(T source, U value) => value;
}

public static class Actions
{
    [return: MaybeNull]
    public static T Echo<T>(T value, int repeat = 1) => value;
    private static A Select<A, B>(A first, B second) where A : B => first;
    public static void Swap<T>(ref T a, ref T b) => (a, b) = (b, a);
    public static void Swap<T, U>(ref T a, ref U b) {}
    public static ref T Address<T>(ref T value) => ref value;
    public static T Identity<T>(T item) where T : struct => item;
}

// Generate real MethodSpec rows with both MethodDef and MemberRef targets.
public static class Calls
{
    public static void Emit()
    {
        var a = Actions.Echo(9);
        string b = Actions.Echo("q");
        Actions.Swap<int, string>(ref a, ref b);
        _ = Actions.Echo(new Pair<int, Pair<string, Child>>());
        _ = Holder<Parent>.Copy(new Child(), "value");
        var first = new Child();
        Holder<Parent>.Combine<Child, Point>(ref first, out _, new Parent[1, 1], new Pair<Child, Point[]>[0]);
    }
}

public static class Forward<T> where T : class
{
    public static void Route<U>(T instance, U value)
    {
        _ = Holder<T>.Copy(instance, value);
        _ = Actions.Echo(new Pair<U, T>());
    }
}
