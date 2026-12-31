namespace Evidence;

public sealed class Cell
{
    public int Number;
}

public struct Pair
{
    public Cell First;
    public Cell Second;
}

public struct Shipment
{
    public Pair Pack;
    public int Cost;
}

public enum Rank : byte { Start }

public static class Supplier
{
    public static void Named(out Cell cell, int n)
    {
        cell = new Cell { Number = n + 1 };
    }

    public static void Grade(out Rank rank, int n)
    {
        rank = unchecked((Rank)n);
    }

    public static void Adjust(out int answer, int n)
    {
        n++;
        answer = n * 3;
    }

#if REFERENCE
    public static void Rebind(out int first, out int second, int n)
    {
        first = n + 2;
        second = n + 4;
    }

    public static void Omit(out int first, out int second, int n) => Rebind(out first, out second, n);
    public static void Premature(out int first, out int second, int n) => Rebind(out first, out second, n);
#else
    public static void Rebind(ref int first, ref int second, int n)
    {
        first = n + 2;
        first = ref second;
        first = n + 4;
    }

    public static void Omit(ref int first, ref int second, int n)
    {
        first = ref second;
        first = n + 4;
    }

    public static void Premature(ref int first, ref int second, int n)
    {
        first = n + 2;
        first = ref second;
        first += n + 4;
    }
#endif

    public static void Assemble(ref Shipment shipment, int n)
    {
#if REFERENCE
        shipment.Pack.First = new Cell { Number = n };
        System.GC.Collect();
        shipment.Pack.Second = new Cell { Number = shipment.Pack.First.Number + 4 };
#else
        AssemblePair(ref shipment.Pack, n);
#endif
        shipment.Cost = n + 1;
    }

#if !REFERENCE
    private static void AssemblePair(ref Pair data, int n)
    {
        data.First = new Cell { Number = n };
        System.GC.Collect();
        data.Second = new Cell { Number = data.First.Number + 4 };
    }
#endif

    public static void Dispatch(out int second, int n, out int first)
    {
        try
        {
            if (n < 0) throw null;
            if (n == 0)
            {
                first = 10;
                return;
            }
            first = n + 1;
        }
        catch (System.NullReferenceException) { first = n - 2; }
        finally { second = n + 3; }
    }

    public static void Select<T>(out T answer, T positive, T negative, int n)
    {
        try
        {
            if (n <= 0) throw null;
            answer = positive;
        }
        catch (System.Exception) when (n < 0) { answer = negative; }
        catch (System.NullReferenceException) { answer = positive; }
    }

    public static void Protect(out Pair data, int n)
    {
        try
        {
            if (n < 0) throw null;
            data.First = new Cell { Number = n };
            System.GC.Collect();
        }
        catch (System.NullReferenceException)
        {
            data.First = new Cell { Number = n - 7 };
            System.GC.Collect();
        }
        finally { data.Second = new Cell { Number = n + 5 }; }
    }

    public static void Nested(out int left, int n, out int right)
    {
        try
        {
            try
            {
                if (n != 0) System.GC.Collect();
            }
            finally { left = n + 2; }
        }
        finally { right = n * 3; }
    }

#if REFERENCE
    public static void Missing(out int slot, int n) => slot = n;
    public static void FilterRead(out int slot, int n) => slot = n;
    public static void CleanupRead(out int slot, int n) => slot = n;
#else
    public static void Missing(ref int slot, int n)
    {
        try
        {
            if (n < 0) throw null;
            slot = n;
        }
        catch (System.NullReferenceException) { }
    }

    public static void FilterRead(ref int slot, int n)
    {
        try
        {
            if (n <= 0) throw null;
            slot = n;
        }
        catch (System.Exception) when (slot > 0) { slot = n; }
    }

    public static void CleanupRead(ref int slot, int n)
    {
        try
        {
            if (n < 0) throw null;
            slot = n;
        }
        finally { slot += n; }
    }
#endif

#if REFERENCE
    public static void Joined(out Pair data, int n)
    {
        data.First = new Cell { Number = n };
        System.GC.Collect();
        data.Second = n < 0 ? data.First : new Cell { Number = data.First.Number + 7 };
    }

    public static void Reverse(out Pair data, int n)
    {
        data.Second = new Cell { Number = n + 3 };
        System.GC.Collect();
        data.First = new Cell { Number = data.Second.Number - 2 };
    }

    public static void MissingPart(out Pair data, int n) => Full(out data, n);
    public static void SamePart(out Pair data, int n) => Full(out data, n);
    public static void PriorRead(out Pair data, int n) => Full(out data, n);
#else
    private static void Left(ref Pair data, int n)
    {
        data.First = new Cell { Number = n };
    }

    private static void Right(int n, ref Pair data)
    {
        if (n < 0)
        {
            data.Second = data.First;
            return;
        }
        data.Second = new Cell { Number = data.First.Number + 7 };
    }

    private static void FinishLeft(ref Pair data)
    {
        data.First = new Cell { Number = data.Second.Number - 2 };
    }

    private static void MaybeRight(int n, ref Pair data)
    {
        if (n < 0) data.Second = data.First;
    }

    public static void Joined(ref Pair data, int n)
    {
        Left(ref data, n);
        System.GC.Collect();
        Right(n, ref data);
    }

    public static void Reverse(ref Pair data, int n)
    {
        data.Second = new Cell { Number = n + 3 };
        try { System.GC.Collect(); }
        finally { FinishLeft(ref data); }
    }

    public static void MissingPart(ref Pair data, int n)
    {
        Left(ref data, n);
        MaybeRight(n, ref data);
    }

    public static void SamePart(ref Pair data, int n)
    {
        Left(ref data, n);
        Left(ref data, n + 1);
    }

    public static void PriorRead(ref Pair data, int n)
    {
        FinishLeft(ref data);
        Right(n, ref data);
    }
#endif

    public static void Partition(out int first, int x, out int second)
    {
        if (x < 0)
        {
            second = x + 5;
            first = x - 1;
            return;
        }
        first = x + 2;
        second = first * 3;
    }

    public static void Copy<T>(out T destination, T item) => destination = item;

    public static void Full(out Pair storage, int x)
    {
        storage.First = new Cell { Number = x };
        System.GC.Collect();
        storage.Second = new Cell { Number = storage.First.Number + 1 };
    }

    // Compiling a reference and an implementation separately leaves the
    // caller's MemberRef unchanged. Its signature contains int32& in both.
#if REFERENCE
    public static void Half(out Pair storage, int x) => Full(out storage, x);
    public static void Before(out Pair storage, int x) => Full(out storage, x);
    public static void Assign(out int storage, int x) => storage = x;
    public static void Edit(out int storage, int x) => storage = x;
    public static void Again(out int storage, int x) => storage = x;
#else
    public static void Half(ref Pair storage, int x)
    {
        if (x < 0) storage.First = new Cell { Number = x };
        else storage.Second = new Cell { Number = x };
    }
    public static void Before(ref Pair storage, int x)
    {
        storage.First = storage.Second;
        storage.Second = new Cell { Number = x };
    }
    public static void Assign(ref int storage, int x)
    {
        if (x > 0) storage = x;
    }
    public static void Edit(ref int storage, int x) => storage += x;
    public static void Again(ref int storage, int x)
    {
        if (x <= 0) storage = x;
        else Again(ref storage, x - 1);
    }
#endif
}
