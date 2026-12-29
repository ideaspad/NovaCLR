#nullable disable
using System;

// Callback families have distinct Invoke signatures even when their operands
// or results share the same evaluation stack representation.
public static class MoreDelegateCases
{
    private sealed class Receiver
    {
        public int Value;

        public bool IsPositive(int x)
        {
            Value = unchecked(Value * 3 + 1);
            return x > 0;
        }

        public bool IsEven(int x)
        {
            Value = unchecked(Value * 5 + 2);
            return (x & 1) == 0;
        }

        public void Record(object sender, int value)
        {
            Value = unchecked(Value * 11 + value + (sender == this ? 31 : 0));
        }

        public void RecordText(string sender, int value)
        {
            Value = unchecked(Value * 17 + sender.Length + value);
        }

        public void RecordEvent(object sender, EventArgs args)
        {
            Value = unchecked(Value + (sender == this ? 13 : 29) + (args == null ? 3 : 5));
        }
    }

    public static int Predicates(int x)
    {
        var target = new Receiver();
        var first = new Predicate<int>(target.IsPositive);
        var last = new Predicate<int>(target.IsEven);
        var pair = first + last;
        int flags = pair(x) ? 1 : 0;
        pair -= last;
        if (pair(x)) flags |= 2;
        return flags ^ (target.Value << 2);
    }

    private static int Transform(int value) => unchecked(3 * value - 7);
    private static string Label(int value) => value < 0 ? "negative" : "other";
    private static int Count(string text) => text.Length;
    private static int Compare(int a, int b) => a < b ? -1 : a > b ? 1 : 0;
    private static int CompareText(string a, string b) => a.Length - b.Length;

    public static int Converters(int x)
    {
        var transform = new Converter<int, int>(Transform);
        var label = new Converter<int, string>(Label);
        var count = new Converter<string, int>(Count);
        return unchecked(transform(x) + count(label(x)));
    }

    public static int Comparisons(int x)
    {
        var compare = new Comparison<int>(Compare);
        var text = new Comparison<string>(CompareText);
        return compare(x, 0) * 17 + text(Label(x), "other");
    }

    public static int Handlers(int x)
    {
        var target = new Receiver();
        var one = new EventHandler<int>(target.Record);
        var two = new EventHandler<string, int>(target.RecordText);
        one(target, x);
        one(null, x);
        two(Label(x), x);
        return target.Value;
    }

    public static int PlainEvent(int x)
    {
        var target = new Receiver { Value = x };
        var action = new Action(() => target.Value ^= 37);
        var handler = new EventHandler(target.RecordEvent);
        action();
        handler(target, null);
        handler(null, null);
        try { handler.BeginInvoke(target, null, null, null); }
        catch (PlatformNotSupportedException) { target.Value ^= 1; }
        try { handler.EndInvoke(null); }
        catch (PlatformNotSupportedException) { target.Value ^= 2; }
        return target.Value;
    }

    public static int DistinctFamilies(int x)
    {
        Delegate converter = new Converter<int, int>(Transform);
        Delegate func = new Func<int, int>(Transform);
        if (converter == func) return 0;
        try { Delegate.Combine(converter, func); }
        catch (ArgumentException) { return ((Converter<int, int>)converter)(x) ^ 67; }
        return 1;
    }

    public static int Enumerate(int x)
    {
        var target = new Receiver();
        var first = new Predicate<int>(target.IsPositive);
        var last = new Predicate<int>(target.IsEven);
        Delegate source = x < 0 ? null : x == 0 ? first : first + last + first;
        int flags = 0;
        foreach (Delegate item in Delegate.EnumerateInvocationList(source))
        {
            flags = flags * 7 + ((object)item == (object)first ? 1 : 2);
            if (((Predicate<int>)item)(x)) flags += 3;
        }
        return flags ^ (target.Value << 9);
    }

    public static int EnumeratorCopy(int x)
    {
        var target = new Receiver();
        var first = new Predicate<int>(target.IsPositive);
        var last = new Predicate<int>(target.IsEven);
        Delegate source = first + last;
        var cursor = Delegate.EnumerateInvocationList(source);
        if (cursor.Current != null || !cursor.MoveNext()) return 1;
        var copy = cursor.GetEnumerator();
        if (!cursor.MoveNext() || cursor.Current != (Delegate)last) return 2;
        if (copy.Current != (Delegate)first || !copy.MoveNext()) return 3;
        if (cursor.MoveNext() || cursor.MoveNext() || cursor.Current != null) return 4;
        if ((object)copy.Current != (object)last) return 5;
        return ((Predicate<int>)copy.Current)(x) ? 17 : 19;
    }

    // Legacy BeginInvoke/EndInvoke throw before invoking a target on .NET 10.
    // Return both the catch count and any unintended callback side effects.
    public static int AsyncAction0(int x)
    {
        int caught = 0, called = 0;
        var d0 = () => { ++called; };
        try { d0.BeginInvoke(null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d0.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d1 = (int _) => { ++called; };
        try { d1.BeginInvoke(x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d1.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d2 = (int _, int _) => { ++called; };
        try { d2.BeginInvoke(x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d2.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d3 = (int _, int _, int _) => { ++called; };
        try { d3.BeginInvoke(x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d3.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d4 = (int _, int _, int _, int _) => { ++called; };
        try { d4.BeginInvoke(x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d4.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d5 = (int _, int _, int _, int _, int _) => { ++called; };
        try { d5.BeginInvoke(x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d5.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }

    public static int AsyncAction6(int x)
    {
        int caught = 0, called = 0;
        var d6 = (int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d6.BeginInvoke(x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d6.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d7 = (int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d7.BeginInvoke(x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d7.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d8 = (int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d8.BeginInvoke(x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d8.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d9 = (int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d9.BeginInvoke(x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d9.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d10 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d10.BeginInvoke(x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d10.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d11 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d11.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d11.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }

    public static int AsyncAction12(int x)
    {
        int caught = 0, called = 0;
        var d12 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d12.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d12.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d13 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d13.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d13.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d14 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d14.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d14.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d15 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d15.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d15.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d16 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => { ++called; };
        try { d16.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d16.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }

    public static int AsyncFunc0(int x)
    {
        int caught = 0, called = 0;
        var d0 = () => ++called;
        try { d0.BeginInvoke(null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d0.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d1 = (int _) => ++called;
        try { d1.BeginInvoke(x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d1.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d2 = (int _, int _) => ++called;
        try { d2.BeginInvoke(x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d2.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d3 = (int _, int _, int _) => ++called;
        try { d3.BeginInvoke(x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d3.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d4 = (int _, int _, int _, int _) => ++called;
        try { d4.BeginInvoke(x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d4.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d5 = (int _, int _, int _, int _, int _) => ++called;
        try { d5.BeginInvoke(x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d5.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }

    public static int AsyncFunc6(int x)
    {
        int caught = 0, called = 0;
        var d6 = (int _, int _, int _, int _, int _, int _) => ++called;
        try { d6.BeginInvoke(x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d6.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d7 = (int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d7.BeginInvoke(x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d7.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d8 = (int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d8.BeginInvoke(x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d8.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d9 = (int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d9.BeginInvoke(x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d9.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d10 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d10.BeginInvoke(x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d10.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d11 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d11.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d11.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }

    public static int AsyncFunc12(int x)
    {
        int caught = 0, called = 0;
        var d12 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d12.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d12.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d13 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d13.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d13.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d14 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d14.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d14.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d15 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d15.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d15.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d16 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _) => ++called;
        try { d16.BeginInvoke(x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d16.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }

    public static int AsyncOther0(int x)
    {
        int caught = 0, called = 0;
        var d0 = new Predicate<int>(v => ++called == v);
        try { d0.BeginInvoke(x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d0.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d1 = new Converter<int, int>(v => ++called);
        try { d1.BeginInvoke(x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d1.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d2 = new Comparison<int>((a, b) => ++called);
        try { d2.BeginInvoke(x, 0, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d2.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d3 = new EventHandler<int>((s, v) => ++called);
        try { d3.BeginInvoke(null, x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d3.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        var d4 = new EventHandler<string, int>((s, v) => ++called);
        try { d4.BeginInvoke("sender", x, null, null); }
        catch (PlatformNotSupportedException) { ++caught; }
        try { d4.EndInvoke(null); }
        catch (PlatformNotSupportedException) { ++caught; }
        return caught + called * 256;
    }
}
