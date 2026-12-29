using Shared;
using System;
using System.Runtime.CompilerServices;

public static class Guest
{
    private static Node saved;
    private static int starts;

    // This test library deliberately exercises module initialization.
#pragma warning disable CA2255
    [ModuleInitializer]
    public static void Begin()
    {
        ++starts;
        saved = Branch<int>.Root;
        if (Counts.FailModule != 0)
            saved = Risk<int>.Root;
        saved.Value += Branch<int>.First;
    }
#pragma warning restore CA2255

    public static int Read(int n)
    {
        GC.Collect();
        Node root = Branch<int>.Copy;
        return ReferenceEquals(saved, root) && ReferenceEquals(Peer<int>.Seen, root)
            && ReferenceEquals(root.Link.Edges[1], root) && ReferenceEquals(root.Edges[1], root.Link)
            ? starts * 10000 + root.Value * 100 + root.Link.Value : -11;
    }

    public static int Other(int n)
    {
        Node second = Branch<double>.Root;
        GC.Collect();
        return ReferenceEquals(second, saved) ? -12 : Branch<double>.First * 100 + second.Value;
    }

    public static int Edit(int n)
    {
        saved.Link.Value += n;
        return saved.Edges[1].Value;
    }

    public static int Cross(int n)
    {
        saved.Link.Value += n;
        int before = Deferred<int>.Initial;
        return before * 100 + saved.Edges[1].Value;
    }

    public static int CheckAlias(int n) =>
        ReferenceEquals(saved, Deferred<int>.Shared) ? saved.Link.Value : -20;

    public static int Reject(int n)
    {
        Counts.Divisor = n;
        return Indirect<int>.Root.Value;
    }

    public static int Nested(int n)
    {
        saved.Link.Value += n;
        try { return Wrap<int>.Alias.Value; }
        catch (TypeInitializationException e)
        {
            return e.InnerException is TypeInitializationException inner
                && inner.InnerException is DivideByZeroException ? -Counts.Wrappers : -13;
        }
    }

    public static int Repeat(int n)
    {
        try { return Risk<int>.Root.Value; }
        catch (TypeInitializationException first)
        {
            try { return Risk<int>.Root.Value; }
            catch (TypeInitializationException second)
            {
                return ReferenceEquals(first, second) ? -Counts.Attempts : -14;
            }
        }
    }

    public static int Observe(int n)
    {
        GC.Collect();
        Node root = Witness<int>.Last;
        root.Edges[1].Value += n;
        return root.Value + 100 * root.Edges[1].Value;
    }

    public static int Configure(int n) => Counts.Divisor = n;
    public static int Safe(int n) => Wrap<double>.Alias.Edges[0].Value;
    public static int Uncaught(int n) => Risk<int>.Root.Value;
}
