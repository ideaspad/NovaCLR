namespace ValueBinding;

public partial class Entry
{
    public static int Echo(int value) => value;
    public static long Echo(long value) => value;
    public static float Echo(float value) => value;
    public static double Echo(double value) => value;
    public static object Echo(object value) => value;
    public static long Mix(long first, int second) => first + second;
    public static object Mixed(int a, long b, float c, double d, object e) => e;
    public static double Zero() => -0.0;
    public static int ByRef(ref int value) => value;
    public static int Unsigned(uint value) => (int)value;
    public static int Boolean(bool value) => value ? 1 : 0;
    public static string Text(string value) => value;
    public static object Vector(object[] value) => value;
    public static int Open<T>(int value) => value;
    public static int Vararg(int value, __arglist) => value;
    public int Instance(int value) => value;
    private static int Private(int value) => value;
    public class Nested
    {
        public static int NestedEntry(int value) => value;
    }
}

internal class Hidden
{
    public static int HiddenEntry(int value) => value;
}

public class Generic<T>
{
    public static int GenericEntry(int value) => value;
}
