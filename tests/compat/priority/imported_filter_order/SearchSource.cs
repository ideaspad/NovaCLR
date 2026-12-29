using System;
using System.Runtime.ExceptionServices;

public static class SearchSource
{
    public static int Raise(Exception original, ref int path)
    {
        try
        {
            path = path * 10 + 1;
            throw original;
        }
        finally { path = path * 10 + 6; }
    }

    public static bool Predicate(ref int path, Exception nested)
    {
        try
        {
            path = path * 10 + 2;
            throw nested;
        }
        catch (Exception e) when (e == nested && (path = path * 10 + 3) != 0)
        {
            throw;
        }
        finally
        {
            path = path * 10 + 4;
            if (nested is ArgumentException) throw null;
        }
    }

    public static Exception Copy(Exception error, in int source, out int observed)
    {
        observed = source;
        return error;
    }

    public static int Dispatch(ExceptionDispatchInfo info, ref uint path)
    {
        try
        {
            info.Throw();
            return -1;
        }
        finally { path += 9; }
    }

    public static int Wide(Exception error, ref long value, ref ulong mask)
    {
        try { throw error; }
        catch (Exception e) when (e == error && (value += 3) != 0)
        {
            mask ^= 7;
            throw;
        }
        finally { value += 5; }
    }
}
