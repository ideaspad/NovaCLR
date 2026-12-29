using System;
using System.Runtime.CompilerServices;
using Chain;

public static class Guest
{
    public static int Log(int x) => unchecked(Ledger.Sequence ^ x);
    public static int Outer(int x) => unchecked(Ledger.Enclosing ^ x);
    public static int LazyCount(int x) => unchecked(Ledger.LazyRuns ^ x);
    public static int LazyPing(int x) => Box.Lazy.Ping(x);
    public static int LazyRead(int x) => unchecked(Box.Lazy.Tag + x);
    public static int LazyFailPing(int x) => Frame.Group.LazyFail.Ping(x);
    public static int Cold(int x) => unchecked(Box.Cold.Value + x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Shared(int x) => unchecked(Box.End.Shared + x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Level(int x) => unchecked(Box.End.Level + x);

    public static int Total(int x) => unchecked(Box.End.Total + x);
    public static int Middle(int x) => unchecked(Box.End.Score + x);
    public static int Root(int x) => unchecked(Box.End.Number + x);
    public static int Alternate(int x) => unchecked(Twin.Group.Base.Number + x);
    public static int Local(int x) => unchecked(Box.End.Fork + x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Mix(int x) => unchecked(Box.End.Shared + Box.End.Level + Box.End.Total + x);

    public static int Identity(int x) =>
        object.ReferenceEquals(Box.End.Text, Frame.Group.Base.Label) ? unchecked(Box.End.Text.Length + x) : 0;

    private static int Read(in int value) => value;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Address(int x) => unchecked(Read(in Box.End.Shared) + Read(in Box.End.Level) + x);

    public static int Caught(int x)
    {
        try { return Shared(x); }
        catch (MissingFieldException) { return unchecked(x - 71); }
    }

    public static int SetDivisor(int x)
    {
        Ledger.Divisor = x;
        return x;
    }

    public static int FaultCounts(int x) =>
        unchecked((Ledger.RootFaults * 1000 + Ledger.MiddleFaults * 100 +
                   Ledger.LeafFaults * 10 + Ledger.LazyFaults) ^ x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FailEnd(int x) => unchecked(Box.FailingEnd.Top + x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FailEndSibling(int x) => unchecked(Box.FailingEnd.Sibling + x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadStep() => Bridge.FailingStep.Mid;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBaseFirst() => Frame.Group.Failing.First;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBaseSecond() => Frame.Group.Failing.Second;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FailLazy(int x) => unchecked(Frame.Group.LazyFail.Alpha + x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int FailLazySibling(int x) => unchecked(Frame.Group.LazyFail.Beta + x);

    private static TypeInitializationException CatchEnd1()
    {
        try { _ = FailEnd(0); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException CatchEnd2()
    {
        try { _ = FailEndSibling(0); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException CatchStep()
    {
        try { _ = ReadStep(); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException CatchRoot1()
    {
        try { _ = ReadBaseFirst(); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException CatchRoot2()
    {
        try { _ = ReadBaseSecond(); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException CatchLazy1()
    {
        try { _ = FailLazy(0); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    private static TypeInitializationException CatchLazy2()
    {
        try { _ = FailLazySibling(0); }
        catch (TypeInitializationException e) { return e; }
        return null;
    }

    public static int CachedChain(int x)
    {
        TypeInitializationException end1 = CatchEnd1();
        TypeInitializationException end2 = CatchEnd2();
        TypeInitializationException step = CatchStep();
        TypeInitializationException root1 = CatchRoot1();
        TypeInitializationException root2 = CatchRoot2();
        TypeInitializationException lazy1 = CatchLazy1();
        TypeInitializationException lazy2 = CatchLazy2();
        int mask = 0;
        if (end1 != null && end1.TypeName == "FailingEnd" && object.ReferenceEquals(end1, end2)) mask |= 1;
        if (step != null && step.TypeName == "FailingStep" &&
            object.ReferenceEquals(end1 != null ? end1.InnerException : null, step)) mask |= 2;
        if (root1 != null && root1.TypeName == "Failing" &&
            object.ReferenceEquals(step != null ? step.InnerException : null, root1) &&
            object.ReferenceEquals(root1, root2)) mask |= 4;
        if (root1 != null && root1.InnerException is DivideByZeroException &&
            end1 != null && end1.InnerException != null && end1.InnerException.InnerException != null &&
            object.ReferenceEquals(end1.InnerException.InnerException.InnerException,
                                   root1.InnerException)) mask |= 8;
        if (lazy1 != null && lazy1.TypeName == "LazyFail" &&
            object.ReferenceEquals(lazy1, lazy2)) mask |= 16;
        if (lazy1 != null && lazy1.InnerException is DivideByZeroException) mask |= 32;
        if (!object.ReferenceEquals(root1, lazy1)) mask |= 64;
        return unchecked(mask ^ x);
    }
}
