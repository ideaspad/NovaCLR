// .NET 10 reference only. No NovaCLR code is loaded. Keep each target
// in a non-inlined frame that has returned before requesting collection.
#nullable enable

using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Threading;

internal static class WeakReferenceCases
{
    private sealed class Parent
    {
        public readonly object Child = new();

        ~Parent()
        {
            if (Interlocked.Increment(ref calls) == 1)
                saved = this;
        }
    }

    private sealed class Repeat
    {
        private readonly int mode;

        internal Repeat(int mode) => this.mode = mode;

        ~Repeat()
        {
            if (Interlocked.Increment(ref repeatCalls) != 1)
                return;
            if (mode == 6)
            {
                GC.ReRegisterForFinalize(this);
                GC.ReRegisterForFinalize(this);
            }
            if (mode is 6 or 7 or 8 or 9)
                GC.SuppressFinalize(this);
            if (mode is 7 or 9)
                GC.ReRegisterForFinalize(this);
        }
    }

    private static int calls;
    private static int repeatCalls;
    private static Parent? saved;
    private static WeakReference<Parent> early = null!;
    private static WeakReference<Parent> late = null!;
    private static WeakReference<object> leaf = null!;
    private static DependentHandle first;
    private static DependentHandle second;
    private static DependentHandle cycle;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Create()
    {
        var parent = new Parent();
        var middle = new object();
        var tail = new object();
        early = new WeakReference<Parent>(parent);
        late = new WeakReference<Parent>(parent, true);
        leaf = new WeakReference<object>(tail, true);
        second = new DependentHandle(middle, tail);
        first = new DependentHandle(parent.Child, middle);
        var key = new object();
        cycle = new DependentHandle(key, new object[] { key });
        GC.KeepAlive(parent);
        GC.KeepAlive(key);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Record()
    {
        var (key, value) = first.TargetAndDependent;
        var (middle, tail) = second.TargetAndDependent;
        var (cycleKey, cycleValue) = cycle.TargetAndDependent;
        bool shortAlive = early.TryGetTarget(out _);
        bool longAlive = late.TryGetTarget(out var parent);
        bool tailAlive = leaf.TryGetTarget(out var liveLeaf);
        bool connected = key is not null && ReferenceEquals(key, parent?.Child) &&
            middle is not null && ReferenceEquals(middle, value) &&
            liveLeaf is not null && ReferenceEquals(liveLeaf, tail);
        bool cleared = key is null && value is null && middle is null && tail is null;
        Console.WriteLine($"calls={calls} early={shortAlive} late={longAlive} leaf={tailAlive} connected={connected} cleared={cleared} cycle={cycleKey is not null || cycleValue is not null}");
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Requeue()
    {
        if (saved is null)
            throw new InvalidOperationException("missing resurrection");
        GC.ReRegisterForFinalize(saved);
        saved = null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Duplicate(int mode)
    {
        var duplicate = new Repeat(mode);
        if (mode is 0 or 1 or 2 or 3 or 8 or 9)
        {
            GC.ReRegisterForFinalize(duplicate);
            GC.ReRegisterForFinalize(duplicate);
        }
        if (mode is 1 or 2 or 3 or 4 or 5)
            GC.SuppressFinalize(duplicate);
        if (mode is 2 or 3)
            GC.SuppressFinalize(duplicate);
        if (mode is 3 or 5)
            GC.ReRegisterForFinalize(duplicate);
        GC.KeepAlive(duplicate);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void EmptyKey()
    {
        var handle = new DependentHandle(null, new object());
        var (target, dependent) = handle.TargetAndDependent;
        Console.WriteLine($"nullKey={target is null} nullValue={dependent is null} nullGetter={handle.Dependent is null}");
        handle.Dependent = new object();
        Console.WriteLine($"nullRetarget={handle.Dependent is null}");
        handle.Dispose();
        var key = new object();
        handle = new DependentHandle(key, new object());
        var next = new object();
        handle.Dependent = next;
        var (beforeKey, before) = handle.TargetAndDependent;
        handle.Target = null;
        var (afterKey, after) = handle.TargetAndDependent;
        Console.WriteLine($"retarget={ReferenceEquals(before, next) && ReferenceEquals(beforeKey, key)} detach={afterKey is null && after is null}");
        handle.Dispose();
        GC.KeepAlive(key);
    }

    private static void Collect()
    {
        GC.Collect(GC.MaxGeneration, GCCollectionMode.Forced, true, true);
        GC.WaitForPendingFinalizers();
    }

    public static void Main()
    {
        Create();
        Collect();
        Record();
        Requeue();
        Collect();
        Record();
        Collect();
        Record();
        first.Dispose();
        second.Dispose();
        cycle.Dispose();
        for (int mode = 0; mode < 10; ++mode)
        {
            repeatCalls = 0;
            Duplicate(mode);
            Collect();
            int firstRound = repeatCalls;
            Collect();
            int secondRound = repeatCalls;
            Collect();
            Console.WriteLine($"mode={mode} rounds={firstRound},{secondRound},{repeatCalls}");
        }
        EmptyKey();
    }
}
