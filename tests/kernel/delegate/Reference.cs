using System;
using System.Globalization;
using System.IO;
using System.Runtime.CompilerServices;
using Kernel.Delegates;

// Ordinary C# tests. Publish each observed value only after its assertion.
static class Reference
{
    private static void Equal(string name, int expected, int actual)
    {
        if (expected != actual)
            throw new InvalidOperationException($"{name}: expected {expected}, observed {actual}");
    }

    // The creating frame exits before collection. Only the returned callback
    // strongly reaches the captured counter.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (Unary Call, WeakReference<Counter> Weak) CreateClosure()
    {
        var counter = new Counter(41);
        return (amount => counter.Step(amount), new WeakReference<Counter>(counter));
    }

    private static void CheckCapturedReference()
    {
        var (call, weak) = CreateClosure();
        GC.Collect();
        if (!weak.TryGetTarget(out var captured))
            throw new InvalidOperationException("The callback lost its captured counter");
        Equal("captured call", 43, call(2));
        Equal("same captured instance", 46, captured.Step(3));
        GC.KeepAlive(call);
    }

    private static void CheckSeparateEntries()
    {
        using var transcript = new StreamWriter("cross.tsv");
        void Row(string name, int input, int expected, int actual)
        {
            Equal($"Cross.{name}({input})", expected, actual);
            transcript.WriteLine($"{name}\t{input}\t{actual}");
        }
        Row("Invoke", 2, 1002, Cross.Invoke(2));
        Row("Save", 10, 10, Cross.Save(10));
        Row("Invoke", 3, 13, Cross.Invoke(3));
        Row("Invoke", 4, 17, Cross.Invoke(4));
        Row("Release", 0, 0, Cross.Release(0));
        Row("Invoke", 3, 1003, Cross.Invoke(3));
        Row("Save", -10, -10, Cross.Save(-10));
        Row("Invoke", 3, -13, Cross.Invoke(3));
        Row("Invoke", -4, -9, Cross.Invoke(-4));
        Row("Release", 0, 0, Cross.Release(0));
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        if (Environment.Version != new Version(10, 0, 14))
            throw new InvalidOperationException("Expected Microsoft.NETCore.App 10.0.14");

        using var transcript = new StreamWriter("expected.tsv");
        int rows = 0;
        void Check(string name, int input, int expected, int actual)
        {
            Equal($"{name}({input})", expected, actual);
            transcript.WriteLine($"{name}\t{input}\t{actual}");
            ++rows;
        }

        foreach (int x in new[] { 7, -2, 0 })
        {
            Check(nameof(Entry.Direct), x, 2 * x, Entry.Direct(x));
            Check(nameof(Entry.StaticGroup), x, 2 * x, Entry.StaticGroup(x));
            Check(nameof(Entry.Instance), x, 10 * x + 107, Entry.Instance(x));
            Check(nameof(Entry.Virtual), x, x < 0 ? x - 13 : x + 23, Entry.Virtual(x));
            Check(nameof(Entry.Interface), x, x < 0 ? x - 13 : 3 * x, Entry.Interface(x));
            Check(nameof(Entry.Closure), x, 111 * x + 664, Entry.Closure(x));
            // The callback starts at 7 and evolves through inputs 7, -2, 0.
            Check(nameof(Entry.Saved), x, x == 7 ? 14 : 12, Entry.Saved(x));
            Check(nameof(Entry.Bubble), x, x < 0 ? x + 31 : x, Entry.Bubble(x));
            Check(nameof(Entry.NullReceiver), x, x == 0 ? -13 : x + 41, Entry.NullReceiver(x));
            Check(nameof(Entry.NullInvoke), x, x == 0 ? 2 : x + 52, Entry.NullInvoke(x));
            Check(nameof(Entry.Pressure), x, 96 * (x + 3) + 4560, Entry.Pressure(x));
            Check(nameof(Entry.Lookalike), x, 2 * x + 71, Entry.Lookalike(x));
        }
        Check(nameof(Entry.Release), 0, 0, Entry.Release(0));
        Check(nameof(Entry.Saved), 4, 8, Entry.Saved(4));
        Check(nameof(Entry.Release), 0, 0, Entry.Release(0));
        Equal("single-cast transcript length", 39, rows);
        CheckSeparateEntries();
        Console.WriteLine("Separate Save / Invoke / Release passed 10 calls");

        // Separate .NET controls, outside the single-cast transcript.
        Equal("last multicast return", 37, Entry.Multi(7));
        CheckCapturedReference();
        Console.WriteLine($".NET {Environment.Version} passed {rows} single-cast calls");
        Console.WriteLine("Multicast result 37, captured object survived GC and shared updates 43 then 46");
    }
}
