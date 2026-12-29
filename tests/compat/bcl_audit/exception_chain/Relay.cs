using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

namespace West
{
    public class Base : Exception
    {
        public int Value;
        public Base() { }
        public Base(string message) : base(message) { }
        public Base(string message, Exception cause) : base(message, cause) { }
    }

    public sealed class Leaf : Base
    {
        public int Detail;
        public Leaf() { }
        public Leaf(string message) : base(message) { }
        public Leaf(string message, Exception cause) : base(message, cause) { }
    }
}

public static class Relay
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bare(int x) => throw new West.Leaf { Value = x, Detail = 19 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Message(string text) => throw new West.Leaf(text) { Value = 18, Detail = 23 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Wrap(Exception inner) => throw new West.Leaf("west", inner) { Value = 37, Detail = 29 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Observe(Func<int, int> callback, int x)
    {
        try { return callback(x); }
        catch (West.Base own) { return own.Value ^ 0x100; }
        catch (East.Leaf e) when (e.Value == x) { return e.Detail ^ e.Value; }
        catch (East.Base e) { return e.Value ^ 0x200; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Forward(Func<Exception, int> callback, Exception inner)
    {
        try { return callback(inner); }
        catch (West.Base e) when (e.InnerException == inner)
        {
            e.Value += 3;
            throw;
        }
        catch (East.Leaf e) when (e.InnerException == inner)
        {
            e.Detail += 3;
            Edi.Capture(e).Throw();
            return -101;
        }
        catch (East.Base) { return -102; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Compose(Func<Exception, int> callback, Exception inner)
    {
        try { return callback(inner); }
        catch (West.Leaf e) { throw new East.Leaf("relay", e) { Value = 48 }; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Transit(int x)
    {
        var cause = new Exception("bridge");
        try { throw new East.Leaf("transit", cause) { Value = x }; }
        catch (East.Base e) when (e.InnerException == cause && e.Value == x)
        {
            e.Value += 11;
            throw;
        }
        catch (Exception) { return -204; }
    }
}
