namespace Catalog;

public class A { }
public class B { }
public interface ISet<T, U> { }
public class Cases : ISet<Route<A, B>, Route<A, A>> { }

public class Route<T, U>
{
    public static int Send(T first, U last) => 1;
    public static int SEND(U first, T last) => 2;
    public static int Send(T first) => 3;
    private static int SeNd(U first) => 4;
    public int send(U first) => 5;
    public static string Key(T first) => "";
    public static string KEY(T first) => "";
    public static int Scan(T first, object last) => 6;
    public static int SCAN(object first, U last) => 7;
}

public class Scalars
{
    public static int Read(int x) => x;
    public static long READ(long x) => x;
    public static void Clear() { }
    public static void CLEAR() { }
    public static int 检查Écho(int x) => x;
    public static int Πρώτο(int x) => x;
    public static int k(int x) => x;
    public static int lower(int x) => x;
}
