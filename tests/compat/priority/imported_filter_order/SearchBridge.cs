using System;
using System.Runtime.ExceptionServices;

public static class SearchBridge
{
    public static int Forward(ExceptionDispatchInfo info, ref uint path)
    {
        return SearchSource.Dispatch(info, ref path);
    }

    public static int Search(Exception original, Exception nested, ref int path)
    {
        try { return SearchSource.Raise(original, ref path); }
        catch (Exception e) when (e == original && SearchSource.Predicate(ref path, nested))
        {
            return -1;
        }
        catch (Exception e) when (e == original && (path = path * 10 + 5) == 12345)
        {
            path = path * 10 + 7;
            throw;
        }
        finally { path = path * 10 + 9; }
    }

    public static int Automatic(Exception original, ref int path)
    {
        try { return SearchSource.Raise(original, ref path); }
        catch (Exception) when (checked(int.MaxValue + path) > 0) { return -1; }
        catch (Exception e) when (e == original && (path = path * 10 + 5) == 15)
        {
            path = path * 10 + 7;
            throw;
        }
        finally { path = path * 10 + 9; }
    }
}
