using System;

namespace Signals;

public static class Calls
{
    private static int cleanup;

    public static int Chain(int value)
    {
        Pipeline.Save(2);
        var prefix = Pipeline.First + Pipeline.Second;
        Pipeline.Current = prefix + prefix;
        return Pipeline.Invoke(value);
    }

    public static int Capacity(int value)
    {
        Pipeline.Save(13);
        Step triple = Pipeline.First + Pipeline.Second + Pipeline.First;
        Step saved = triple + Pipeline.First;
        Pipeline.Current = triple + Pipeline.Second;
        int different = Pipeline.Invoke(value);
        Pipeline.Current = saved;
        return different + 3 * Pipeline.Invoke(value);
    }

    public static int CombinedAlias(int value)
    {
        Pipeline.BindEdits(3);
        Pipeline.Updates = Pipeline.Earlier + Pipeline.Later + Pipeline.Earlier;
        return Pipeline.EditCall(value);
    }

    public static int Keep(int value)
    {
        Pipeline.Save(8);
        Pipeline.Current = Pipeline.First + Pipeline.Second + Pipeline.First;
        int initial = Pipeline.Invoke(-1);
        GC.Collect();
        return initial + Pipeline.Invoke(value);
    }

    private static int Prefix(int input)
    {
        cleanup += 2 * input;
        return 3;
    }

    private static int Throw(int input)
    {
        try
        {
            cleanup += input;
            throw null;
        }
        finally
        {
            cleanup += 3;
            GC.Collect();
        }
    }

    public static int Unwind(int input)
    {
        Step call = Prefix;
        call += Throw;
        call += _ => cleanup = -1;
        cleanup = 0;
        try { return call(input); }
        catch (NullReferenceException) when (cleanup == 3 * input)
        {
            return cleanup + 100;
        }
    }

    public static int Remove(int value)
    {
        Pipeline.Save(6);
        Pipeline.Current = Pipeline.First + Pipeline.Second + Pipeline.First;
        Pipeline.Current -= Pipeline.First;
        return Pipeline.Invoke(value);
    }
}
