#nullable disable
using System;
using System.Runtime.CompilerServices;

internal sealed class FinalizerProbe
{
    internal static int Runs;
    internal static int Last;
    internal static FinalizerProbe Saved;
    internal int Value;
    internal FinalizerProbe Edge;

    internal FinalizerProbe(int value)
    {
        Value = value;
    }

    ~FinalizerProbe()
    {
        Runs++;
        Last = Value;
    }
}

internal class ResurrectingProbe
{
    internal static int Runs;
    internal static int RegisterInFinalizer;
    internal static ResurrectingProbe Saved;
    internal int Stamp;

    internal ResurrectingProbe(int x) => Stamp = x;

    ~ResurrectingProbe()
    {
        ++Runs;
        Stamp ^= 19;
        if (Runs == 1)
        {
            Saved = this;
            if (RegisterInFinalizer != 0) GC.ReRegisterForFinalize(this);
        }
    }
}

// No finalizer declaration here. The nearest inherited override must run.
internal sealed class DerivedProbe : ResurrectingProbe
{
    internal DerivedProbe(int x) : base(x) { }
}

public static class FinalizerCases
{
    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    private static void Reset()
    {
        FinalizerProbe.Saved = null;
        Drain();
        FinalizerProbe.Runs = 0;
        FinalizerProbe.Last = 0;
    }

    // Separate activation records make the end of each root lifetime
    // independent of the reference JIT's treatment of dead locals.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Allocate(int x, int mode)
    {
        var obj = new FinalizerProbe(x);
        if (mode != 0) GC.SuppressFinalize(obj);
        if (mode == 2) GC.ReRegisterForFinalize(obj);
    }

    public static int Once(int x)
    {
        Reset();
        Allocate(x, 0);
        Drain();
        Drain();
        return FinalizerProbe.Runs == 1 ? FinalizerProbe.Last ^ 17 : 91;
    }

    public static int Suppressed(int x)
    {
        Reset();
        Allocate(x, 1);
        Drain();
        return FinalizerProbe.Runs;
    }

    public static int RegisteredAgain(int x)
    {
        Reset();
        Allocate(x, 2);
        Drain();
        return FinalizerProbe.Runs == 1 ? FinalizerProbe.Last ^ 37 : 93;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Hold(int x)
    {
        var obj = new FinalizerProbe(x);
        Drain();
        GC.KeepAlive(obj);
        return FinalizerProbe.Runs;
    }

    public static int ActiveCaller(int x)
    {
        Reset();
        int early = Hold(x);
        Drain();
        return early * 101 + FinalizerProbe.Runs;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Link(int x)
    {
        var root = new FinalizerProbe(~x);
        GC.SuppressFinalize(root);
        var child = new FinalizerProbe(x);
        root.Edge = child;
        child.Edge = root;
        FinalizerProbe.Saved = root;
    }

    public static int StaticCycle(int x)
    {
        Reset();
        Link(x);
        Drain();
        int early = FinalizerProbe.Runs;
        FinalizerProbe.Saved = null;
        Drain();
        return early == 0 && FinalizerProbe.Runs == 1 ? FinalizerProbe.Last ^ 73 : 95;
    }

    public static int NullTarget(int x)
    {
        try
        {
            if (x < 0) GC.ReRegisterForFinalize(null);
            else GC.SuppressFinalize(null);
            return 0;
        }
        catch (ArgumentNullException)
        {
            return x ^ 109;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void AllocateDerived(int x) => _ = new DerivedProbe(x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReleaseSaved(int mode)
    {
        var restored = ResurrectingProbe.Saved;
        if (mode == 2) GC.ReRegisterForFinalize(restored);
        if (mode == 3) GC.SuppressFinalize(restored);
        ResurrectingProbe.Saved = null;
        return restored.Stamp;
    }

    private static int Resurrect(int x, int mode)
    {
        ResurrectingProbe.Runs = 0;
        ResurrectingProbe.RegisterInFinalizer = mode & 1;
        AllocateDerived(x);
        Drain();
        Drain();
        if (ResurrectingProbe.Runs != 1 || ResurrectingProbe.Saved == null) return 101;
        int stamp = ReleaseSaved(mode);
        Drain();
        Drain();
        int expected = mode == 1 || mode == 2 ? 2 : 1;
        return ResurrectingProbe.Runs == expected ? stamp : 103;
    }

    public static int InheritedOnce(int x) => Resurrect(x, 0);
    public static int RegisterDuringFinalize(int x) => Resurrect(x, 1);
    public static int RegisterAfterFinalize(int x) => Resurrect(x, 2);
    public static int SuppressAfterResurrection(int x) => Resurrect(x, 3);

    public static int OrdinaryTarget(int x)
    {
        Reset();
        object ordinary = new object();
        GC.SuppressFinalize(ordinary);
        GC.ReRegisterForFinalize(ordinary);
        GC.KeepAlive(null);
        Drain();
        return FinalizerProbe.Runs ^ x;
    }
}
