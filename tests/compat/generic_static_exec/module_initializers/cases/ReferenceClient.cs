using Shared;
using System;

public static class Guest
{
    public static int Plain(int n) => n + 1;
    public static int Read(int n) => Ledger.Trace + 10000 * Ledger.Attempts;
    public static int Next(int n) => Shelf<double>.Seen;
    public static int Early(int n) => Shelf<int>.Seen;
    public static int Set(int n) => Ledger.Marker = n;
    public static int Increment(int n)
    {
        ref int current = ref Ledger.Marker;
        return current += n;
    }

    public static int View(int n)
    {
        Node head = Ledger.Head;
        GC.Collect();
        head.Items[0].Value += n;
        return ReferenceEquals(head, Shelf<int>.Alias) && ReferenceEquals(head, head.Items[0])
            ? head.Value : -20;
    }

    public static int Direct(int n) => new Node(n).Value;
    public static int Passive(int n) => new Node[n].Length;
}
