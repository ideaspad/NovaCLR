namespace Shared;

public class Emitter
{
#if EAST
    private const int Bias = 19;
#else
    private const int Bias = 43;
#endif
    private int current;
    public Emitter(int seed) => current = seed;
    public int Step(int value) => current = unchecked(current * Bias + value);
    public void Append(int value) => current = unchecked(current * 5 - value);
    public int Receive(System.Func<int, int> callback, int value)
        => current = unchecked(current * 7 + callback(value));
    public virtual int Push(int value) => current = unchecked(current + value * Bias);
    public static int Compute(int value) => unchecked(value * Bias + 3);
    public static int Divide(int value) => Bias / value;
    public static int Project(object target, int value) =>
        target == null ? unchecked(value - Bias) : unchecked(value * Bias - 7);
    public static int Compare(object target, object other, int value) =>
        target == other ? unchecked(value + Bias) : unchecked(value - Bias);
}

public sealed class Branch : Emitter
{
    private int branch;
    public Branch(int seed) : base(seed) => branch = seed;
    public override int Push(int value) => branch = unchecked(branch * 17 - value);
}

public static class Relay
{
    public static int Scale(int value) => unchecked(value * 23 - 5);

    public static int Twice(System.Func<int, int> callback, int value)
    {
        int first = callback(value);
        return unchecked(first * 37 + callback(value - 3));
    }

    public static int Forward(System.Func<object, int, int> callback, object receiver, int value)
        => callback(receiver, value);

    public static int Notify(System.Action<int> callback, int value)
    {
        callback(value);
        callback(~value);
        return unchecked(value + 11);
    }
}
