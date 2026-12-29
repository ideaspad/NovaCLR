using System;
using System.Runtime.CompilerServices;

internal static class Journal
{
    internal static int Calls;
    internal static int Stamp;
    internal static int Age;
    internal static int Order;
    internal static object Saved;
    internal static int Mode;
    internal static WeakReference Early;
    internal static WeakReference Late;
    internal static int Errors;

    internal static void Watch(object item)
    {
        Early = new WeakReference(item);
        Late = new WeakReference(item, true);
    }

    internal static void Record(object item, int stamp, int tag)
    {
        if (Early.IsAlive || Late.Target != item) ++Errors;
        Calls++;
        Stamp = stamp;
        Age = Age * 10 + GC.GetGeneration(item);
        Order = Order * 10 + tag;
        if (Calls == 1 && Mode != 0)
        {
            Saved = item;
            if (Mode == 1) GC.ReRegisterForFinalize(item);
            if (Mode == 2 || Mode == 6 || Mode == 8 || Mode == 10) GC.SuppressFinalize(item);
            if (Mode == 11)
            {
                GC.ReRegisterForFinalize(item);
                GC.SuppressFinalize(item);
            }
            if (Mode == 8 || Mode == 9) GC.ReRegisterForFinalize(item);
            if (Mode == 9) GC.SuppressFinalize(item);
        }
    }
}

internal class Parent
{
    internal int Mark;
    internal Parent(int x) => Mark = x;
    ~Parent() => Journal.Record(this, Mark, 1);
}

internal sealed class Child : Parent
{
    internal Child(int x) : base(x) { }
    ~Child() => Journal.Record(this, Mark, 2);
}

internal sealed class Loose<T>
{
    public Loose() { }
    ~Loose() => Journal.Record(this, 39, 3);
}

internal sealed class Sample<T>
{
    internal int Mark;
    public Sample(int x) => Mark = x;
    ~Sample() => Journal.Record(this, Mark, 4);
}

internal sealed class Tagged<T>
{
    internal T Value;
    public Tagged(T v) => Value = v;
    ~Tagged() => Journal.Record(this, 41, 5);
}

internal sealed class Boxed<T>
{
    internal int Mark;
    internal static int Invocations;
    public Boxed(int x) => Mark = x;
    ~Boxed()
    {
        ++Invocations;
        Journal.Record(this, Mark, 6);
    }
}

internal sealed class Mixed<T> : Parent
{
    public Mixed(int x) : base(x) { }
}

internal class Origin<T>
{
    internal int Mark;
    public Origin(int x) => Mark = x;
    ~Origin() => Journal.Record(this, Mark, 7);
}

internal sealed class Leaf : Origin<int>
{
    internal Leaf(int x) : base(x) { }
}

internal sealed class Cloner : Parent
{
    internal Cloner(int x) : base(x) { }
    internal Cloner Copy() => (Cloner)MemberwiseClone();
}

internal sealed class Record<T>
{
    private T field;
    internal static T Last;
    internal static int Count;

    public Record(T value) => field = value;

    ~Record()
    {
        T saved = field;
        Last = saved;
        ++Count;
    }
}

internal sealed class Marker
{
    internal int Code;
}

internal sealed class Failing<T>
{
    private int stamp;

    public Failing(int x)
    {
        stamp = x ^ 31;
        Journal.Watch(this);
        throw new InvalidOperationException();
    }

    ~Failing() => Journal.Record(this, stamp, 8);
}

internal sealed class MatrixItem
{
    internal static int Inside;
    internal static int Calls;
    internal static int Phases;
    internal static MatrixItem Saved;

    internal static void Apply(MatrixItem item, int operation)
    {
        // S denotes SuppressFinalize and R denotes ReRegisterForFinalize.
        // No operation, S, R, SS, RR, SR, RS, SRS, RSR.
        if (operation == 1 || operation == 3 || operation == 5 || operation == 7)
            GC.SuppressFinalize(item);
        if (operation == 2 || operation == 4 || operation == 6 || operation == 8)
            GC.ReRegisterForFinalize(item);
        if (operation == 3 || operation == 6 || operation == 8) GC.SuppressFinalize(item);
        if (operation == 4 || operation == 5 || operation == 7) GC.ReRegisterForFinalize(item);
        if (operation == 7) GC.SuppressFinalize(item);
        if (operation == 8) GC.ReRegisterForFinalize(item);
    }

    ~MatrixItem()
    {
        ++Calls;
        Phases = Phases * 10 + GC.GetGeneration(this);
        if (Calls == 1)
        {
            Saved = this;
            Apply(this, Inside);
        }
    }
}

internal sealed class Hidden<T>
{
    internal Hidden() { }
    ~Hidden() => Journal.Record(this, 1, 9);
}

public static class LifetimeCases
{
    private static void Drain(int g)
    {
        GC.Collect(g);
        GC.WaitForPendingFinalizers();
    }

    private static void Begin(int mode)
    {
        Journal.Saved = null;
        Drain(2);
        Journal.Mode = mode;
        Journal.Errors = 0;
        Journal.Calls = Journal.Stamp = Journal.Order = Journal.Age = 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Pulse(object item)
    {
        Journal.Watch(item);
        GC.SuppressFinalize(item);
        GC.ReRegisterForFinalize(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Release(int mode)
    {
        if (mode == 3 || mode == 2) GC.ReRegisterForFinalize(Journal.Saved);
        else if (mode == 4 || mode == 11) GC.SuppressFinalize(Journal.Saved);
        else if (mode == 5 || mode == 7 || mode == 10)
        {
            GC.SuppressFinalize(Journal.Saved);
            if (mode == 7) GC.SuppressFinalize(Journal.Saved);
            GC.ReRegisterForFinalize(Journal.Saved);
        }
        else if (mode == 6)
        {
            GC.ReRegisterForFinalize(Journal.Saved);
            GC.ReRegisterForFinalize(Journal.Saved);
        }
        Journal.Saved = null;
    }

    private static int End(int mode, int generation = 0)
    {
        for (int g = 0; g < generation; ++g)
        {
            Drain(g);
            if (Journal.Calls != 0 || !Journal.Early.IsAlive || !Journal.Late.IsAlive) return -3001;
        }
        Drain(generation);
        if (Journal.Errors != 0 || Journal.Early.IsAlive || !Journal.Late.IsAlive) return -3002;
        int initial = Journal.Calls;
        if (mode != 0)
        {
            if (Journal.Saved == null) return -3003;
            Release(mode);
        }
        Drain(0);
        if (!Journal.Late.IsAlive || Journal.Calls != initial) return -3004;
        Drain(1);
        if (generation > 0 && (!Journal.Late.IsAlive || Journal.Calls != initial)) return -3005;
        Drain(2);
        Drain(2);
        if (Journal.Late.IsAlive || Journal.Errors != 0) return -3006;
        Journal.Early = Journal.Late = null;
        return Journal.Stamp ^ (Journal.Order << 16) ^ (Journal.Age << 4) ^ Journal.Calls;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ChildNew(int x) => Pulse(new Child(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void LooseNew() => Pulse(new Loose<int>());

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SampleNew(int x) => Pulse(new Sample<int>(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void WideNew(int x) => Pulse(new Sample<long>(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void TypedNew(int x) => Pulse(new Tagged<int>(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void BoxedNew(int x) => Pulse(new Boxed<int>(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ThriceNew(int x)
    {
        var item = new Parent(x);
        Journal.Watch(item);
        GC.ReRegisterForFinalize(item);
        GC.ReRegisterForFinalize(item);
        GC.SuppressFinalize(item);
        GC.SuppressFinalize(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CopyNew(int x)
    {
        var item = new Cloner(x);
        GC.SuppressFinalize(item);
        var clone = item.Copy();
        Journal.Watch(clone);
        GC.KeepAlive(clone);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void PlainNew(int x) => Pulse(new Parent(x));

    private static int PlainProbe(int x, int mode)
    {
        Begin(mode);
        PlainNew(x);
        return End(mode);
    }

    public static int During(int x) => PlainProbe(x, 2);
    public static int After(int x) => PlainProbe(x, 5);
    public static int DoubleRegister(int x) => PlainProbe(x, 6);
    public static int DoubleSuppress(int x) => PlainProbe(x, 7);
    public static int BothInside(int x) => PlainProbe(x, 8);
    public static int Reverse(int x) => PlainProbe(x, 9);
    public static int ChildSuppress(int x) { Begin(2); ChildNew(x); return End(2); }
    public static int Derived(int x) { Begin(0); ChildNew(x); return End(0); }
    public static int BaseRearm(int x) { Begin(1); ChildNew(x); return End(1); }
    public static int Repeated(int x) { Begin(0); ThriceNew(x); return End(0); }
    public static int Cloned(int x) { Begin(0); CopyNew(x); return End(0); }
    public static int Empty(int x) { Begin(0); LooseNew(); return x ^ End(0); }
    public static int Simple(int x) { Begin(0); SampleNew(x); return End(0); }
    public static int Long(int x) { Begin(0); WideNew(x); return End(0); }
    public static int GenericField(int x) { Begin(0); TypedNew(x); return x ^ End(0); }
    public static int GenericStatic(int x) { Begin(0); BoxedNew(x); return End(0); }
    public static int Inside(int x) { Begin(1); SampleNew(x); return End(1); }
    public static int Outside(int x) { Begin(3); SampleNew(x); return End(3); }
    public static int SuppressRestart(int x) { Begin(2); SampleNew(x); return End(2); }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Duplicate(int x)
    {
        var item = new Parent(x);
        Journal.Watch(item);
        GC.ReRegisterForFinalize(item);
    }

    public static int SkipThenRearm(int x) { Begin(10); Duplicate(x); return End(10); }
    public static int TwoCancellations(int x) { Begin(11); Duplicate(x); return End(11); }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Older(int x, int age)
    {
        var item = new Sample<int>(x);
        Pulse(item);
        for (int g = 0; g < age; ++g) GC.Collect(g);
        GC.KeepAlive(item);
    }

    public static int Promoted(int x) { Begin(1); Older(x, 1); return End(1, 1); }
    public static int Tenured(int x) { Begin(2); Older(x, 2); return End(2, 2); }
    public static int TenuredAgain(int x) { Begin(6); Older(x, 2); return End(6, 2); }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SuppressOnly(int x)
    {
        var item = new Sample<int>(x);
        Journal.Watch(item);
        GC.SuppressFinalize(item);
        GC.SuppressFinalize(item);
    }

    public static int Suppressed(int x)
    {
        Begin(0);
        SuppressOnly(x);
        Drain(0);
        if (Journal.Early.IsAlive || Journal.Late.IsAlive || Journal.Calls != 0) return -3010;
        Drain(2);
        return x ^ (Journal.Calls == 0 ? 47 : -3011);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Partial(int x)
    {
        try { _ = new Failing<int>(x); }
        catch (InvalidOperationException) { }
    }

    public static int Throwing(int x) { Begin(0); Partial(x); return End(0); }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Store(int x)
    {
        _ = new Record<int>(x);
        _ = new Record<long>(0x100000000L + x);
        _ = new Record<ulong>(0x8000000000000000UL | (uint)x);
        _ = new Record<string>("kept");
        _ = new Record<Marker>(new Marker { Code = ~x });
        _ = new Record<int[]>(new[] { x + 2 });
    }

    public static int Values(int x)
    {
        Drain(2);
        Record<int>.Count = Record<long>.Count = Record<ulong>.Count = 0;
        Record<string>.Count = Record<Marker>.Count = Record<int[]>.Count = 0;
        Store(x);
        Drain(0);
        Drain(1);
        Drain(2);
        int flags = Record<int>.Last == x && Record<int>.Count == 1 ? 1 : 0;
        if (Record<long>.Last == 0x100000000L + x && Record<long>.Count == 1) flags |= 2;
        if (Record<ulong>.Last == (0x8000000000000000UL | (uint)x) && Record<ulong>.Count == 1) flags |= 4;
        if (Record<string>.Last == "kept" && Record<string>.Count == 1) flags |= 8;
        if (Record<Marker>.Last.Code == ~x && Record<Marker>.Count == 1) flags |= 16;
        if (Record<int[]>.Last[0] == x + 2 && Record<int[]>.Count == 1) flags |= 32;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeMatrix(int count)
    {
        var item = new MatrixItem();
        for (int i = 1; i < count; ++i) GC.ReRegisterForFinalize(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropMatrix(int operation)
    {
        MatrixItem.Apply(MatrixItem.Saved, operation);
        MatrixItem.Saved = null;
    }

    private static int Matrix(int count, int x)
    {
        int after = x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : x == int.MinValue ? 5 : 6;
        int mask = 0;
        for (int inner = 0; inner <= 8; ++inner)
        {
            MatrixItem.Inside = inner;
            MatrixItem.Calls = MatrixItem.Phases = 0;
            MakeMatrix(count);
            Drain(0);
            int first = MatrixItem.Calls;
            int phases = 0;
            for (int i = 0; i < first; ++i) phases = phases * 10 + 1;
            if (phases != MatrixItem.Phases) return -3033;
            DropMatrix(after);
            Drain(0);
            if (first < 1 || first > count || MatrixItem.Calls != first) return -3030;
            Drain(1);
            int calls = MatrixItem.Calls;
            for (int i = first; i < calls; ++i) phases = phases * 10 + 2;
            if (calls > 7 || phases != MatrixItem.Phases) return -3031;
            Drain(2);
            if (calls != MatrixItem.Calls) return -3032;
            mask |= calls << (inner * 3);
        }
        return mask;
    }

    public static int OneRegistration(int x) => Matrix(1, x);
    public static int TwoRegistrations(int x) => Matrix(2, x);
    public static int ThreeRegistrations(int x) => Matrix(3, x);

    private static object held;

    public static int Publish(int x)
    {
        if (x == int.MaxValue)
        {
            Begin(1);
            held = new Sample<long>(x);
            Pulse(held);
            Drain(0);
            if (Journal.Calls != 0 || GC.GetGeneration(held) != 1) return -3020;
        }
        return x ^ 53;
    }

    public static int Resume(int x)
    {
        if (x == 0)
        {
            if (held == null || !Journal.Early.IsAlive) return -3021;
            held = null;
            int result = End(1, 1);
            if (result != (int.MaxValue ^ (44 << 16) ^ (22 << 4) ^ 2)) return -3022;
        }
        if (Journal.Order != 44 || Journal.Calls != 2 || Journal.Age != 22) return -3023;
        return x ^ 59;
    }
}

public static class RejectedRegistration
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeHidden() => Journal.Watch(new Hidden<int>());

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeMixed(int x) => Journal.Watch(new Mixed<long>(x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void MakeLeaf(int x) => Journal.Watch(new Leaf(x));

    public static int HiddenCtor(int x)
    {
        GC.Collect(0);
        MakeHidden();
        return x;
    }

    public static int GenericDerived(int x)
    {
        GC.Collect(0);
        MakeMixed(x);
        return x;
    }

    public static int ClosedParent(int x)
    {
        GC.Collect(0);
        MakeLeaf(x);
        return x;
    }
}
