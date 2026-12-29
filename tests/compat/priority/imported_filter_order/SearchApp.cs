using System;
using System.Runtime.ExceptionServices;

public static class SearchApp
{
    private static int Check(int x, Exception original, Exception nested)
    {
        int path = 0;
        try
        {
            try { return SearchBridge.Search(original, nested, ref path); }
            catch (InvalidOperationException e) when (e == original && (path = path * 10 + 8) == 12345678)
            {
                if (path != 123456789 || e != original) return -2;
                try { throw nested; }
                catch (Exception inner) { if (inner != nested) return -3; }
                throw;
            }
        }
        catch (Exception e)
        {
            if (e != original) return -4;
        }
        return path ^ x;
    }

    public static int Distinct(int x)
    {
        return Check(x, new InvalidOperationException(), new InvalidOperationException());
    }

    public static int Reused(int x)
    {
        Exception error = new InvalidOperationException();
        return Check(x, error, error);
    }

    public static int Replaced(int x)
    {
        return Check(x, new InvalidOperationException(), new ArgumentException());
    }

    public static int Recovery(int x)
    {
        int path = 0;
        Exception error = new InvalidOperationException();
        try { return SearchBridge.Automatic(error, ref path); }
        catch (Exception e) when (e == error && (path = path * 10 + 8) == 15678)
        {
            if (path != 156789) return -1;
        }
        var result = SearchSource.Copy(error, in path, out int observed);
        return result == error ? observed ^ x : -2;
    }

    public static int Dispatch(int x)
    {
        uint path = 1U << 31;
        Exception original = new InvalidOperationException();
        var saved = ExceptionDispatchInfo.Capture(original);
        try { return SearchBridge.Forward(saved, ref path); }
        catch (Exception e) when (e == original && path == 1U << 31)
        {
            return path == (1U << 31) + 9 ? x ^ 9 : -2;
        }
    }

    public static int Wide(int x)
    {
        long value = 1L << 33;
        ulong mask = 1UL << 63;
        Exception error = new InvalidOperationException();
        try { return SearchSource.Wide(error, ref value, ref mask); }
        catch (Exception e) when (e == error && value == (1L << 33) + 3 && mask == (1UL << 63) + 7)
        {
            return value == (1L << 33) + 8 ? x ^ 8 : -1;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("SearchApp\tDistinct\t" + string.Join("\t", Array.ConvertAll(inputs, Distinct)));
        Console.WriteLine("SearchApp\tReused\t" + string.Join("\t", Array.ConvertAll(inputs, Reused)));
        Console.WriteLine("SearchApp\tReplaced\t" + string.Join("\t", Array.ConvertAll(inputs, Replaced)));
        Console.WriteLine("SearchApp\tDispatch\t" + string.Join("\t", Array.ConvertAll(inputs, Dispatch)));
        Console.WriteLine("SearchApp\tRecovery\t" + string.Join("\t", Array.ConvertAll(inputs, Recovery)));
        Console.WriteLine("SearchApp\tWide\t" + string.Join("\t", Array.ConvertAll(inputs, Wide)));
    }
}
