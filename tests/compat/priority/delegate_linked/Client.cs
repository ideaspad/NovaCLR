extern alias east;
extern alias west;
using System;
using System.Diagnostics;
using East = east::Shared.Emitter;
using West = west::Shared.Emitter;
using EastBranch = east::Shared.Branch;
using EastRelay = east::Shared.Relay;
using WestRelay = west::Shared.Relay;

public static class Client
{
    private sealed class Item { public int State; }
    private static Func<int, int> saved;
    private static int count;

    private static int Middle(int x)
    {
        count = unchecked(count * 7 + 3);
        GC.Collect();
        return x;
    }

    public static int Direct(int x) => unchecked(East.Compute(x) + West.Compute(x));
    public static int Static(int x)
    {
        var left = new Func<int, int>(East.Compute);
        var right = new Func<int, int>(West.Compute);
        int flags = (left.Method != right.Method ? 1 : 0) | (left != right ? 2 : 0);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), right.Method);
        if (copy == right && copy.Target == null) flags |= 4;
        var group = left + right + left;
        group -= left;
        return unchecked(group(x) * 11 + left(x) + flags);
    }

    public static int Save(int x)
    {
        var left = new Func<int, int>(East.Compute);
        var right = new Func<int, int>(West.Compute);
        saved = left + new Func<int, int>(Middle) + right;
        return unchecked(saved(x) + left(x));
    }

    public static int Load(int x)
    {
        count = 0;
        GC.Collect();
        return unchecked((int)saved.DynamicInvoke(x) * 13 + count);
    }

    public static int Reference(int x)
    {
        var source = new Func<object, int, int>(East.Project);
        var item = new Item { State = x };
        var bound = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), item, source.Method);
        var second = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), null, source.Method);
        return unchecked(bound(x) * 23 + second(x) + (bound.Target == item ? 37 : -19));
    }

    public static int Identity(int x)
    {
        var source = new Func<object, object, int, int>(West.Compare);
        var item = new Item { State = x };
        var bound = (Func<object, int, int>)Delegate.CreateDelegate(typeof(Func<object, int, int>), item, source.Method);
        var other = new Item { State = x };
        GC.Collect();
        return unchecked(bound(item, x) * 73 + bound(other, x) + (bound.Target == item ? 1 : 0));
    }

    public static int Instance(int x)
    {
        var receiver = new East(11);
        var left = new Func<int, int>(receiver.Step);
        var right = new Func<int, int>(new West(13).Step);
        GC.Collect();
        return unchecked((left + right + left)(x) * 7 + right(x) + (left.Target == receiver ? 1 : 0));
    }

    public static int Virtual(int x)
    {
        East receiver = new East(7);
        if ((x & 1) != 0) receiver = new EastBranch(2);
        var handler = new Func<int, int>(receiver.Push);
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), receiver, handler.Method);
        GC.Collect();
        int flags = (handler.Target == receiver ? 1 : 0) | (handler == copy ? 2 : 0);
        return unchecked(handler(x) * 7 + copy(x) + flags);
    }

    public static int Rebind(int x)
    {
        var basis = new Func<int, int>(new East(11).Push);
        var child = new EastBranch(9);
        var derived = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), child, basis.Method);
        var direct = new Func<int, int>(child.Push);
        int flags = (derived == direct ? 1 : 0) | (derived.Method != basis.Method ? 2 : 0);
        return unchecked(derived(x) * 3 + direct(x) + flags);
    }

    public static int WrongReceiver(int x)
    {
        var target = new Func<int, int>(new East(7).Step);
        var other = new West(7);
        int found = Delegate.CreateDelegate(typeof(Func<int, int>), other, target.Method, false) == null ? 1 : 0;
        try
        {
            Delegate.CreateDelegate(typeof(Func<int, int>), other, target.Method);
        }
        catch (ArgumentException)
        {
            found |= 2;
        }
        return unchecked(target(x) * 13 + found);
    }

    public static int NullReceiver(int x)
    {
        East missing = null;
        try
        {
            return new Func<int, int>(missing.Push)(x);
        }
        catch (NullReferenceException)
        {
            return new Func<int, int>(new East(19).Push)(x);
        }
    }

    public static int Recover(int x)
    {
        var broken = new Func<int, int>(East.Divide);
        var last = new Func<int, int>(Middle);
        count = 0;
        try
        {
            return unchecked((broken + last)(0) * 31);
        }
        catch (DivideByZeroException error)
        {
            int flags = error.TargetSite == broken.Method ? 1 : 0;
            int before = count;
            int result = unchecked((last + broken)(x | 1));
            return unchecked(before * 37 + result * 17 + count + flags);
        }
    }

    public static int Metadata(int x)
    {
        var first = new Func<int, int>(East.Compute);
        var second = new Func<int, int>(West.Compute);
        var method = first.Method;
        int flags = (method.MetadataToken == second.Method.MetadataToken ? 1 : 0) |
                    (method != second.Method ? 2 : 0) | (method.Name == "Compute" ? 4 : 0) |
                    (method.IsStatic ? 8 : 0) | (method.IsPublic ? 16 : 0);
        return unchecked(flags + first(x) * 3 + second(x));
    }

    public static int Mixed(int x)
    {
        var callback = new Func<int, int>(East.Compute);
        return unchecked(callback(x) - East.Compute(x + 1));
    }

    public static int Keep(int x)
    {
        East receiver = new East(19);
        if ((x & 1) != 0) receiver = new EastBranch(9);
        saved = new Func<int, int>(receiver.Push);
        return saved(x);
    }

    public static int Recall(int x)
    {
        GC.Collect();
        var copy = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), saved.Target, saved.Method);
        return unchecked(copy(x) * 13 + saved(x) + (saved == copy ? 1 : 0));
    }

    public static int Pair(int x)
    {
        var first = new East(5);
        var other = new East(7);
        var handler = new Func<int, int>(first.Push);
        int flags = (handler.Target == first ? 1 : 0) | (handler.Target != other ? 2 : 0);
        return unchecked(handler(x) * 17 + flags);
    }

    public static int ClassStatic(int x) => new Func<int, int>(EastRelay.Scale)(x);

    public static int Twice(int x)
    {
        var target = new Func<int, int>(new West(x).Step);
        var middle = new Func<int, int>(Middle);
        count = 0;
        int result = EastRelay.Twice(middle + target, x);
        return unchecked(result * 13 + count);
    }

    public static int Forward(int x)
    {
        var item = new Item { State = x };
        var source = new Func<object, object, int, int>(East.Compare);
        var bound = (Func<object, int, int>)Delegate.CreateDelegate(
            typeof(Func<object, int, int>), item, source.Method);
        return unchecked(WestRelay.Forward(bound, item, x) * 7 + WestRelay.Forward(bound, null, x));
    }

    public static int RelayRecovery(int x)
    {
        var callback = new Func<int, int>(West.Divide);
        int flags = 0;
        try
        {
            EastRelay.Twice(null, x);
        }
        catch (NullReferenceException)
        {
            flags |= 1;
        }
        try
        {
            EastRelay.Twice(callback, 3);
        }
        catch (DivideByZeroException)
        {
            flags |= 2;
        }
        return unchecked(EastRelay.Twice(new Func<int, int>(West.Compute), x) * 13 + flags);
    }

    public static int Notify(int x)
    {
        var target = new West(x);
        int result = EastRelay.Notify(new Action<int>(target.Append), x);
        return unchecked(result * 7 + target.Step(x));
    }

    public static int Receive(int x)
    {
        var target = new East(x);
        var callback = new Func<int, int>(new West(7).Step);
        int before = target.Receive(callback, x);
        return unchecked(before * 19 + target.Receive(callback, ~x));
    }

    public static int Diagnostic(int x)
    {
        var first = new Func<int, int>(East.Compute);
        var last = new Func<int, int>(West.Compute);
        var left = DiagnosticMethodInfo.Create(first);
        var right = DiagnosticMethodInfo.Create(first + last);
        int flags = (left.Name == "Compute" ? 1 : 0) | (right.Name == left.Name ? 2 : 0) |
                    (left.DeclaringTypeName == "Shared.Emitter" ? 4 : 0) |
                    (right.DeclaringTypeName == left.DeclaringTypeName ? 8 : 0) |
                    (left.DeclaringAssemblyName != right.DeclaringAssemblyName ? 16 : 0);
        return unchecked((first + last)(x) * 37 + flags);
    }
}
