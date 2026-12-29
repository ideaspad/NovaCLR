using System;
using System.Runtime.CompilerServices;

namespace Shared;

public sealed class Node
{
    public int Value;
    public readonly Node[] Items;
    public Node(int n)
    {
        Value = n;
        Items = new Node[1];
        Items[0] = this;
    }
}

public static class Ledger
{
    public static int Attempts, Trace, Marker, Saved, Nested;
    public static Node Head;
}

public static class Shelf<T>
{
    public static readonly int Seen;
    public static readonly Node Alias;
    static Shelf()
    {
        Ledger.Trace = Ledger.Trace * 10 + 2;
        Alias = Ledger.Head;
        Seen = Alias.Value + Ledger.Trace;
        ++Ledger.Nested;
        Alias.Value += Ledger.Nested;
    }
}

public static class Bootstrap
{
    // The subject of the test is the compiler-generated module constructor.
    [ModuleInitializer]
    public static void Start()
    {
        ++Ledger.Attempts;
        Ledger.Trace = 1;
        Ledger.Head = new Node(7);
        Ledger.Saved = Shelf<int>.Seen;
#if FAULT
        // A second attempt would succeed and must never happen.
        Ledger.Marker = 84 / (Ledger.Attempts - 1);
#elif DENIED
        GC.Collect();
#endif
    }

    [ModuleInitializer]
    public static void Complete()
    {
        Ledger.Trace = Ledger.Trace * 10 + 3;
        Ledger.Marker = Ledger.Saved + Ledger.Head.Value;
    }
}

public static class Home
{
    public static int Inspect(int n)
    {
        GC.Collect();
        return ReferenceEquals(Ledger.Head, Shelf<int>.Alias)
            ? Ledger.Head.Items[0].Value + Ledger.Attempts * 100 + Ledger.Nested * 1000 : -10;
    }
    public static int Add(int n) => Ledger.Head.Value += n;
    public static int Snapshot(int n) => Ledger.Trace + Ledger.Marker * 10000;
}
