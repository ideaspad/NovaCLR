namespace Sample;

public class Base
{
    public static int Step(int value) => unchecked(value * 3 + 11);
    public static T Echo<T>(T value) => value;
    public static int Shadow(int value) => unchecked(value + 1);
    internal static int PrivateStep(int value) => unchecked(value + 3);
}

public class Middle : Base
{
    public static int Step(long value) => 31;
    public new static int Shadow(int value) => unchecked(value - 19);
}

public class Derived : Middle
{
    public static int Local(int value) => value ^ 52;
}
public class Closed<T> : Middle { }

public class ProjectBase<T>
{
    public static T Project(T value) => value;
}

public class Swap<T, U> : ProjectBase<T> { }
public class Projected<T, U> : Swap<U, T> { }
public class Fixed : ProjectBase<int> { }
internal class Hidden : Base { }
public class Restricted : Base { }
public class Foreign : OutsideBase { }
public class StaticChild : StaticBase
{
    private static readonly int Value = int.MaxValue;
    static StaticChild() => Value = checked(Value + 1);
}
