using System.Runtime.CompilerServices;

[module: SkipLocalsInit]

namespace Evidence;

public static class Consumer
{
    private static void DispatchRelay(int n, out int first, out int second)
        => Supplier.Dispatch(out second, n, out first);

    public static int Handles(int n)
    {
        DispatchRelay(n, out int first, out int second);
        return first * 7 + second;
    }

    public static int Filtered(int n)
    {
        Supplier.Select(out int result, n + 1, n - 3, n);
        return result;
    }

    public static int Protected(int n)
    {
        Supplier.Protect(out Pair data, n);
        System.GC.Collect();
        return data.First.Number + data.Second.Number;
    }

    public static int Cleanup(int n)
    {
        Supplier.Nested(out int left, n, out int right);
        return left - right;
    }

    public static int MissedCatch(int n)
    {
        Supplier.Missing(out int slot, n);
        return slot;
    }

    public static int FirstFilter(int n)
    {
        Supplier.FilterRead(out int slot, n);
        return slot;
    }

    public static int FirstCleanup(int n)
    {
        Supplier.CleanupRead(out int slot, n);
        return slot;
    }

    public static int Named(int n)
    {
        Supplier.Named(out Cell cell, n);
        System.GC.Collect();
        return cell.Number;
    }

    public static int Grade(int n)
    {
        Supplier.Grade(out Rank rank, n);
        return (byte)rank;
    }

    public static int Adjust(int n)
    {
        Supplier.Adjust(out int answer, n);
        return answer;
    }

    public static int Rebind(int n)
    {
        Supplier.Rebind(out int left, out int right, n);
        return left * 3 - right;
    }

    public static int Omit(int n)
    {
        Supplier.Omit(out int left, out int right, n);
        return left * 3 - right;
    }

    public static int Premature(int n)
    {
        Supplier.Premature(out int left, out int right, n);
        return left * 3 - right;
    }

    public static int NestedFields(int n)
    {
        // Explicit initial state keeps the runtime probe independent of
        // whether the verifier consumes initial partial field coverage.
        Shipment shipment = default;
        Supplier.Assemble(ref shipment, n);
        System.GC.Collect();
        return shipment.Pack.First.Number + shipment.Pack.Second.Number + shipment.Cost;
    }

    public static int Joined(int n)
    {
        Supplier.Joined(out Pair pair, n);
        System.GC.Collect();
        if ((pair.First == pair.Second) != (n < 0)) return -1111;
        return pair.First.Number + pair.Second.Number;
    }

    public static int Reverse(int n)
    {
        Supplier.Reverse(out Pair pair, n);
        System.GC.Collect();
        return pair.First.Number + pair.Second.Number;
    }

    public static int MissingPart(int n)
    {
        Supplier.MissingPart(out Pair pair, n);
        return pair.First.Number;
    }

    public static int SamePart(int n)
    {
        Supplier.SamePart(out Pair pair, n);
        return pair.First.Number;
    }

    public static int PriorRead(int n)
    {
        Supplier.PriorRead(out Pair pair, n);
        return pair.First.Number;
    }

    private static void Relay(int n, out int y, out int z) => Supplier.Partition(out z, n, out y);

    public static int Fields(int n)
    {
        Supplier.Full(out Pair data, n);
        System.GC.Collect();
        return data.First.Number + data.Second.Number;
    }

    public static int Disjoint(int n)
    {
        Supplier.Half(out Pair data, n);
        return data.First.Number;
    }

    public static int Early(int n)
    {
        Supplier.Before(out Pair data, n);
        return data.First.Number;
    }

    public static int Spread(int n)
    {
        Relay(n, out int y, out int z);
        return 7 * y - z;
    }

    public static int Closed(int n)
    {
        Supplier.Copy(out int value, n);
        return value + 9;
    }

    public static int Incomplete(int n)
    {
        Supplier.Assign(out int value, n);
        return value;
    }

    public static int ReadsFirst(int n)
    {
        Supplier.Edit(out int value, n);
        return value;
    }

    public static int Reentrant(int n)
    {
        Supplier.Again(out int value, n);
        return value;
    }

    public static int ReadSecond(int n)
    {
        Supplier.MissingPart(out Pair pair, n);
        return pair.Second.Number;
    }

    private static int FirstNumber(Pair pair) => pair.First.Number;

    public static int ReadWhole(int n)
    {
        Supplier.SamePart(out Pair pair, n);
        return FirstNumber(pair);
    }
}
