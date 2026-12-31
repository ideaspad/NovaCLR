namespace DelegateTargets;

public delegate int Transform(int value);
public delegate T Map<T>(T value);
public interface IReader { int Read(int value); }

public class Base : IReader
{
    public int Total;
    public virtual int Read(int value) => Total += value;
}

public sealed class Derived : Base
{
    public override int Read(int value) => Total += value + 1;
}

public sealed class Other
{
    public int Read(int value) => value;
}

public static class Program
{
    public static int Twice(int value) => 2 * value;
    public static int WrongCount(int a, int b) => a + b;
    public static int Wrong(uint value) => (int)value;
    public static uint WrongResult(int value) => (uint)value;
    public static Transform Bind(IReader receiver) => new Transform(receiver.Read);
    public static Map<int> Direct() => new Map<int>(Twice);
    public static System.Func<int, int> BuiltIn() => new System.Func<int, int>(Twice);

    public static int Virtual(int value)
    {
        Base a = new Base();
        Base b = new Derived();
        var readA = Bind(a);
        var readB = Bind(b);
        a.Total = 10;
        b.Total = 20;
        return 100 * readA(value) + readB(value);
    }

    public static int Numeric(int value) => Direct()(value);
    public static int Library(int value) => BuiltIn()(value);

    private static Transform saved;
    private static int visits;

    public static int Save(int value)
    {
        saved = Bind(new Derived { Total = value });
        return value;
    }

    public static int Recall(int value)
    {
        ++visits;
        return 100 * visits + saved(value);
    }

    public static int Null(int value)
    {
        try
        {
            var delayed = Bind(null);
            return delayed(++value);
        }
        catch (System.NullReferenceException)
        {
            return value;
        }
    }

    public static int Main() =>
        Virtual(7) == 1728 && Numeric(7) == 14 && Library(7) == 14 && Null(7) == 7 &&
        Save(7) == 7 && Recall(7) == 115 ? 0 : 1;
}
