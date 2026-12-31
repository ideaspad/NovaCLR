using System;
using System.Runtime.CompilerServices;
using System.Threading;

namespace Unrelated;

public static class Ownership
{
    class Base
    {
        public int X;
        public int Y;
        public Base(int x) { X = x; Y = x + 1; }
    }

    sealed class Link : Base
    {
        public static int Calls;
        public Base Child;
        public Link(int x) : base(x) { Calls++; Child = new Base(x + 3); }
        public Link Copy() => (Link)MemberwiseClone();
    }

    public static int Graph(int n)
    {
        var source = new Link(n);
        int before = Link.Calls;
        int identity = RuntimeHelpers.GetHashCode(source);
        Monitor.Enter(source);
        Link clone;
        try { clone = source.Copy(); }
        finally { Monitor.Exit(source); }
        if (source == clone || source.Child != clone.Child || Link.Calls != before) return -71;
        if (identity != RuntimeHelpers.GetHashCode(source)) return -72;
        clone.X += 7;
        clone.Child.X += 13;
        int result = source.X + clone.X;
        clone.Child = null;
        GC.Collect();
        return result + source.Child.X + clone.Y;
    }

    public static int Numeric(int n)
    {
        var source = new[] { n, n + 1 };
        int identity = RuntimeHelpers.GetHashCode(source);
        Monitor.Enter(source);
        int[] clone;
        try { clone = (int[])source.Clone(); }
        finally { Monitor.Exit(source); }
        if (source == clone || identity != RuntimeHelpers.GetHashCode(source)) return -73;
        clone[0] += 11;
        GC.Collect();
        return clone[0] + source[0] + source[1];
    }

    struct Pair
    {
        public Base X;
        public Base Y;
    }

    static Pair[] CloneThenRelease(int n)
    {
        var source = new Pair[1024];
        source[0].X = new Base(n);
        source[1023].X = new Base(n + 3);
        source[1023].Y = new Base(n + 1);
        int identity = RuntimeHelpers.GetHashCode(source);
        Monitor.Enter(source);
        Pair[] clone;
        try { clone = (Pair[])source.Clone(); }
        finally { Monitor.Exit(source); }
        if (source == clone || identity != RuntimeHelpers.GetHashCode(source)) return null;
        return clone;
    }

    public static int Boundary(int n)
    {
        Pair[] clone = CloneThenRelease(n);
        GC.Collect();
        return clone[0].X.X + clone[1023].Y.X;
    }

    sealed class Half
    {
        public static Half Saved;
        public static int Calls;
        public Base Child;
        public Half(int n)
        {
            Calls++;
            Child = new Base(n);
            Saved = this;
            throw null;
        }
    }

    public static int Partial(int n)
    {
        int before = Half.Calls;
        Half result = null;
        try { result = new Half(n); }
        catch (NullReferenceException)
        {
            GC.Collect();
            if (result != null || Half.Calls - before != 1) return -75;
            int value = Half.Saved.Child.X + 1;
            Half.Saved = null;
            GC.Collect();
            return value;
        }
        return -76;
    }

    sealed class Owned
    {
        ~Owned() { Half.Calls++; }
    }

    public static int NeedsFinalizer(int n)
    {
        Half.Calls++;
        _ = new Owned();
        return n;
    }

    public static int NeedsWeak(int n)
    {
        Half.Calls++;
        var value = new WeakReference(new Base(n));
        return value.IsAlive ? n : 0;
    }
}
