using System;

public static class RefSlots
{
    private struct Counter
    {
        public int Value;
        public int Writes;

        public int Step(int input)
        {
            order = unchecked(order * 13 + 1);
            Writes++;
            Value = unchecked(Value * 3 + input);
            return Value ^ Writes;
        }

        public int Fail(int input)
        {
            order = unchecked(order * 13 + 2);
            Writes++;
            Value = unchecked(Value - input);
            throw new InvalidOperationException();
        }

        public void Advance()
        {
            order = unchecked(order * 13 + 4);
            Writes++;
            Value = unchecked(Value * 5 + Writes);
        }

        public int OtherArgument(bool input) => input ? 1 : 0;
        public bool OtherResult(int input) => input >= 0;
    }

    private struct Twin
    {
        public int Value;
        public int Writes;

        public int Step(int input)
        {
            Writes++;
            return Value = unchecked(input + Writes);
        }
    }

    private delegate int Change(ref Counter target, int input);
    private delegate int Copy(Counter target, int input);
    private delegate void Tick(ref Counter target);
    private static Change saved;
    private static int order;

    private static int Forward(ref Counter target, int input) => target.Step(input);
    private static int ForwardFailure(ref Counter target, int input) => target.Fail(input);
    private static int ForwardCopy(Counter target, int input) => target.Step(input);
    private static void ForwardTick(ref Counter target) => target.Advance();

    private static int Middle(ref Counter target, int input)
    {
        order = unchecked(order * 13 + 3);
        target.Writes++;
        target.Value = unchecked(target.Value * 7 - input);
        return target.Value;
    }

    public static int Single(int input)
    {
        var callback = new Change(Forward);
        Counter left = default, right = default;
        left.Value = 4;
        right.Value = -7;
        order = 0;
        int a = callback(ref left, input);
        int b = callback(ref right, a);
        int c = callback(ref left, b);
        return unchecked(((left.Value * 11 + right.Value) * 17 + c) * 31 + order
                         + 101 * left.Writes + 107 * right.Writes + (callback.Target == null ? 1 : 0));
    }

    public static int Multicast(int input)
    {
        var first = new Change(Forward);
        var middle = new Change(Middle);
        saved = first + middle + first;
        Counter value = default;
        value.Value = 19;
        order = 0;
        int result = saved(ref value, input);
        Change shorter = saved - first;
        int next = shorter(ref value, result);
        return unchecked(next + value.Value * 23 + value.Writes * 17 + order);
    }

    public static int Reuse(int input)
    {
        GC.Collect();
        Counter fresh = default;
        fresh.Value = input;
        order = 0;
        int result = saved(ref fresh, 11);
        return unchecked((fresh.Value ^ result) * 7 + fresh.Writes * 29 + order + fresh.Value);
    }

    public static int StopAndRecover(int input)
    {
        var first = new Change(Forward);
        var fail = new Change(ForwardFailure);
        var all = first + fail + new Change(Middle);
        Counter value = default;
        value.Value = 23;
        order = 0;
        try
        {
            all(ref value, input);
            return -1;
        }
        catch (InvalidOperationException)
        {
            int state = unchecked(value.Value * 17 + value.Writes + order);
            int result = first(ref value, input);
            return unchecked(state * 13 + result + value.Value * 5 + value.Writes + order);
        }
    }

    public static int ByValue(int input)
    {
        var callback = new Copy(ForwardCopy);
        Counter value = default;
        value.Value = 9;
        order = 0;
        int result = callback(value, input);
        return unchecked(value.Value + result * 23 + value.Writes + order);
    }

    private static void Twice(Tick callback, ref Counter current)
    {
        callback(ref current);
        callback(ref current);
    }

    public static int ByRefRelay(int input)
    {
        var callback = new Tick(ForwardTick);
        Counter value = default;
        value.Value = input;
        var other = value;
        order = 0;
        Twice(callback, ref value);
        callback(ref other);
        return unchecked(value.Value * 7 + other.Value * 3 + value.Writes * 29 + other.Writes + order);
    }

    public static int ArrayElement(int input)
    {
        var callback = new Change(Forward);
        var values = new Counter[257];
        values[0].Value = 13;
        order = 0;
        int result = callback(ref values[256], input);
        return unchecked(values[256].Value * 3 + values[256].Writes * 7 + result + values[0].Value + order);
    }

    public static int Healthy(int input)
    {
        Counter value = default;
        value.Value = 11;
        order = 0;
        int result = value.Step(input);
        return unchecked(result * 3 + value.Value + order);
    }
}
