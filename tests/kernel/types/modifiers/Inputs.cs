namespace Inputs;

public delegate int Read(in int x);
public delegate int Edit(ref int x);
public delegate int Repeat(ref readonly int x);
public delegate int Wide(in long x);
public delegate int Signed(in uint x);
public delegate int ReturnCopy(ref int x);
public delegate ref readonly int ReturnRef(ref int x);
public delegate int First(in int a, ref int b);
public delegate int Second(ref int a, in int b);
public delegate int Measure<T>(in T value);

public static class Cases
{
    public static int Scale(in int value) => value * 7 - 11;
    public static int Generic(int x)
    {
        Measure<int> op = Scale;
        return op(in x);
    }

    public static int Combine(int x)
    {
        First a = (in value, ref accum) => accum += value;
        Second b = (ref accum, in value) => accum -= value * 3;
        int state = 5;
        int first = a(in x, ref state);
        return first + b(ref state, in x);
    }

    public static int Nominal(int x)
    {
        Wide first = (in value) => (int)(value >> 17);
        Signed second = (in value) => (int)(value >> 29);
        long wide = (long)x * 131073L;
        uint bits = (uint)x;
        return first(in wide) + second(in bits);
    }
}
