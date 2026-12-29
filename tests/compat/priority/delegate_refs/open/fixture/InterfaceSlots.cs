using System;

public static class InterfaceSlots
{
    private interface IDefault
    {
        void Signal(int x) => Step(x);

        int Step(int x)
        {
            order = unchecked(order * 11 + 1);
            return unchecked(x + 1);
        }
    }

    private interface IRequired
    {
        int Run(int x);
    }

    private interface IDerived : IDefault
    {
        int IDefault.Step(int x)
        {
            order = unchecked(order * 11 + 9);
            return unchecked(x + 31);
        }
    }

    private interface IOther
    {
        void Signal(int x) => Step(x);
        int Step(int x) => unchecked(x + 37);
    }

    private interface IMarker : IDefault { }
    private interface IRival : IDefault { int IDefault.Step(int x) => unchecked(x + 41); }
    private interface IReabstract : IDerived { abstract int IDefault.Step(int x); }

    private sealed class Default : IDefault { }
    private sealed class Derived : IDerived { }
    private sealed class Other : IOther { }
    private sealed class Chosen : IDerived, IMarker { }

    private sealed class Throwing : IDefault
    {
        public int Step(int x)
        {
            order = unchecked(order * 11 + 10);
            GC.Collect();
            throw new InvalidOperationException();
        }
    }

    private class Explicit : IDefault, IRequired
    {
        public int State;

        int IDefault.Step(int x)
        {
            order = unchecked(order * 11 + 2);
            GC.Collect();
            return State = unchecked(State * 3 + x);
        }

        int IRequired.Run(int x)
        {
            order = unchecked(order * 11 + 3);
            return State = unchecked(State * 5 + x);
        }

        public int Step(int x)
        {
            order = unchecked(order * 11 + 4);
            return State = unchecked(State * 7 + x);
        }
    }

    private sealed class ExplicitChild : Explicit { }

    private class Parent : IDefault, IRequired
    {
        public int State;
        public virtual int Step(int x)
        {
            order = unchecked(order * 11 + 5);
            return State = unchecked(State * 13 + x);
        }

        public int Run(int x)
        {
            order = unchecked(order * 11 + 6);
            return State = unchecked(State * 17 + x);
        }
    }

    private sealed class Child : Parent
    {
        public override int Step(int x)
        {
            order = unchecked(order * 11 + 7);
            return State = unchecked(State * 19 + x);
        }
    }

    private delegate int Open(IDefault receiver, int x);
    private delegate int Required(IRequired receiver, int x);
    private delegate int Narrow(Explicit receiver, int x);
    private delegate int DerivedOpen(IDerived receiver, int x);
    private delegate int OtherOpen(Other receiver, int x);
    private static int order;
    private static Open saved;

    private static int ViaDefault(IDefault receiver, int x) => receiver.Step(x);
    private static void ViaSignal(IDefault receiver, int x) => receiver.Signal(x);
    private static int ViaRequired(IRequired receiver, int x) => receiver.Run(x);

    private static int Middle(IDefault receiver, int x)
    {
        order = unchecked(order * 11 + 8);
        GC.Collect();
        return unchecked(x + 13);
    }

    public static int RawDefault(int x)
    {
        order = 0;
        var d = new Open(ViaDefault);
        var group = d + new Open(Middle) + d;
        int sum = group(new Explicit { State = 2 }, x);
        sum = unchecked(sum * 17 + group(new Child { State = 3 }, x));
        sum = unchecked(sum * 17 + d(new Default(), x));
        try { sum ^= d(null, x); }
        catch (NullReferenceException) { sum ^= 101; }
        return unchecked(sum ^ order ^ (d.Target == null ? 19 : 23));
    }

    public static int RawRequired(int x)
    {
        order = 0;
        var d = new Required(ViaRequired);
        int sum = d(new Explicit { State = 3 }, x);
        return unchecked(sum * 19 + d(new Child { State = 5 }, x) + order);
    }

    public static int Bound(int x)
    {
        order = 0;
        IDefault target = new Explicit { State = 7 };
        var d = new Func<int, int>(target.Step);
        var plain = new Func<int, int>(((Explicit)target).Step);
        int flags = (d.Target == target ? 1 : 0) | (d.Method != plain.Method ? 2 : 0);
        return unchecked((d + plain)(x) * 19 + order + flags);
    }

    public static int RawGeneric(int x)
    {
        order = 0;
        var d = new Func<IDefault, int, int>(ViaDefault);
        int sum = d(new Explicit { State = 13 }, x);
        return unchecked(sum * 11 + d(new Derived(), x) + order);
    }

    public static int RawAction(int x)
    {
        order = 0;
        var signal = new Action<IDefault, int>(ViaSignal);
        var receiver = new Explicit { State = 17 };
        (signal + signal)(receiver, x);
        signal(new Derived(), x);
        return unchecked(receiver.State * 7 + order);
    }

    public static int OpenAgain(int x)
    {
        order = 0;
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        var d = (Open)Delegate.CreateDelegate(typeof(Open), source.Method);
        var m = new Open(Middle);
        var group = d + m + d + m + d;
        group -= m + d;
        saved = (Open)Delegate.Combine(group.GetInvocationList());
        var result = saved(new Explicit { State = 5 }, x);
        return unchecked(result * 31 + order + (d.Target == null && group == saved ? 3 : 0));
    }

    public static int InvokeSaved(int x)
    {
        order = 0;
        GC.Collect();
        return unchecked((int)saved.DynamicInvoke(new Child { State = 23 }, x) * 13 + order);
    }

    public static int NarrowAgain(int x)
    {
        order = 0;
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        var d = (Narrow)Delegate.CreateDelegate(typeof(Narrow), source.Method);
        return unchecked(d(new Explicit { State = 7 }, x) * 23 + order);
    }

    public static int DerivedAgain(int x)
    {
        order = 0;
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        var d = (DerivedOpen)Delegate.CreateDelegate(typeof(DerivedOpen), source.Method);
        return unchecked(d(new Derived(), x) * 17 + order);
    }

    public static int ExplicitAgain(int x)
    {
        order = 0;
        IDefault owner = new Explicit();
        var source = new Func<int, int>(owner.Step);
        var d = (Narrow)Delegate.CreateDelegate(typeof(Narrow), source.Method);
        int total = d(new Explicit { State = 17 }, x);
        if (Delegate.CreateDelegate(typeof(Open), source.Method, false) == null) total ^= 13;
        try { total ^= d(null, x); }
        catch (NullReferenceException) { total ^= 71; }
        return unchecked(total + order);
    }

    public static int ExplicitClosed(int x)
    {
        order = 0;
        IDefault owner = new Explicit();
        var source = new Func<int, int>(owner.Step);
        var instance = new ExplicitChild { State = 23 };
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), instance, source.Method);
        var direct = new Func<int, int>(((IDefault)instance).Step);
        int flags = (d == direct ? 1 : 0) | (d.Method == direct.Method ? 2 : 0);
        var pair = d + new Func<int, int>(instance.Step);
        return unchecked(pair(x) * 31 + order + flags);
    }

    public static int RejectOther(int x)
    {
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        if (Delegate.CreateDelegate(typeof(OtherOpen), source.Method, false) != null) return 1;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), new Other(), source.Method, false) != null) return 2;
        try { Delegate.CreateDelegate(typeof(OtherOpen), source.Method); }
        catch (ArgumentException) { return unchecked(x + 103); }
        return 3;
    }

    public static int StopAndRecover(int x)
    {
        order = 0;
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        var d = (Open)Delegate.CreateDelegate(typeof(Open), source.Method);
        var middle = new Open(Middle);
        var group = middle + d + middle;
        int result = 0;
        try { result = group(new Throwing(), x); }
        catch (InvalidOperationException) { result = 1; }
        try { group.DynamicInvoke(new Throwing(), x); }
        catch (System.Reflection.TargetInvocationException error)
        {
            if (error.InnerException is InvalidOperationException) result |= 2;
        }
        int before = order;
        order = 0;
        int recovered = d(new Explicit { State = 19 }, x);
        return unchecked(before * 101 + recovered * 31 + result + order);
    }

    public static int CloseAgain(int x)
    {
        order = 0;
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        IDefault target = new Explicit { State = 11 };
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), target, source.Method);
        var direct = new Func<int, int>(target.Step);
        int flags = (d == direct ? 1 : 0) | (d.Method == direct.Method ? 2 : 0);
        var group = d + direct + d;
        group -= direct;
        return unchecked(group(x) * 29 + order + flags);
    }

    public static int FaultingSlot(int x)
    {
        order = 0;
        var open = new Open(ViaDefault);
        var middle = new Open(Middle);
        saved = middle + open + middle;
        int result = open(new Explicit { State = 29 }, x);
        try { result ^= saved(new Chosen(), x); }
        catch (System.Runtime.AmbiguousImplementationException) { result ^= 113; }
        catch (EntryPointNotFoundException) { result ^= 127; }
        return unchecked(result * 23 + order);
    }

    public static int AfterFault(int x)
    {
        order = 0;
        GC.Collect();
        int result = saved(new Child { State = 31 }, x);
        return unchecked(result * 43 + order);
    }

    public static int CloseFault(int x)
    {
        IDefault owner = new Default();
        var source = new Func<int, int>(owner.Step);
        int step = 0;
        try
        {
            var closed = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Chosen(), source.Method);
            step = 1;
            return closed(x);
        }
        catch (System.Runtime.AmbiguousImplementationException) { return unchecked(x + 137 + step); }
        catch (EntryPointNotFoundException) { return unchecked(x + 149 + step); }
    }
}
