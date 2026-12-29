using System;

public interface IWork
{
    int Run(int x);
}

public class Base
{
    public virtual int Run(int x) => Targets.Plus(x);
}

public sealed class Child : Base, IWork
{
    public override int Run(int x) => Targets.Times(x);
}

public sealed class Alternative : IWork
{
    public int Run(int x) => Targets.Minus(x);
}

public delegate int Unary(int x);

public static class Targets
{
    public static int Plus(int x) => unchecked(x + 17);
    public static int Times(int x) => unchecked(x * 3);
    public static int Minus(int x) => unchecked(x - 5);
    public static int Toggle(int x) => x ^ 42;
    public static int Mask(int x) => x & 255;
}

public static class Sites
{
    public static int Direct(int x) => Targets.Plus(x);
    public static int Virtual(Base receiver, int x) => receiver.Run(x);
    public static int Interface(IWork receiver, int x) => receiver.Run(x);
    public static Unary Capture() => new Unary(Targets.Toggle);
    public static int Delegate(Unary receiver, int x) => receiver(x);
    public static object Pack(int x) => x;
    public static int Unpack(object receiver) => Targets.Mask((int)receiver);

    public static void Main()
    {
        var receiver = new Child();
        Unary action = Capture();
        long[] sums = new long[5];
        for (int i = 0; i < 262144; ++i)
        {
            int x = i - 131072;
            sums[0] += Direct(x);
            sums[1] += Virtual(receiver, x);
            sums[2] += Interface(receiver, x);
            sums[3] += Delegate(action, x);
            sums[4] += Unpack(Pack(x));
        }
        Console.WriteLine(string.Join(" ", sums));
        Console.WriteLine($"{Virtual(new Base(), 9)} {Interface(new Alternative(), 9)}");
    }
}
