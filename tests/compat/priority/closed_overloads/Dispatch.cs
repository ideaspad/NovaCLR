using Fleet;
namespace Yard;

public class Gate : Hub.IPair<Hub.Left, Hub.Right>
{
    public Gate() { }
    public Gate(Hub.Left first, Hub.Right second) { }
    public Gate(Hub.Right first, Hub.Left second) { }
    private Gate(Hub.Left value) { }

    public static void Send(Hub.Left first, Hub.Right second) { }
    public static void Send(Hub.Right first, Hub.Left second) { }
    public static void Send(Hub.Left[] first, Hub.Right[,] second) { }
    public void Send(Hub.Left value) { }
    public void Send() { }
    private static void Send(Hub.Right value) { }
    public static void Wrap(Hub.Wrap<Hub.Left> first) { }
    public static void Wrap(Hub.Wrap<Hub.Right> first) { }
    public static int Sum(int x) => x + 1;
    public static int Sum(int x, int y) => x + y;
}
public class Carrier : Hub.IPair<Hub.Wrap<Hub.Right>, Hub.Wrap<Hub.Left>> { }

public sealed class Picker
{
    public Picker(Hub.Base value) { }
    public Picker(Hub.Mid value) { }
    public static void Choose(Hub.Base value) { }
    public static void Choose(Hub.Mid value) { }
    public static void Mark(Hub.IMarker value) { }
    public static void Vector(Hub.Mid[] value) { }
    public static void Vector(Hub.Base[] value) { }
}

public sealed class Scalar
{
    static Scalar() { }
    public Scalar(int x) { }
    public Scalar(long x) { }
    public static void Pick(long x) { }
    public static void Pick(int x) { }
}
public sealed class Store<T, U>
{
    public Store(T first, U second) { }
    public Store(U first, T second) { }
    private Store(T value) { }
    public Store(T[] first, Hub.Wrap<U> second) { }

    public static void Send(T first, U second) { }
    public static void Send(U first, T second) { }
    private static void Send(T value) { }
    public static void Send(T[] first, Hub.Wrap<U> second) { }
    public static void Pair(T[] first, U[,] second) { }
    public static void Head(T value) { }
    public static void Head(U value) { }
    public static void 取值目标甲(T first, U second) { }
    public static void 取值目标乙(U first, T second) { }
}
public class Stores : Hub.IPair<Store<Hub.Left, Hub.Right>, Store<Hub.Right, Hub.Left>> { }
public class Numbers : Hub.IPair<Store<int, long>, Store<long, int>> { }
