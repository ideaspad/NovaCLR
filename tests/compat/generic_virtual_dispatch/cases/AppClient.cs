extern alias Twin;

using System;
using DispatchLib;
using Other = Twin::DispatchLib;

public sealed class Payload
{
    public int Value;
    public Payload Next;

    public Payload(int value)
    {
        Value = value;
        Next = this;
    }
}

public class LocalWorker : BaseWorker
{
    public LocalWorker(int value) : base(value + 5) { }

    public override int Step(int x) => x * 5 + 19;
    public override int Route<U>(U value) => base.Route<U>(value) + 100;

    public override U Echo<U>(U value)
    {
        GC.Collect();
        return base.Echo<U>(value);
    }

    public override int Join<U>(int first, U second, int x) => base.Join<U>(first, second, x) + 200;

    public override int CheckedRef<U>(U value, int x) where U : class =>
        base.CheckedRef<U>(value, x) + 300;

    public Func<int, int> BaseRouteInt() => base.Route<int>;
    public Func<string, int> BaseRouteStr() => base.Route<string>;
}

public class LocalSealed : LocalWorker
{
    public LocalSealed(int value) : base(value + 7) { }
    public sealed override int Route<U>(U value) => base.Route<U>(value) + 1000;
}

public class LocalHidden : LocalSealed
{
    public LocalHidden(int value) : base(value + 9) { }
    public new virtual int Route<U>(U value) => Step(29) + 5000;
}

public sealed class LocalHiddenChild : LocalHidden
{
    public LocalHiddenChild(int value) : base(value + 11) { }
    public override int Route<U>(U value) => Step(31) + 7000;
}

public sealed class LocalAbstractImpl : AbstractWorker
{
    public LocalAbstractImpl(int bias) : base(bias + 23) { }
    public override int Compute<U>(U value, int x) => GetBias() + x * 5 + 41;
}

public class LocalDirectFace : IGenericRoute<int>
{
    public virtual int Route<U>(U value) => 601;

    public virtual U Echo<U>(U value)
    {
        GC.Collect();
        return value;
    }

    public virtual int Join<U>(int first, U second, int x) => first * 7 + x + 602;
    public virtual int CheckedRef<U>(U value, int x) where U : class => value == null ? 603 : 604 + x;
}

public sealed class LocalSubFace : LocalDirectFace
{
    public override int Route<U>(U value) => 611;
    public override int Join<U>(int first, U second, int x) => first * 9 + x + 612;
}

public sealed class LocalContraFace : IGenericRoute<object>
{
    public int Route<U>(U value) => 701;
    public U Echo<U>(U value) => value;
    public int Join<U>(object first, U second, int x) => (first == null ? 702 : 703) + x;
    public int CheckedRef<U>(U value, int x) where U : class => value == null ? 704 : 705 + x;
}

public class ConcreteSelector : Selector<int>
{
    public override U Pick<U>(int seed, U left, U right)
    {
        GC.Collect();
        return (seed & 1) == 0 ? base.Pick<U>(seed, left, right) : right;
    }

    public Func<int, string, string, string> BasePickStr() => base.Pick<string>;
}

public sealed class ConcreteAbstractSelector : AbstractSelector<int>
{
    public ConcreteAbstractSelector(int tag) : base(tag + 3) { }

    public override U Transform<U>(int seed, U value)
    {
        GC.Collect();
        return value;
    }

    public override U Combine<U>(int seed, U left, U right) =>
        (seed & 1) == 0 ? base.Combine<U>(seed, left, right) : right;
}

public class GenericAbstractChild<T> : AbstractSelector<T>
{
    public GenericAbstractChild(T tag) : base(tag) { }
    public override U Transform<U>(T seed, U value) => value;
    public override U Combine<U>(T seed, U left, U right) => right;
}

public static class DispatchApp
{
    private static int DispatchThroughBase<U>(BaseWorker w, U value) => w.Route<U>(value);
    private static int DispatchThroughFace<U>(IGenericRoute<int> f, U value) => f.Route<U>(value);
    private static U DispatchThroughSelector<U>(Selector<int> s, int seed, U a, U b) => s.Pick<U>(seed, a, b);

    public static int Control(int x)
    {
        var w = new BaseWorker(x);
        return w.Route<int>(x) + w.Echo<string>("ok").Length;
    }

    public static int CallerOverrideClass(int x)
    {
        BaseWorker a = new LocalWorker(x);
        BaseWorker b = new BaseWorker(x);
        return a.Route<int>(x) + a.Route<string>("hi") * 3 - b.Route<int>(x) + a.Join<string>(x, "v", 2);
    }

    public static int CallerSealedAndHidden(int x)
    {
        BaseWorker asBase = new LocalHiddenChild(x);
        LocalSealed asSealed = new LocalHiddenChild(x);
        LocalHidden asHidden = new LocalHiddenChild(x);
        return asBase.Route<int>(x) + asSealed.Route<string>("s") * 2 + asHidden.Route<int>(x) * 3;
    }

    public static int CallerBaseDirectAndDelegate(int x)
    {
        var lw = new LocalWorker(x);
        var fInt = lw.BaseRouteInt();
        var fStr = lw.BaseRouteStr();
        var vInt = new Func<int, int>(lw.Route<int>);
        return fInt(x) * 3 + fStr("abc") * 5 + vInt(x) + (fInt == vInt ? 999 : 1);
    }

    public static int CallerAbstractBase(int x)
    {
        AbstractWorker a = new LocalAbstractImpl(x);
        var p = new Payload(x);
        var f = new Func<int, int, int>(a.Compute<int>);
        return a.Compute<int>(x, x + 1) + a.Compute<string>("s", x) + a.Compute<object>(p, x) + f(x, 2);
    }

    public static int CallerInterfaceInherited(int x)
    {
        IGenericRoute<int> f1 = new LocalWorker(x);
        IGenericRoute<int> f2 = new LocalSealed(x);
        IGenericRoute<int> f3 = new LocalHiddenChild(x);
        return f1.Route<int>(x) + f2.Route<string>("x") * 2 + f3.Route<int>(x) * 3 + f1.Join<int>(x, 4, 1);
    }

    public static int CallerInterfaceDirect(int x)
    {
        IGenericRoute<int> f1 = new LocalDirectFace();
        IGenericRoute<int> f2 = new LocalSubFace();
        return f1.Route<int>(x) + f2.Route<string>("s") * 2
            + f1.Join<int>(x, 1, 2) + f2.Join<string>(x, "k", 3)
            + f1.Echo<string>("abcd").Length;
    }

    public static int CallerInterfaceContravariant(int x)
    {
        IGenericRoute<string> face = new LocalContraFace();
        return face.Route<int>(x) + face.Route<string>("v") * 2
            + face.Join<int>("seed", x, 5) + face.Join<string>(null, "s", 6)
            + face.Echo<string>("hello").Length;
    }

    public static int CallerScopedOpenGeneric(int x)
    {
        BaseWorker bw = new LocalSealed(x);
        IGenericRoute<int> face = new LocalSubFace();
        Selector<int> sel = new ConcreteSelector();
        var p1 = new Payload(x + 1);
        var p2 = new Payload(x + 2);
        var picked = (Payload)DispatchThroughSelector<object>(sel, x, p1, p2);
        return DispatchThroughBase<int>(bw, x)
            + DispatchThroughBase<string>(bw, "s")
            + DispatchThroughBase<object>(bw, p1)
            + DispatchThroughFace<int>(face, x)
            + DispatchThroughFace<string>(face, "s")
            + DispatchThroughFace<object>(face, p2)
            + DispatchThroughSelector<int>(sel, x, x + 3, x + 9)
            + picked.Next.Value;
    }

    private static WeakReference AllocateAndDrop(BaseWorker w, int x)
    {
        var temp = new Payload(x + 77);
        var echoed = (Payload)w.Echo<object>(temp);
        if (!ReferenceEquals(echoed, temp)) return null;
        return new WeakReference(echoed);
    }

    public static int ObjectArgAndGcRoots(int x)
    {
        BaseWorker bw = new LocalWorker(x);
        IGenericRoute<int> face = new LocalDirectFace();
        Selector<int> sel = new ConcreteSelector();
        AbstractSelector<int> abs = new ConcreteAbstractSelector(x);

        var p1 = new Payload(x + 10);
        var p2 = new Payload(x + 20);
        var weakLive = new WeakReference(p1);
        var e1 = (Payload)bw.Echo<object>(p1);
        var e2 = (Payload)face.Echo<object>(p1);
        var e3 = (Payload)sel.Pick<object>(0, p1, p2);
        var e4 = (Payload)abs.Transform<object>(x, p2);
        GC.Collect();
        int liveOk = (ReferenceEquals(e1, p1) && ReferenceEquals(e2, p1) &&
                      ReferenceEquals(e3, p1) && ReferenceEquals(e4, p2) &&
                      weakLive.IsAlive) ? 1000 : -999;

        var weakDead = AllocateAndDrop(bw, x);
        GC.Collect();
        int deadOk = (weakDead != null && !weakDead.IsAlive) ? 100 : -500;
        return liveOk + deadOk + e1.Next.Value + e4.Next.Value;
    }

    public static int ClassConstraintRefArgs(int x)
    {
        BaseWorker w = new LocalWorker(x);
        IGenericRoute<int> f1 = new LocalDirectFace();
        IGenericRoute<string> f2 = new LocalContraFace();
        var p = new Payload(x);
        return w.CheckedRef<string>("ok", x)
            + w.CheckedRef<object>(p, x)
            + w.CheckedRef<object>(null, x)
            + f1.CheckedRef<object>(p, x)
            + f1.CheckedRef<string>(null, x)
            + f2.CheckedRef<object>(p, x);
    }

    public static int ConcreteClosedBaseCall(int x)
    {
        var cs = new ConcreteSelector();
        Selector<int> sel = cs;
        var p1 = new Payload(x + 3);
        var p2 = new Payload(x + 7);
        var baseDel = cs.BasePickStr();
        int r1 = sel.Pick<int>(x, x + 11, x + 22);
        int r2 = sel.Pick<string>(x, "left", "rightest").Length;
        int r3 = ((Payload)sel.Pick<object>(x, p1, p2)).Next.Value;
        int r4 = baseDel(x, "base", "other").Length;
        return r1 + r2 * 10 + r3 * 100 + r4 * 1000;
    }

    public static int AbstractGenericBaseConcrete(int x)
    {
        AbstractSelector<int> a = new ConcreteAbstractSelector(x);
        var p1 = new Payload(x + 5);
        var p2 = new Payload(x + 9);
        int r1 = a.Transform<int>(x, x + 13);
        int r2 = a.Transform<string>(x, "hello").Length;
        int r3 = ((Payload)a.Transform<object>(x, p1)).Next.Value;
        int r4 = a.Combine<int>(x, x + 2, x + 8);
        int r5 = ((Payload)a.Combine<object>(x, p1, p2)).Next.Value;
        return a.ReadTag() + r1 + r2 * 10 + r3 * 100 + r4 + r5;
    }

    public static int AbstractGenericBaseGenericChild(int x)
    {
        AbstractSelector<int> a = new GenericAbstractChild<int>(x + 1);
        AbstractSelector<string> b = new GenericAbstractChild<string>("tag");
        var p = new Payload(x + 4);
        int r1 = a.Transform<int>(x, x + 15);
        int r2 = a.Combine<string>(x, "no", "yes!").Length;
        int r3 = b.Transform<int>("k", x + 19);
        int r4 = ((Payload)a.Transform<object>(x, p)).Next.Value;
        return a.ReadTag() + b.ReadTag().Length + r1 + r2 * 10 + r3 + r4;
    }

    public static int DelegateEqualityClassAndFace(int x)
    {
        var lw = new LocalWorker(x);
        BaseWorker bw = lw;
        IGenericRoute<int> face = lw;
        var a = new Func<int, int>(bw.Route<int>);
        var b = new Func<int, int>(face.Route<int>);
        var c = lw.BaseRouteInt();
        var objDel = new Func<object, object>(bw.Echo<object>);
        var p = new Payload(x + 6);
        int eq = (a == b ? 10 : 0) + (a != c ? 20 : 0);
        return eq + a(x) + b(x) + c(x) + ((Payload)objDel(p)).Next.Value;
    }

    private static Func<int, int> _sClassInt;
    private static Func<string, int> _sSealedStr;
    private static Func<int, int> _sFaceInt;
    private static Func<string, int> _sSubFaceStr;
    private static Func<object, object> _sEchoObj;
    private static Func<int, object, object> _sAbsObj;

    public static int SaveCallerDelegates(int x)
    {
        BaseWorker w = new LocalWorker(x);
        BaseWorker s = new LocalSealed(x);
        IGenericRoute<int> f1 = new LocalDirectFace();
        IGenericRoute<int> f2 = new LocalSubFace();
        AbstractSelector<int> abs = new ConcreteAbstractSelector(x);

        _sClassInt = new Func<int, int>(w.Route<int>);
        _sSealedStr = new Func<string, int>(s.Route<string>);
        _sFaceInt = new Func<int, int>(f1.Route<int>);
        _sSubFaceStr = new Func<string, int>(f2.Route<string>);
        _sEchoObj = new Func<object, object>(w.Echo<object>);
        _sAbsObj = new Func<int, object, object>(abs.Transform<object>);
        return _sClassInt(x) + _sSealedStr("a") + _sFaceInt(x) + _sSubFaceStr("b");
    }

    public static int RestoreCallerDelegates(int x)
    {
        GC.Collect();
        var p1 = new Payload(x + 12);
        var p2 = new Payload(x + 14);
        var r1 = (Payload)_sEchoObj(p1);
        var r2 = (Payload)_sAbsObj(x, p2);
        int idOk = (ReferenceEquals(r1, p1) && ReferenceEquals(r2, p2)) ? 1000 : -999;
        return idOk + _sClassInt(x) + _sSealedStr("z") + _sFaceInt(x) + _sSubFaceStr("w") + r1.Value + r2.Value;
    }

    public static int TwinAssemblyIsolation(int x)
    {
        BaseWorker a = new LocalWorker(x);
        Other.BaseWorker b = new Other.BaseWorker(x);
        int castCaught = 0;
        object boxed = b;
        try
        {
            castCaught = ((IGenericRoute<int>)boxed).Route<int>(x);
        }
        catch (InvalidCastException)
        {
            castCaught = ((Other.IGenericRoute<int>)boxed).Route<int>(x) + 1;
        }
        return a.Route<int>(x) - b.Route<int>(x) + castCaught;
    }

    public static int NullReceiverRecovery(int x)
    {
        int r1 = 0, r2 = 0;
        IGenericRoute<int> f = null;
        try { r1 = f.Route<int>(x); }
        catch (NullReferenceException) { r1 = new LocalDirectFace().Route<int>(x); }

        AbstractSelector<int> a = null;
        try { r2 = a.Transform<int>(x, x); }
        catch (NullReferenceException) { r2 = new ConcreteAbstractSelector(x).Transform<int>(x, x + 3); }
        return r1 + r2;
    }
}
