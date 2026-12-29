namespace Yard;

public class A { }
public class B { }
public interface ISet<T, U> { }

public class Pair<T, U>
{
    public Pair(T a, U b) { }
    public Pair(U b, T a) { }
    public static void Head(T value) { }
    public static void Head(U value) { }
    public static int Send(T a, U b) => 1;
    public static int Send(U b, T a) => 2;
    public static string Send(string s) => s;
    public static T 交换(T[] values) => values[0];
    public static U 交换(U[] values) => values[0];
}

public class Closed : ISet<Pair<A, A>, Pair<A, B>> { }
public class Outer
{
    public class Node { }
}
public class Nested : ISet<Pair<Outer.Node, Outer.Node>, Pair<int, int>> { }
public class Vectors : ISet<Outer.Node[], int[]> { }

public interface IRoute<T, U>
{
    void Visit(T value);
    void Visit(U value);
}
public class Routes : ISet<IRoute<A, A>, IRoute<A, B>> { }

public class Cross
{
    public Cross(A a, object b) { }
    public Cross(object a, B b) { }
    public static int Read(A a, object b) => 1;
    public static int Read(object a, B b) => 2;
    public static int Write(A a, object b) => 1;
    public static int Write(object a, B b) => 2;
    public static int Write(A a, B b) => 3;
}
