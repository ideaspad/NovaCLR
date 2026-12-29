#nullable disable
using System;

internal class LocalFailure : Exception
{
    public LocalFailure() { }
    public LocalFailure(string message) : base(message) { }
    public LocalFailure(string message, Exception cause) : base(message, cause) { }
}

internal sealed class LocalChild : LocalFailure
{
    public LocalChild(string message, Exception cause) : base(message, cause) { }
}

public static class LocalExceptionCases
{
    public static int Forward(int x)
    {
        var cause = new Exception("cause");
        try
        {
            if (x == 0) throw new LocalFailure();
            if (x == 1) throw new LocalFailure("detail");
            throw new LocalChild(x == -1 ? null : "", cause);
        }
        catch (LocalFailure error)
        {
            int value = error.HResult;
            for (int i = 0; i < error.Message.Length; ++i)
                value = unchecked(value * 31 + error.Message[i]);
            return value ^ (error.InnerException == cause ? 7 : 11);
        }
    }
}
