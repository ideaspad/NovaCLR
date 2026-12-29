#nullable disable
using System;
using System.Runtime.CompilerServices;
using System.Threading;

public static class ExceptionDeepCases
{
    private static int Hash(string text)
    {
        int code = 17;
        for (int i = 0; i < text.Length; i++) code = unchecked(code * 31 + text[i]);
        return code;
    }

    private static string Text(int x) => x == 0 ? null : x > 0 ? "" : "detail";

    public static int Format(int x)
    {
        Exception inner = new ArgumentException("failure", "name");
        Exception outer = new Exception(Text(x), inner);
        return Hash(outer.ToString()) ^ Hash(new Exception(Text(x)).ToString());
    }

    public static int Image(int x)
    {
        var cause = new Exception("failure");
        var image = new BadImageFormatException("bad image", Text(x), cause);
        return Hash(image.ToString());
    }

    public static int Aggregate(int x)
    {
        var first = new Exception(Text(x));
        var second = new InvalidOperationException("two", first);
        var third = new MissingMethodException("T", "Run");
        var aggregate = new AggregateException(Text(x), new Exception[] { first, second, third });
        return Hash(aggregate.ToString());
    }

    public static int TypeIdentity(int x)
    {
        Exception first = new Exception("first");
        Exception second = x > 0 ? new InvalidOperationException() : new Exception("second");
        return (object)first.GetType() == (object)second.GetType() ? 1 : 2;
    }

    public static int Collection(int x)
    {
        var error = new Exception();
        var data = error.Data;
        if (data.Count != 0 || data["k"] != null) return -1;
        data.Add("k", x);
        data[x] = unchecked(x + 1);
        GC.Collect();
        if (!error.Data.Contains("k") || data.Count != 2) return -2;
        int observed = (int)data["k"] ^ (int)data[x];
        data["k"] = ~x;
        data.Remove(x);
        if (data.Count != 1 || (int)error.Data["k"] != ~x) return -3;
        data.Clear();
        return data.Count == 0 ? observed : -4;
    }

    public static int DuplicateKey(int x)
    {
        var data = new Exception().Data;
        data.Add(x, x);
        try { data.Add(x, ~x); }
        catch (ArgumentException) { return (int)data[x]; }
        return 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Raise(Exception error) { throw error; }

    public static int Target(int x)
    {
        var error = new InvalidOperationException(Text(x));
        if (error.TargetSite != null) return -1;
        try { Raise(error); }
        catch (Exception caught)
        {
            if (caught.TargetSite == null) return -2;
            return Hash(caught.TargetSite.Name) ^ Hash(caught.ToString());
        }
        return -2;
    }

    public static int Canceled(int x)
    {
        var token = new CancellationToken(x < 0);
        var error = new OperationCanceledException(token);
        if (error.CancellationToken != token) return -1;
        var withText = new OperationCanceledException(Text(x), token);
        var withCause = new OperationCanceledException(Text(x), error, token);
        if (withCause.InnerException != error || withCause.CancellationToken != token) return -2;
        if (token.CanBeCanceled != token.IsCancellationRequested) return -3;
        return unchecked(Hash(error.Message) * 31 + Hash(withText.Message) + Hash(withCause.Message));
    }

    public static int CancelIfRequested(int x)
    {
        var token = new CancellationToken(x != 0);
        try { token.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException error)
        {
            return error.CancellationToken.Equals(token) ? Hash(error.Message) : -1;
        }
        return token == CancellationToken.None ? x : -2;
    }

    public static unsafe int Pointer(int x)
    {
        int* value = stackalloc int[1];
        value[0] = x;
        ArgumentNullException.ThrowIfNull(value, "value");
        return value[0];
    }
}

public static class OverrideCases
{
    private sealed class AggregateError : AggregateException
    {
        public string InheritedMessage() => base.Message;
        public string InheritedText() => base.ToString();
        public Exception InheritedBase() => base.GetBaseException();
    }

    public static int Aggregate(int x)
    {
        var error = new AggregateError();
        if (error.InheritedBase() != error) return -1;
        return x ^ error.InheritedMessage().Length ^ error.InheritedText().Length;
    }

    private sealed class ArgumentError : ArgumentException
    {
        public string InheritedMessage() => base.Message;
    }

    public static int Argument(int x)
    {
        var error = new ArgumentError();
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class ArgumentOutOfRangeError : ArgumentOutOfRangeException
    {
        public string InheritedMessage() => base.Message;
    }

    public static int ArgumentOutOfRange(int x)
    {
        var error = new ArgumentOutOfRangeError();
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class BadImageFormatError : BadImageFormatException
    {
        public string InheritedMessage() => base.Message;
        public string InheritedText() => base.ToString();
    }

    public static int BadImageFormat(int x)
    {
        var error = new BadImageFormatError();
        return x ^ error.InheritedMessage().Length ^ error.InheritedText().Length;
    }

    private sealed class MissingFieldError : MissingFieldException
    {
        public string InheritedMessage() => base.Message;
    }

    public static int MissingField(int x)
    {
        var error = new MissingFieldError();
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class MissingMethodError : MissingMethodException
    {
        public string InheritedMessage() => base.Message;
    }

    public static int MissingMethod(int x)
    {
        var error = new MissingMethodError();
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class MissingMemberError : MissingMemberException
    {
        public string InheritedMessage() => base.Message;
    }

    public static int MissingMember(int x)
    {
        var error = new MissingMemberError();
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class ObjectDisposedError : ObjectDisposedException
    {
        public ObjectDisposedError(string message, Exception cause) : base(message, cause) { }
        public string InheritedMessage() => base.Message;
    }

    public static int ObjectDisposed(int x)
    {
        var error = new ObjectDisposedError("detail", new Exception());
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class TypeLoadError : TypeLoadException
    {
        public string InheritedMessage() => base.Message;
    }

    public static int TypeLoad(int x)
    {
        var error = new TypeLoadError();
        return x ^ error.InheritedMessage().Length;
    }

    private sealed class SimpleError : Exception
    {
        public string InheritedText() => base.ToString();
    }

    public static int Simple(int x)
    {
        var error = new SimpleError();
        return x ^ error.InheritedText().Length;
    }
}
