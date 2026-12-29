using System;
using System.Reflection;

namespace Remote;

public sealed class Emitter
{
    private int calls;

    public int Relay(object value)
    {
        if (value == null) return calls;
        try { throw value as Exception; }
        finally { ++calls; }
    }

    public int Chain(int value)
    {
        if (value == 0) return calls;
        try
        {
            try { throw new InvalidOperationException("remote leaf"); }
            catch (Exception cause) { throw new ArgumentException("remote middle", cause); }
        }
        catch (Exception cause) { throw new TargetInvocationException("remote outer", cause); }
        finally { ++calls; }
    }

    public int Explicit(object value) =>
        throw new TargetInvocationException(value as Exception);

    public int Unwrap(object value)
    {
        try { throw value as Exception; }
        catch (Exception observed) { throw observed.GetBaseException(); }
    }
}

public sealed class Cell<T>
{
    private int calls;

    public int Rethrow(object value)
    {
        if (value == null) return calls;
        try { throw value as Exception; }
        catch (Exception caught) { throw new TargetInvocationException("generic outer", caught); }
        finally { ++calls; }
    }

    public int FirstCause(object value)
    {
        try { throw value as Exception; }
        catch (Exception caught) { throw caught.InnerException!; }
    }
}
