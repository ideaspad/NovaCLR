using System;
namespace Shared;

public sealed class Emitter
{
#if EAST
    private const int Bias = 17;
#else
    private const int Bias = 43;
#endif
    private int state;

    public Emitter(int seed) => state = seed;
    public int Step(int value) => state = unchecked(state * Bias + value);
    public int Read() => state;
    public void Append(int value) => state = unchecked(state * 7 + value + Bias);
    public static int Compute(int value) => unchecked(value * Bias + 3);
    public static int Divide(int value) => Bias / value;
    public static int Bound(object target, int value) => target == null ? ~value : unchecked(value * Bias);
    public object ReturnThis(object value)
    {
        state = unchecked(state + Bias);
        return this;
    }
    public static object Echo(object value) => value;
    public static object Empty(object value) => null;

    public Func<int, int> Chain(Func<int, int> a, Func<int, int> b)
    {
        state = unchecked(state * 11 + Bias);
        return a + b;
    }
}

public static class Mixer
{
    public static int Apply(Func<int, int> a, int x) => a(x);
    public static Func<int, int> Pass(Func<int, int> a) => a;
    public static Func<int, int> Join(Func<int, int> a, Func<int, int> b) => a + b;
    public static Func<int, int> Cut(Func<int, int> a, Func<int, int> b) => a - b;
    public static Func<int, int> Clean(Func<int, int> a, Func<int, int> b)
        => (Func<int, int>)Delegate.RemoveAll(a, b);
    public static Func<int, int> Different(Func<int, int> a, Action<int> b)
        => (Func<int, int>)Delegate.Combine(a, b);

    public static int Run(Func<int, int> a, Func<int, int> b, int x) => (a + b)(x);
    public static int Twice(Func<int, int> a, Func<int, int> b, int x)
    {
        var both = a + b;
        int first = both(x);
        return unchecked(first * 13 + both(~x));
    }

    public static int Nested(Func<int, int> a, Func<int, int> b, int x)
    {
        var group = Join(a, b);
        return unchecked(Apply(group, x) * 19 + Apply(Cut(group, b), ~x));
    }

    public static Action<int> Merge(Action<int> a, Action<int> b) => a + b;
    public static void Notify(Action<int> a, Action<int> b, int x) => (a + b)(x);
    public static Func<object, object> Select(Func<object, object> a, Func<object, object> b) => a + b;
    public static object Read(Func<object, object> a, Func<object, object> b, object value) => (a + b)(value);
}
