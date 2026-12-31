// .NET 10 reference only. Each mode starts a fresh process, holding the
// current receiver to the end of the callback even in optimized builds.
using System;
using System.Runtime.CompilerServices;
using System.Threading;

static class WaitCases
{
    private static int parent, child, selfReturned, nestedChild, totalChildWhenParentReturned;
    private static readonly int MainThread = Environment.CurrentManagedThreadId;
    private static int worker, childThread;

    private static readonly int Mode = int.Parse(Environment.GetCommandLineArgs()[1]);

    // Capture the caller before a finalizer can touch these statics.
    static WaitCases() { }

    sealed class Parent
    {
        ~Parent()
        {
            if (Interlocked.Increment(ref parent) != 1) return;
            worker = Environment.CurrentManagedThreadId;
            GC.ReRegisterForFinalize(this);
            if (Mode >= 1) NewChild();
            GC.Collect();
            GC.WaitForPendingFinalizers();
            selfReturned++;
            totalChildWhenParentReturned = child;
            GC.KeepAlive(this);
        }
    }

    sealed class Child
    {
        ~Child()
        {
            childThread = Environment.CurrentManagedThreadId;
            child++;
            if (Mode >= 2)
            {
                NewGrandchild();
                GC.Collect();
            }
            GC.KeepAlive(this);
        }
    }

    sealed class Grandchild
    {
        ~Grandchild() => nestedChild++;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static void NewParent() => _ = new Parent();
    [MethodImpl(MethodImplOptions.NoInlining)]
    static void NewChild() => _ = new Child();
    [MethodImpl(MethodImplOptions.NoInlining)]
    static void NewGrandchild() => _ = new Grandchild();

    static int Main()
    {
        if (Mode is < 0 or > 2) return 2;
        NewParent();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        var first = (parent, child, nestedChild);
        Console.WriteLine($"mode={Mode} first={first.parent} child={first.child} grandchild={first.nestedChild} " +
                          $"self-return={selfReturned} child-at-self-return={totalChildWhenParentReturned} " +
                          $"separate={worker != MainThread} same={childThread == worker}");
        GC.WaitForPendingFinalizers();
        var empty = (parent, child, nestedChild);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        var next = (parent, child, nestedChild);
        Console.WriteLine($"mode={Mode} empty={empty.parent} next-gc={next.parent} " +
                          $"child={next.child} grandchild={next.nestedChild}");

        // The child can promote the parent again only after the parent's
        // previous callback has returned and released its executing root.
        var expected = Mode switch
        {
            0 => (1, 0, 0),
            1 => (1, 1, 0),
            _ => (2, 1, 1)
        };
        bool ok = first == expected && empty == first && next == (2, first.child, first.nestedChild)
                  && selfReturned == 1 && totalChildWhenParentReturned == 0
                  && worker != MainThread && (Mode == 0 || childThread == worker);
        return ok ? 0 : 1;
    }
}
