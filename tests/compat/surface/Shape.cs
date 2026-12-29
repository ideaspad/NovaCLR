namespace Fixture;

internal class Hidden
{
    public class AlsoHidden
    {
        public static void Leak() { }
    }
}

public class Box<T> where T : class, new()
{
    public class Inner
    {
        public int Value;
    }

    protected class Protected
    {
        public class AlsoHidden { }
    }

    public Box() { }
    internal Box(int value) { }
    public int Number { get; private set; }
    public string this[int index] => index.ToString();
    public event System.Action Changed { add { } remove { } }
    public static T Map(T input) => input;
    public static T Map(ref T input) => input;
    public static U Map<U>(out int value, U[,] data) where U : struct
    {
        value = 0;
        return data[0, 0];
    }

    public static unsafe delegate* unmanaged[Cdecl]<int, void> Callback;
    public int get_Unrelated() => 0;
    protected internal void Excluded() { }
    private void HiddenMethod() { }
}

public enum State
{
    First,
    Last
}
