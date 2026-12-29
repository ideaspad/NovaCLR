// Compile-time shape only. Each call must name the derived type in its
// MemberRef. The runner explicitly loads the implementation in its place.
namespace Sample;

public class Derived
{
    public static int Step(int value) => throw new System.NotSupportedException();
    public static T Echo<T>(T value) => throw new System.NotSupportedException();
    public static int Shadow(int value) => throw new System.NotSupportedException();
    public static int Gone(int value) => throw new System.NotSupportedException();
    public static int Local(int value) => throw new System.NotSupportedException();
}

public class Closed<T>
{
    public static int Step(int value) => throw new System.NotSupportedException();
    public static U Echo<U>(U value) => throw new System.NotSupportedException();
}

public class Projected<T, U>
{
    public static U Project(U value) => throw new System.NotSupportedException();
}

public class Fixed
{
    public static int Project(int value) => throw new System.NotSupportedException();
}

public class Hidden
{
    public static int Step(int value) => throw new System.NotSupportedException();
}

public class Restricted
{
    public static int PrivateStep(int value) => throw new System.NotSupportedException();
}

public class Foreign
{
    public static int OtherStep(int value) => throw new System.NotSupportedException();
}

public class StaticChild
{
    public static int Read(int ignored) => throw new System.NotSupportedException();
}
