extern alias east;
extern alias west;
using System;
using East = east::Shared.Emitter;
using West = west::Shared.Emitter;
using E = east::Shared.Mixer;
using W = west::Shared.Mixer;

public static class Client
{
    private static int visits;
    private static Func<int, int> saved;
    private static Func<int, int> ending;

    private static int Observe(int x)
    {
        visits = unchecked(visits * 7 + 3);
        GC.Collect();
        return unchecked(x * 13 + 1);
    }

    private static void Noted(int x)
    {
        visits = unchecked(visits * 7 + x);
        GC.Collect();
    }

    private static int Change(int x)
    {
        saved = E.Cut(saved, ending);
        visits = unchecked(visits * 11 + 5);
        GC.Collect();
        return unchecked(x - 19);
    }

    public static int Baseline(int x)
    {
        var a = new East(3);
        var b = new West(5);
        var group = new Func<int, int>(a.Step) + new Func<int, int>(b.Step);
        return unchecked(E.Apply(group, x) * 11 + a.Read());
    }

    public static int Identity(int x)
    {
        var target = new West(7);
        var f = new Func<int, int>(target.Step);
        var copy = E.Pass(f);
        int flags = (ReferenceEquals(f, copy) ? 1 : 0) | (copy.Target == target ? 2 : 0);
        return unchecked(copy(x) * 13 + flags);
    }

    public static int Immediate(int x)
    {
        var first = new East(13);
        var second = new West(19);
        return unchecked(E.Run(new Func<int, int>(first.Step), new Func<int, int>(second.Step), x) * 13
                         + first.Read());
    }

    public static int Alternate(int x)
    {
        var east = new East(11);
        var west = new West(17);
        var first = E.Join(new Func<int, int>(east.Step), new Func<int, int>(West.Compute));
        var last = W.Join(new Func<int, int>(East.Compute), new Func<int, int>(west.Step));
        var group = E.Join(first, last);
        GC.Collect();
        int flags = (group.Target == west ? 1 : 0) | (group.Method == last.Method ? 2 : 0);
        return unchecked(group(x) * 17 + east.Read() + flags);
    }

    public static int Local(int x)
    {
        visits = 0;
        var a = new Func<int, int>(Observe);
        var b = new Func<int, int>(new West(23).Step);
        return unchecked(E.Twice(a, b, x) * 11 + visits);
    }

    public static int Instance(int x)
    {
        var foreign = new East(29);
        var last = new West(37);
        var group = foreign.Chain(new Func<int, int>(East.Compute), new Func<int, int>(last.Step));
        return unchecked(group(x) * 13 + foreign.Read() + (group.Target == last ? 1 : 0));
    }

    public static int NullAndDuplicate(int x)
    {
        var target = new West(7);
        var f = new Func<int, int>(target.Step);
        var pair = E.Join(f, f);
        var single = W.Cut(pair, f);
        int flags = (ReferenceEquals(single, f) ? 1 : 0) | (ReferenceEquals(E.Join(f, null), f) ? 2 : 0)
                    | (ReferenceEquals(W.Join(null, f), f) ? 4 : 0) | (W.Cut(f, f) == null ? 8 : 0)
                    | (E.Join(null, null) == null ? 16 : 0);
        return unchecked(single(x) * 19 + flags);
    }

    public static int Sequence(int x)
    {
        var a = new East(3);
        var b = new West(5);
        var left = new Func<int, int>(a.Step);
        var right = new Func<int, int>(b.Step);
        var pair = E.Join(left, right);
        var repeated = W.Join(E.Join(pair, pair), left);
        var shortened = E.Cut(repeated, pair);
        var cleaned = W.Clean(repeated, pair);
        int flags = (ReferenceEquals(cleaned, left) ? 1 : 0) |
                    (shortened.GetInvocationList().Length == 3 ? 2 : 0);
        return unchecked(shortened(x) * 23 + cleaned(x) * 7 + b.Read() + flags);
    }

    public static int Nested(int x)
    {
        visits = 3;
        var a = new Func<int, int>(Observe);
        var b = new Func<int, int>(new West(11).Step);
        return unchecked(E.Nested(a, b, x) * 13 + visits);
    }

    public static int Interrupt(int x)
    {
        visits = 1;
        var receiver = new West(31);
        var first = new Func<int, int>(Observe);
        var broken = new Func<int, int>(West.Divide);
        var last = new Func<int, int>(receiver.Step);
        var prefix = E.Join(first, broken);
        try
        {
            return E.Run(prefix, last, 0);
        }
        catch (DivideByZeroException ex)
        {
            int flags = (receiver.Read() == 31 ? 1 : 0) | (ex.TargetSite == broken.Method ? 2 : 0);
            int before = visits;
            int result = W.Run(first, last, x);
            return unchecked(result * 37 + before * 17 + visits + flags);
        }
    }

    public static int StopNested(int x)
    {
        var receiver = new West(41);
        var before = new Func<int, int>(receiver.Step);
        var fault = new Func<int, int>(East.Divide);
        int flags = 0;
        try
        {
            return W.Nested(before, fault, 0);
        }
        catch (DivideByZeroException)
        {
            flags = receiver.Read();
        }
        return unchecked(before(x) * 31 + flags);
    }

    public static int Notify(int x)
    {
        visits = 11;
        var east = new East(5);
        var west = new West(5);
        var left = E.Merge(new Action<int>(east.Append), new Action<int>(Noted));
        var right = new Action<int>(west.Append);
        W.Notify(left, right, x);
        return unchecked(east.Read() * 17 + west.Read() * 23 + visits);
    }

    public static int ObjectLast(int x)
    {
        var east = new East(11);
        var west = new West(23);
        var a = new Func<object, object>(east.ReturnThis);
        var b = new Func<object, object>(west.ReturnThis);
        var pair = E.Select(a, b);
        GC.Collect();
        int flags = (pair(east) == west ? 1 : 0) |
                    (W.Read(pair, new Func<object, object>(East.Echo), east) == east ? 2 : 0) |
                    (E.Read(pair, new Func<object, object>(West.Empty), east) == null ? 4 : 0);
        return unchecked(east.Read() * 19 + west.Read() * 13 + flags + x);
    }

    public static int ClosedFirst(int x)
    {
        var target = new West(17);
        var open = new Func<object, int, int>(East.Bound);
        var f = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), target, open.Method);
        var g = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), null, open.Method);
        var both = E.Join(new Func<int, int>(target.Step), f);
        return unchecked(W.Run(both, g, x) * 13 + both(x) + (both.Target == target ? 7 : 0));
    }

    public static int Reentrant(int x)
    {
        visits = 0;
        var target = new East(13);
        ending = new Func<int, int>(target.Step);
        saved = W.Join(new Func<int, int>(Change), ending);
        int first = E.Apply(saved, x);
        int second = W.Apply(saved, ~x);
        return unchecked(first * 37 + second * 13 + visits + target.Read());
    }

    public static int Publish(int x)
    {
        saved = E.Join(new Func<int, int>(Observe), new Func<int, int>(new West(7).Step));
        visits = 5;
        return unchecked(saved(x) * 19 + visits);
    }

    public static int Restore(int x)
    {
        GC.Collect();
        visits = 3;
        var original = W.Pass(saved);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), original.Target, original.Method);
        int flags = (ReferenceEquals(original, saved) ? 1 : 0) | (copy.Method == original.Method ? 2 : 0);
        return unchecked(E.Apply(original, x) * 19 + copy(x) * 23 + visits + flags);
    }

    public static int MissingAndNull(int x)
    {
        int flags = 0;
        try
        {
            E.Run(null, null, x);
        }
        catch (NullReferenceException)
        {
            flags = 1;
        }
        var last = new Func<int, int>(East.Compute);
        return unchecked(E.Apply(E.Join(null, last), x) * 23 + flags);
    }

    public static int Mismatch(int x)
    {
        visits = 13;
        int flags = 0;
        var good = new Func<int, int>(Observe);
        var action = new Action<int>(Noted);
        try
        {
            return E.Different(good, action)(x);
        }
        catch (ArgumentException)
        {
            if (visits == 13) flags = 1;
        }
        return unchecked(W.Run(good, new Func<int, int>(West.Compute), x) * 17 + flags + visits);
    }

    private static void Fall(int x)
    {
        visits = unchecked(visits * 11 + 1);
        visits = 23 / x;
    }

    public static int StopAction(int x)
    {
        visits = 7;
        var target = new East(41);
        var first = W.Merge(new Action<int>(Noted), new Action<int>(Fall));
        var last = new Action<int>(target.Append);
        int flags = 0;
        try
        {
            E.Notify(first, last, 0);
        }
        catch (DivideByZeroException)
        {
            if (target.Read() == 41) flags |= 1;
        }
        finally
        {
            flags |= 2;
            GC.Collect();
        }
        int before = visits;
        W.Notify(new Action<int>(Noted), last, x);
        return unchecked(target.Read() * 19 + visits * 7 + before + flags);
    }

    public static int Captured(int x)
    {
        int n = unchecked(x + 7);
        var target = new West(5);
        Func<int, int> closure = value =>
        {
            n = unchecked(n * 13 + value);
            GC.Collect();
            return target.Step(n);
        };
        var group = E.Join(new Func<int, int>(target.Step), closure);
        int first = W.Apply(group, x);
        int second = E.Apply(group, ~x);
        return unchecked(first * 17 + second * 19 + n);
    }

    public static int Recovery(int x)
    {
        visits = 0;
        int result = E.Run(new Func<int, int>(Observe), new Func<int, int>(East.Compute), x);
        return unchecked(result * 11 + visits);
    }
}
