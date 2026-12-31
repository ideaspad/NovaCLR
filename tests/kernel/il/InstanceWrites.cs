using System;
using System.Runtime.CompilerServices;

[module: SkipLocalsInit]

namespace Distribution;

public class Gauge
{
    public void Count(out int left, int input, out int right)
    {
#if REWRITE
        if (input >= 0)
        {
            right = input + 2;
            left = input - 7;
            return;
        }
        left = input + 7;
        right = input - 2;
#else
        if (input < 0)
        {
            left = input + 7;
            right = input - 2;
            return;
        }
        right = input + 2;
        left = input - 7;
#endif
    }

    public void Transfer<T>(T input, out T value) => value = input;

    public void Accumulate(out int value, ref int balance, int input)
    {
        balance += input;
        value = balance + 3;
    }

    public virtual void Stamp(ref int value) => value = 11;
}

public sealed class Child : Gauge
{
    public override void Stamp(ref int value) => value += 3;
    public new void Count(out int left, int input, out int right)
    {
        left = 701;
        right = 703;
    }
}

public static class Recorder
{
    private static Gauge Construct(int n) => n == 0 ? new Gauge() : new Child();

    private static int Touch(int n, ref int counter)
    {
        counter += 5;
        return n;
    }

    public static int Ordered(int n)
    {
        Construct(n).Count(out int x, n, out int y);
        return x * 11 + y;
    }

    public static int Shared(int n)
    {
        Construct(n).Count(out int x, n, out x);
        return x;
    }

    public static int Generic(int n)
    {
        Construct(n).Transfer(n, out int x);
        return x;
    }

    public static int Mixed(int n)
    {
        int balance = 9;
        Construct(n).Accumulate(out int x, ref balance, n);
        return x - balance * 7;
    }

    public static int NullableReceiver(int n)
    {
        Gauge target = n < 0 ? null : Construct(n);
        int counter = 4;
        try
        {
            target.Count(out int x, Touch(n, ref counter), out int y);
            return counter + x - y;
        }
        catch (NullReferenceException)
        {
            return 100 + counter;
        }
    }

    public static int Virtual(int n)
    {
        int x = n;
        Construct(n).Stamp(ref x);
        return x;
    }
}
