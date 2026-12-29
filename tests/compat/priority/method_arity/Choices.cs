namespace Catalog;

public sealed class A { }
public sealed class B { }
public interface ISet<T, U> { }
public sealed class Forms : ISet<Route<A, B>, Route<A, A>> { }
public class Route<T, U>
{
    public static int Read(T a) => 1;
    public static int Read<X>(T a) => 2;
    public static int Read<X, Y>(T a) => 3;
    public static int Read<X>(U b) => 4;
    public static int Read<X>(T a, U b) => 5;
    public static int Read<X>(U b, T a) => 6;
    public static int READ<X, Y>(U b) => 7;
    public static int read<X, Y, Z>(T a) => 8;
    public int Visit<X>(T a) => 9;
    private static int Visit<X, Y>(T a) => 10;
    public static int Cross<X>(T a) => 11;
    public static int CROSS<X>(T a) => 12;
}

public class Scalar
{
    public static int Pick(int x) => x;
    public static int Pick<X>(long x) => 1;
    public static int Pick<X, Y>(object x) => 2;
    public static int Open<X>(X value) => 3;
    public static int Open<X>(int x) => x;
    public static string Empty() => "";
    public static string Empty<X>() => "";
    public static string Empty<X, Y>() => "";
    public static int Test<X>(X value) => 4;
    public static X Echo<X>(int value) => default!;
    public static X ECHO<X>(int value) => default!;
}
