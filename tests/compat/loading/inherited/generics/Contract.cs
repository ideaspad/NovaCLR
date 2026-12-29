// Compile against declarations on the derived type. None of these bodies
// are loaded by either runtime.
namespace Chain;

public class Fixed
{
    public static int Echo(int value) => throw new System.NotSupportedException();
    public static int Pair<U>(int left, U marker, int right, int gate) => throw new System.NotSupportedException();
}

public class Projected<A, B>
{
    public static B Echo(B value) => throw new System.NotSupportedException();
    public static B Pair<U>(B left, U marker, B right, int gate) => throw new System.NotSupportedException();
    public static int Near(int value) => throw new System.NotSupportedException();
}

public class Erased<T>
{
    public static int Step(int value) => throw new System.NotSupportedException();
    public static U Echo<U>(U value) => throw new System.NotSupportedException();
    public static int RequireClass<U>(int value) => throw new System.NotSupportedException();
}

public class Restricted<T>
{
    public static int Step(int value) => throw new System.NotSupportedException();
}

public class Direct
{
    public static int Control(int value) => throw new System.NotSupportedException();
}
