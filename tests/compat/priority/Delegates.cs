#nullable disable
using System;

// TASK-033. Compare actual subscription identities, invocation order and
// equality/hash invariants. Process-dependent object hashes stay private.
public static class DelegateCases
{
    private delegate int Callback(int value);
    private delegate int Alternate(int value);

    private sealed class Counter
    {
        public int Total;
        public int Add(int value) => Total = unchecked(Total + value);
        public int Negate(int value) => Total = unchecked(Total - value);
    }

    public static int MulticastEquality(int x)
    {
        var receiver = new Counter();
        Callback a = receiver.Add;
        Callback rebound = receiver.Add;
        Callback b = receiver.Negate;
        Callback other = new Counter().Add;
        Alternate alternate = receiver.Add;
        // Use Delegate explicitly. Comparing two MulticastDelegate variables
        // in C# binds to reference comparison (CS0252).
        Delegate left = x < 0 ? a : a + b;
        Delegate right = x < 0 ? rebound : rebound + b;
        Delegate different = x < 0 ? other : b + rebound;
        Delegate absent = null;
        return (left == right ? 1 : 0) | (left != different ? 2 : 0)
             | (left != (Delegate)alternate ? 4 : 0) | (absent != left ? 8 : 0)
             | (absent == (Delegate)(a - rebound) ? 16 : 0)
             | (left == different ? 32 : 0) | (left != right ? 64 : 0);
    }

    public static int MulticastSnapshot(int x)
    {
        var receiver = new Counter();
        Callback a = receiver.Add;
        Callback b = receiver.Negate;
        MulticastDelegate source = a + b + a;
        MulticastDelegate copy = (MulticastDelegate)source.Clone();
        var items = copy.GetInvocationList();
        items[1] = null;
        var changed = (MulticastDelegate)Delegate.Combine(items);
        int result = ((Callback)changed)(x);
        return result ^ (source.Equals(copy) ? 1 : 0) ^ ((Delegate)source != (Delegate)changed ? 2 : 0)
             ^ (copy.GetInvocationList().Length << 4);
    }

    public static int HashContract(int x)
    {
        var receiver = new Counter();
        Callback a = receiver.Add;
        Callback b = receiver.Negate;
        Callback rebound = receiver.Add;
        Delegate left = x < 0 ? a + b : b + a;
        MulticastDelegate right = x < 0 ? rebound + b : b + rebound;
        Delegate cloned = (Delegate)left.Clone();
        int before = left.GetHashCode();
        ((Callback)left)(x);
        var items = left.GetInvocationList();
        int combined = unchecked(items[0].GetHashCode() * 33 + items[1].GetHashCode());
        return (left.Equals(right) ? 1 : 0) | (left.GetHashCode() == before ? 2 : 0)
             | (before == right.GetHashCode() ? 4 : 0) | (before == cloned.GetHashCode() ? 8 : 0)
             | (a.GetHashCode() == rebound.GetHashCode() ? 16 : 0) | (combined == before ? 32 : 0);
    }

    public static int SpanCombination(int x)
    {
        var receiver = new Counter();
        Callback a = receiver.Add;
        Callback b = receiver.Negate;
        Delegate[] inputs = new Delegate[4];
        inputs[0] = a + b;
        inputs[2] = x < 0 ? b : a;
        inputs[3] = a;
        var combined = (Callback)Delegate.Combine((ReadOnlySpan<Delegate>)inputs);
        inputs[0] = null;
        return combined(x) ^ (combined.GetInvocationList().Length << 8);
    }

    public static int SpanNulls(int x)
    {
        Delegate[] none = x < 0 ? null : new Delegate[0];
        Delegate[] single = new Delegate[3];
        int flags = (Delegate.Combine((ReadOnlySpan<Delegate>)none) == null ? 1 : 0)
                  | (Delegate.Combine((ReadOnlySpan<Delegate>)single) == null ? 2 : 0);
        Callback callback = new Counter().Add;
        single[1] = callback;
        var combined = Delegate.Combine((ReadOnlySpan<Delegate>)single);
        return flags | ((object)combined == (object)callback ? 4 : 0);
    }

    public static int SpanTypeMismatch(int x)
    {
        var receiver = new Counter();
        Callback a = receiver.Add;
        Alternate b = receiver.Add;
        var items = new Delegate[4];
        items[0] = a + a;
        items[2] = b;
        int flags = 0;
        try { Delegate.Combine((ReadOnlySpan<Delegate>)items); }
        catch (ArgumentException) { flags |= 1; }

        // A single non-null input must retain its identity, even for multicast.
        items[2] = null;
        var combined = Delegate.Combine((ReadOnlySpan<Delegate>)items);
        if ((object)combined == (object)items[0]) flags |= 2;
        return ((Callback)combined)(x) ^ flags;
    }

    private static int WithTarget(this Counter target, int x)
        => target == null ? 41 : target.Add(x);

    private static string Echo(string s) => s;

    public static int GenericTargets(int x)
    {
        var counter = new Counter();
        var first = new Func<int, int>(counter.Add);
        var last = new Func<int, int>(counter.Negate);
        Func<int, int> pair = first + last;
        var rebound = new Func<int, int>(counter.Add);
        int flags = (first == rebound ? 1 : 0) | (pair.Target == counter ? 2 : 0);
        int result = pair(x);
        pair -= rebound;
        return unchecked(result + pair(x) * 7 + counter.Total + flags);
    }

    public static int GenericStatic(int x)
    {
        var target = new Counter();
        Counter absent = null;
        var open = new Func<Counter, int, int>(WithTarget);
        var bound = new Func<int, int>(target.WithTarget);
        var empty = new Func<int, int>(absent.WithTarget);
        var echo = new Func<string, string>(Echo);
        return unchecked(open(target, x) + bound(x) + empty(x) + echo("abc").Length);
    }

    public static int GenericMismatch(int x)
    {
        var counter = new Counter();
        Delegate first = new Func<int, int>(counter.Add);
        Delegate other = new Callback(counter.Add);
        try { Delegate.Combine(first, other); }
        catch (ArgumentException) { return ((Func<int, int>)first)(x) ^ 53; }
        return 0;
    }

    // Natural lambda types exercise the entire Action and Func arity ranges.
    // Every lambda closes over the same state, so call order is observable.
    public static int GenericActions(int x)
    {
        int total = x;
        unchecked
        {
            var d1 = (int v) => { total = total * 31 + v; };
            d1(x + 1);
            var d2 = (int _, int v) => { total = total * 31 + v; };
            d2(0, x + 2);
            var d3 = (int _, int _, int v) => { total = total * 31 + v; };
            d3(0, 1, x + 3);
            var d4 = (int _, int _, int _, int v) => { total = total * 31 + v; };
            d4(0, 1, 2, x + 4);
            var d5 = (int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d5(0, 1, 2, 3, x + 5);
            var d6 = (int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d6(0, 1, 2, 3, 4, x + 6);
            var d7 = (int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d7(0, 1, 2, 3, 4, 5, x + 7);
            var d8 = (int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d8(0, 1, 2, 3, 4, 5, 6, x + 8);
            var d9 = (int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d9(0, 1, 2, 3, 4, 5, 6, 7, x + 9);
            var d10 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d10(0, 1, 2, 3, 4, 5, 6, 7, 8, x + 10);
            var d11 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d11(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, x + 11);
            var d12 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d12(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, x + 12);
            var d13 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d13(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, x + 13);
            var d14 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d14(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, x + 14);
            var d15 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d15(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, x + 15);
            var d16 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => { total = total * 31 + v; };
            d16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, x + 16);
        }
        return total;
    }

    public static int GenericFuncs(int x)
    {
        int total = x;
        unchecked
        {
            var d0 = () => total + 17;
            total = d0();
            var d1 = (int v) => total * 31 + v;
            total = d1(x + 1);
            var d2 = (int _, int v) => total * 31 + v;
            total = d2(0, x + 2);
            var d3 = (int _, int _, int v) => total * 31 + v;
            total = d3(0, 1, x + 3);
            var d4 = (int _, int _, int _, int v) => total * 31 + v;
            total = d4(0, 1, 2, x + 4);
            var d5 = (int _, int _, int _, int _, int v) => total * 31 + v;
            total = d5(0, 1, 2, 3, x + 5);
            var d6 = (int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d6(0, 1, 2, 3, 4, x + 6);
            var d7 = (int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d7(0, 1, 2, 3, 4, 5, x + 7);
            var d8 = (int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d8(0, 1, 2, 3, 4, 5, 6, x + 8);
            var d9 = (int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d9(0, 1, 2, 3, 4, 5, 6, 7, x + 9);
            var d10 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d10(0, 1, 2, 3, 4, 5, 6, 7, 8, x + 10);
            var d11 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d11(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, x + 11);
            var d12 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d12(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, x + 12);
            var d13 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d13(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, x + 13);
            var d14 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d14(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, x + 14);
            var d15 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d15(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, x + 15);
            var d16 = (int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int _, int v) => total * 31 + v;
            total = d16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, x + 16);
        }
        return total;
    }
}
