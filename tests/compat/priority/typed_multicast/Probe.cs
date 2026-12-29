extern alias West;
using System;
using Projects;
using Other = West::Projects;

public delegate int Seed(int value);

public static class Probe
{
    public static int Combine(int x)
    {
        var a = new Mailbox<int>(x);
        var b = new Other.Mailbox<int>(x);
        var first = new Route<int, int>(a.Apply<int>);
        var last = new Route<int, int>(b.Apply<string>);
        var chain = first + last;
        GC.Collect();
        return chain.Target == b && !chain.HasSingleTarget && chain.Method == last.Method ? chain(x) : -1;
    }

    public static int Remove(int x)
    {
        var t = new Mailbox<int>(x ^ 23);
        var a = new Route<int, int>(t.Read<int>);
        var b = new Route<int, int>(t.Read<string>);
        var chain = a + b + a + b + a;
        var reduced = chain - (b + a);
        var tail = Delegate.RemoveAll(chain, a + b);
        return reduced == a + b + a && tail == (Delegate)a && tail.HasSingleTarget
            ? reduced(x) : -1;
    }

    public static int Each(int x)
    {
        var east = new Mailbox<int>(x);
        var west = new Other.Mailbox<int>(x);
        var first = new Route<int, int>(east.Apply<int>);
        var last = new Route<int, int>(west.Apply<string>);
        var chain = first + last;
        int sum = 0;
        foreach (var item in Delegate.EnumerateInvocationList(chain))
        {
            GC.Collect();
            sum = unchecked(sum * 7 + item(x));
        }
        return sum;
    }

    public static int Snapshot(int x)
    {
        var t = new Mailbox<int>(x ^ 43);
        var a = new Route<int, int>(t.Read<int>);
        var b = new Route<int, int>(t.Apply<string>);
        var chain = a + b + a;
        var cursor = Delegate.EnumerateInvocationList(chain);
        chain -= a;
        GC.Collect();
        if (cursor.Current != null || !cursor.MoveNext() || cursor.Current != a) return -1;
        var copy = cursor.GetEnumerator();
        if (!cursor.MoveNext() || cursor.Current != b || copy.Current != a) return -2;
        if (!cursor.MoveNext() || cursor.Current != a || cursor.MoveNext() ||
            cursor.Current != null || cursor.MoveNext()) return -3;
        return copy.MoveNext() && copy.Current == b && chain == a + b ? copy.Current(x) : -4;
    }

    public static int Single(int x)
    {
        var t = new Mailbox<int>(x ^ 17);
        var a = new Route<int, int>(t.Read<string>);
        var cursor = Delegate.EnumerateInvocationList(a);
        if (!cursor.MoveNext() || cursor.Current != a) return -1;
        var value = cursor.Current(x);
        return !cursor.MoveNext() && cursor.Current == null ? value : -1;
    }

    public static int Empty(int x)
    {
        var cursor = Delegate.EnumerateInvocationList<Route<int, int>>(null);
        return !cursor.MoveNext() && cursor.Current == null && !cursor.MoveNext() ? x ^ 47 : -1;
    }

    public static int Interrupt(int x)
    {
        var owner = new Mailbox<int>(x ^ 31);
        var other = new Other.Mailbox<int>(x ^ 71);
        var write = new Route<int, int>(owner.Write<string>);
        var stop = new Route<int, int>(owner.Divide<int>);
        var skipped = new Route<int, int>(other.Write<int>);
        var chain = write + stop + skipped;
        try { return chain(0); }
        catch (DivideByZeroException)
        {
            GC.Collect();
            return owner.Read<int>(x) == 0 ? other.Read<int>(x) : -1;
        }
    }

    public static int Dynamic(int x)
    {
        var t = new Mailbox<int>(x ^ 37);
        var first = new Seed(t.Divide<string>).Method.CreateDelegate<Hidden<int, int>>(t);
        var next = new Seed(t.Write<int>).Method.CreateDelegate<Hidden<int, int>>(t);
        var chain = first + next;
        try { chain.DynamicInvoke(0); }
        catch (System.Reflection.TargetInvocationException e)
        {
            return e.InnerException is DivideByZeroException && t.Read<int>(x) == (x ^ 37)
                ? (int)(chain - first).DynamicInvoke(x ^ 67)! : -1;
        }
        return -1;
    }

    public static int Untyped(int x)
    {
        var t = new Mailbox<int>(x ^ 71);
        Delegate a = new Route<int, int>(t.Read<string>);
        var cursor = Delegate.EnumerateInvocationList(a);
        return cursor.MoveNext() && cursor.Current == a ? (int)cursor.Current.DynamicInvoke(x)! : -1;
    }

    public static int Reduced(int x)
    {
        var east = new Mailbox<int>(x ^ 11);
        var other = new Mailbox<int>(x ^ 29);
        var west = new Other.Mailbox<int>(x ^ 61);
        var a = new Route<int, int>(east.Read<int>);
        var b = new Route<int, int>(other.Read<int>);
        var c = new Route<int, int>(west.Read<int>);
        var chain = a + b + c + a + b;
        int sum = 0;
        foreach (var item in Delegate.EnumerateInvocationList(chain - (a + b)))
        {
            GC.Collect();
            sum = unchecked(sum * 7 + item(x));
        }
        return sum;
    }

    public static int OnlyRoot(int x)
    {
        var cursor = Delegate.EnumerateInvocationList(
            new Route<int, int>(new Mailbox<int>(x ^ 17).Read<string>) +
            new Route<int, int>(new Other.Mailbox<int>(x ^ 47).Read<int>));
        GC.Collect();
        if (!cursor.MoveNext()) return -1;
        GC.Collect();
        var first = cursor.Current(x);
        if (!cursor.MoveNext()) return -2;
        GC.Collect();
        var last = cursor.Current(x);
        return cursor.MoveNext() ? -3 : unchecked(first * 37 + last);
    }

    public static int Resume(int x)
    {
        var owner = new Mailbox<int>(x ^ 3);
        var other = new Other.Mailbox<int>(x ^ 97);
        var stop = new Route<int, int>(owner.Divide<int>);
        var next = new Route<int, int>(other.Read<string>);
        var cursor = Delegate.EnumerateInvocationList(stop + next);
        if (!cursor.MoveNext()) return -1;
        try { return cursor.Current(0); }
        catch (DivideByZeroException)
        {
            GC.Collect();
            return cursor.Current == stop && cursor.MoveNext() ? cursor.Current(x) : -2;
        }
    }

    public static int WestList(int x)
    {
        var owner = new Other.Mailbox<int>(x ^ 7);
        var a = new Other.Route<int, int>(owner.Apply<string>);
        var b = new Other.Route<int, int>(owner.Read<int>);
        var cursor = Delegate.EnumerateInvocationList(a + b);
        return cursor.MoveNext() && cursor.Current == a && cursor.MoveNext() && cursor.Current == b
            ? cursor.Current(x) : -1;
    }

    public static int RuntimeList(int x)
    {
        var owner = new Mailbox<int>(x ^ 17);
        var a = new Func<int, int>(owner.Apply<string>);
        var b = new Func<int, int>(owner.Read<int>);
        int sum = 0;
        foreach (var item in Delegate.EnumerateInvocationList(a + b))
            sum = unchecked(sum * 11 + item(x));
        return sum;
    }

    public static int Embedded(int x)
    {
        var owner = new Mailbox<int>(x ^ 61);
        var a = new Seed(owner.Read<string>).Method.CreateDelegate<Opaque<int, int>>(owner);
        var cursor = Delegate.EnumerateInvocationList(a);
        GC.Collect();
        if (!cursor.MoveNext()) return -1;
        return (int)cursor.Current.DynamicInvoke(x)!;
    }

    public static int Distinct(int x)
    {
        var owner = new Mailbox<int>(x ^ 13);
        Delegate first = new Route<int, int>(owner.Read<int>);
        Delegate last = new Other.Route<int, int>(owner.Read<int>);
        try { Delegate.Combine(first, last); }
        catch (ArgumentException)
        {
            try { Delegate.Remove(first, last); }
            catch (ArgumentException)
            {
                return first != last ? owner.Read<int>(x) : -1;
            }
        }
        return -2;
    }

    public static int Recover(int x) => x ^ 53;
}
