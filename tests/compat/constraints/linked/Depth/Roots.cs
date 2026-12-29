namespace Depth;

public class Triple<A, B, C>
{
    public static int Read<U>() => 42;
    public static int Check<U>() where U : B => 42;
}

public class Numeric<A, B>
{
    public static int Read<U>() where U : struct => 42;
}

public class Stable
{
    public static int Read<U>() => 42;
    public static int Plain() => 42;
}
