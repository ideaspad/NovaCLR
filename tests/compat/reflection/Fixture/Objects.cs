namespace Sample;

public class Parent
{
    public int Value;
    private int hidden = 3;
    protected int Counter;
    internal int Within = 5;
    public const int Constant = 12;
    public static int Total;
    private static int privateTotal = 4;
    protected static int ProtectedTotal;
    internal static int Shared = 8;

    public virtual int Score(int x) => hidden + x;
    public int Hide(int x) => x;
    public int Mix(int x) => x;
    private int Secret() => 10;
    protected void Hook() {}
    internal void Local() {}
    internal virtual void VirtualLocal() {}
    private static int SecretStatic() => privateTotal;
    protected static int Useful(int x) => x * 7;
    internal static int LocalStatic(int x) => x + 1;
    public static int ValueOf(int x) => x + 1;
    public static int Same(int x) => x - 1;

    public virtual int Index { get; protected set; }
    public int Hidden => 1;
    public string Replaced => "old";
    public int Mixed { get; private set; }
    private int SecretProperty => 5;
    internal int LocalProperty => 7;
    protected int ProtectedProperty => 6;
    public static int Global => 9;
    protected static int ProtectedGlobal => 8;
    public int this[int index] => index;
}

public class Child : Parent
{
    public new int Value;
    public new static int Total;
    public override int Score(int x) => x + 42;
    public new int Hide(int x) => x + 4;
    public int Mix(string x) => x.Length;
    public new static int Same(int x) => x * 2;
    public static int Divide(int x) => 84 / x;
    public static int Choose(int x) => x + 81;
    public static int Choose(string x) => x.Length;
    public static int Choose(int x, int y) => x - y;
    private static int Twice(int x) => x * 2;
    public int Next() => 1;
    public int next() => 2;
    public override int Index { get; protected set; }
    public new int Hidden => 3;
    public new int Replaced => 2;
    public int this[string index] => index.Length;
    public class Nested { public int X; }
    private class InternalNested {}
}

public class Fork : Child
{
    public new virtual int Score(int x) => 10;
    public new int Index { get; set; }
    public int ItemA;
    public int itemA;
}

public sealed class Leaf : Fork
{
    public override int Score(int x) => 11;
}

internal class Internal
{
    public class PublicChild {}
}

public class Open<T>
{
    public T Field = default;
    public T Element { get; set; }
    public U Echo<U>(U value) => value;
}
