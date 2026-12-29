#nullable disable
using System;
using System.Threading;
using System.Threading.Tasks;

public static class ExceptionLifetimeCases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int result = 17;
        for (int i = 0; i < text.Length; ++i)
            result = unchecked(result * 31 + text[i]);
        return result;
    }

    public static int Source(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        if (!token.CanBeCanceled || token.IsCancellationRequested || token == CancellationToken.None) return -1;
        if (token != source.Token || token == new CancellationToken(true)) return -2;
        var error = new OperationCanceledException(token);
        if (x != 0)
        {
            source.Cancel(x < 0);
            source.Cancel();
        }
        if (source.IsCancellationRequested != token.IsCancellationRequested ||
            error.CancellationToken != token || !token.Equals(source.Token)) return -3;
        try { token.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException caught)
        {
            return caught.CancellationToken == token ? Hash(caught.Message) : -4;
        }
        finally { source.Dispose(); }
        return 0;
    }

    public static int DisposeRepeated(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        if (x < 0) source.Cancel();
        source.Dispose();
        source.Dispose();
        if (source.IsCancellationRequested != token.IsCancellationRequested || !token.CanBeCanceled) return -1;
        try
        {
            if (x < 0) return source.Token.CanBeCanceled ? -2 : -3;
            if (x == 0) source.Cancel();
            else return source.TryReset() ? -4 : -5;
        }
        catch (ObjectDisposedException error) { return Hash(error.Message) ^ Hash(error.ObjectName); }
        return -6;
    }

    public static int ResetAndLink(int x)
    {
        var parent = new CancellationTokenSource();
        var token = parent.Token;
        var child = CancellationTokenSource.CreateLinkedTokenSource(token);
        if (x < 0 && !parent.TryReset()) return -1;
        if (x == 0) child.Dispose();
        parent.Cancel();
        if (parent.TryReset() || !token.IsCancellationRequested || parent.Token != token) return -2;
        int result = child.IsCancellationRequested ? 1 : 0;
        parent.Dispose();
        child.Dispose();
        return result;
    }

    public static int Chain(int x)
    {
        var a = new CancellationTokenSource();
        var b = new CancellationTokenSource();
        if (x < 0) b.Cancel();
        var child = CancellationTokenSource.CreateLinkedTokenSource(a.Token, b.Token);
        var grandchild = CancellationTokenSource.CreateLinkedTokenSource(child.Token);
        if (x > 0) a.Cancel();
        if (a.Token == b.Token || child.Token == grandchild.Token) return -1;
        if (x == 0) child.Cancel();
        int state = (a.IsCancellationRequested ? 1 : 0) | (b.IsCancellationRequested ? 2 : 0) |
                    (child.IsCancellationRequested ? 4 : 0) | (grandchild.IsCancellationRequested ? 8 : 0);
        grandchild.Dispose();
        child.Dispose();
        b.Dispose();
        a.Dispose();
        return state;
    }

    public static int TaskCancellation(int x)
    {
        var source = new CancellationTokenSource();
        var cause = new Exception("cause");
        var token = source.Token;
        var failure = new TaskCanceledException("stopped", cause, token);
        if (x <= 0) source.Cancel();
        source.Dispose();
        try { throw failure; }
        catch (OperationCanceledException error)
        {
            if (error.CancellationToken != token || error.InnerException != cause || error.Message != "stopped") return -1;
            return error.CancellationToken.IsCancellationRequested ? error.HResult : 0;
        }
    }

    public static int UsingScope(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        try
        {
            using (source)
            {
                if (x < 0) throw new InvalidOperationException("early");
                if (x > 0) source.Cancel();
            }
        }
        catch (InvalidOperationException) { }
        try { source.Cancel(); }
        catch (ObjectDisposedException error)
        {
            return Hash(error.Message) ^ (token.IsCancellationRequested ? 1 : 0);
        }
        return -1;
    }
}
