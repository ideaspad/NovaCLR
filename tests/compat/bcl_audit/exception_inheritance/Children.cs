using System;
using System.Runtime.CompilerServices;
using Foundation;

namespace Branch;

public class Remote : Parent
{
    public int Code;
    public Remote() { }
    public Remote(string text) : base(text) { }
    public Remote(string text, Exception cause) : base(text, cause) { }
}

public sealed class Terminal : Remote
{
    public int Detail;
    public Terminal() { }
    public Terminal(string text) : base(text) { }
    public Terminal(string text, Exception cause) : base(text, cause) { }
}

public static class Worker
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fire(int x)
    {
        var cause = new Exception("seed");
        try { throw new Terminal("remote", cause) { Value = x, Code = 11, Detail = 23 }; }
        catch (Parent e) when (e.InnerException == cause && e.Value == x)
        {
            e.Value ^= 17;
            throw;
        }
        catch (Exception) { return -101; }
    }
}
