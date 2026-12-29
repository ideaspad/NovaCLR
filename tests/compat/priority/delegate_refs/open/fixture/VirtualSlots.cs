using System;

public static class VirtualSlots
{
    private class Root
    {
        public int State;

        public virtual int Apply(int x)
        {
            trace = unchecked(trace * 13 + 1);
            return State = unchecked(State * 3 + x);
        }

        public virtual int Different(string text) => text.Length;
        public virtual bool WrongReturn(int x) => x >= 0;
        public virtual int WrongPrimitive(bool test) => test ? 1 : 0;
    }

    private class Branch : Root
    {
        public override int Apply(int x)
        {
            trace = unchecked(trace * 13 + 2);
            return State = unchecked(State * 5 + x);
        }
    }

    private sealed class Tip : Branch
    {
        public Func<int, int> DirectBase() => new Func<int, int>(base.Apply);

        public override int Apply(int x)
        {
            trace = unchecked(trace * 13 + 3);
            GC.Collect();
            return State = unchecked(State * 7 + x);
        }
    }

    private class Shadow : Branch
    {
        public new virtual int Apply(int x)
        {
            trace = unchecked(trace * 13 + 4);
            return State = unchecked(State * 11 + x);
        }
    }

    private sealed class Hidden : Shadow
    {
        public override int Apply(int x)
        {
            trace = unchecked(trace * 13 + 5);
            return State = unchecked(State * 17 + x);
        }
    }

    private static int trace;
    private delegate int Transform(Root receiver, int x);
    private static Transform saved;

    // The reference writer redirects only this method group's ldftn operand.
    private static int Template(Root receiver, int x)
    {
        trace = unchecked(trace * 13 + 6);
        return receiver == null ? x : receiver.State = unchecked(receiver.State * 19 + x);
    }

    private static int Between(Root receiver, int x)
    {
        trace = unchecked(trace * 13 + 7);
        return receiver.State ^ x;
    }

    public static int Construct(int x)
    {
        trace = 0;
        var open = new Func<Root, int, int>(Template);
        var middle = new Func<Root, int, int>(Between);
        var group = open + middle + open + middle + open;
        group -= middle + open;
        var copy = (Func<Root, int, int>)group.Clone();
        var replay = (Func<Root, int, int>)Delegate.Combine(copy.GetInvocationList());
        int total = open(new Root { State = 1 }, x);
        total = unchecked(total * 31 + replay(new Tip { State = 3 }, x));
        total = unchecked(total * 31 + replay(new Hidden { State = 5 }, x));
        if (open.Target == null && copy.Target == null && replay == group) total ^= 23;
        try { total ^= open(null, x); }
        catch (NullReferenceException) { total ^= 71; }
        return total ^ trace;
    }

    public static int Custom(int x)
    {
        trace = 0;
        var open = new Transform(Template);
        var callback = open + new Transform(Between) + open;
        saved = callback;
        var receiver = new Tip { State = 29 };
        return unchecked(callback(receiver, x) * 13 + trace);
    }

    // The previous entry's creating plan is no longer active here.
    public static int CallSaved(int x)
    {
        trace = 0;
        GC.Collect();
        var receiver = new Hidden { State = 7 };
        return unchecked((int)saved.DynamicInvoke(receiver, x) * 17 + trace);
    }

    public static int DirectBaseCall(int x)
    {
        trace = 0;
        var receiver = new Tip { State = 11 };
        var bound = receiver.DirectBase();
        var direct = new Func<int, int>(receiver.Apply);
        int result = (bound + direct)(x);
        return unchecked(trace * 257 + result);
    }

    public static int BindFromOverride(int x)
    {
        trace = 0;
        var source = new Func<int, int>(new Branch().Apply);
        var target = new Tip { State = 31 };
        var rebound = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), target, source.Method, false);
        if (rebound == null) return -1;
        int result = rebound(x);
        if (rebound == new Func<int, int>(target.Apply)) result ^= 11;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), new Root(), source.Method, false) == null) result ^= 23;
        return unchecked(result + trace * 11);
    }

    public static int RebindDirectBase(int x)
    {
        trace = 0;
        var source = new Tip().DirectBase();
        var target = new Tip { State = 37 };
        var rebound = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), target, source.Method);
        int result = rebound(x);
        return unchecked(result + trace * 41);
    }

    public static int Rebind(int x)
    {
        trace = 0;
        var source = new Func<int, int>(new Root().Apply);
        var target = new Tip { State = 13 };
        var closed = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), target, source.Method);
        var direct = new Func<int, int>(target.Apply);
        int flags = closed.Target == target ? 1 : 0;
        if (direct == closed) flags |= 2;
        if (closed.Method == direct.Method) flags |= 4;
        var group = closed + direct + closed;
        group -= direct;
        var result = group(x);
        return unchecked((trace * 257 + result) * 17 + flags);
    }

    public static int CloseShadow(int x)
    {
        trace = 0;
        var source = new Func<int, int>(new Root().Apply);
        var target = new Hidden { State = 17 };
        var closed = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), target, source.Method);
        var direct = new Func<int, int>(target.Apply);
        var pair = closed + direct;
        int result = pair(x);
        return unchecked((trace * 29 + result) ^ (closed == direct ? 7 : 0));
    }

    public static int NullBinding(int x)
    {
        trace = 0;
        var source = new Func<int, int>(new Root().Apply);
        int step = 0;
        try
        {
            var closed = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), null, source.Method);
            step = 1;
            return closed(x);
        }
        catch (NullReferenceException) { return unchecked(x + step * 100 + trace); }
        catch (ArgumentException) { return unchecked(x - 200 + step); }
    }
}
