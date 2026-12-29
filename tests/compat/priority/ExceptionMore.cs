#nullable disable
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;

public static class ExceptionMoreCases
{
    private static string Name(int x) => x == 0 ? null : x < 0 ? "name" : "";
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int hash = 17;
        for (int i = 0; i < text.Length; i++) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int Dispatch(int x)
    {
        var source = new InvalidOperationException(Name(x));
        var saved = ExceptionDispatchInfo.Capture(source);
        if (saved.SourceException != source) return -1;
        try { saved.Throw(); }
        catch (InvalidOperationException error)
        {
            if (error != source) return -2;
            try { ExceptionDispatchInfo.Throw(error); }
            catch (Exception next) { return next == error ? Hash(next.Message) : -3; }
        }
        return -4;
    }

    public static int DispatchNull(int x)
    {
        try
        {
            if (x < 0) ExceptionDispatchInfo.Throw(null);
            if (x == 0) ExceptionDispatchInfo.SetRemoteStackTrace(null, null);
            ExceptionDispatchInfo.Capture(null);
        }
        catch (ArgumentNullException error) { return Hash(error.ParamName); }
        return -1;
    }

    public static int Remote(int x)
    {
        var error = new Exception();
        if (error.StackTrace != null) return -1;
        try
        {
            var same = ExceptionDispatchInfo.SetRemoteStackTrace(error, Name(x));
            if (error != same) return -2;
            ExceptionDispatchInfo.SetCurrentStackTrace(error);
        }
        catch (ArgumentNullException e) { return Hash(e.ParamName); }
        catch (InvalidOperationException) { return Hash(error.StackTrace); }
        return -3;
    }

    public static int Current(int x)
    {
        var error = new Exception(Name(x));
        if (ExceptionDispatchInfo.SetCurrentStackTrace(error) != error) return -1;
        if (!error.StackTrace.Contains("ExceptionMoreCases.Current(")) return -2;
        try { ExceptionDispatchInfo.SetRemoteStackTrace(error, "remote"); }
        catch (InvalidOperationException) { return x; }
        return -3;
    }

    public static int Metadata(int x)
    {
        var error = new Exception();
        if (error.Source != null || error.HelpLink != null) return -1;
        error.Source = Name(x);
        error.HelpLink = Name(~x);
        return Hash(error.Source) ^ Hash(error.HelpLink);
    }

    public static int Events(int x)
    {
        var error = new Exception(Name(x));
        var first = new FirstChanceExceptionEventArgs(error);
        if (first.Exception != error) return -1;
        var args = new UnhandledExceptionEventArgs(x, x < 0);
        GC.Collect();
        return args.IsTerminating ? ~(int)args.ExceptionObject : (int)args.ExceptionObject;
    }

    public static int AggregateArray(int x)
    {
        var first = new Exception("first");
        var second = new Exception("second");
        var items = new Exception[] { first, second };
        var aggregate = new AggregateException(Name(x), items);
        items[0] = second;
        var list = aggregate.InnerExceptions;
        if (list.Count != 2 || list[0] != first || list[1] != second) return -1;
        if (aggregate.InnerException != first || aggregate.GetBaseException() != aggregate) return -2;
        return Hash(aggregate.Message);
    }

    public static int AggregateBreadth(int x)
    {
        var a = new Exception("one");
        var b = new Exception("two");
        var c = new Exception("three");
        var nested = new AggregateException(new Exception[] { a, b });
        var array = new Exception[] { nested, c, a };
        var aggregate = new AggregateException(Name(x), (IEnumerable<Exception>)array);
        var flat = aggregate.Flatten();
        if (flat.InnerExceptions.Count != 4 || flat.InnerExceptions[0] != c) return -1;
        if (flat.InnerExceptions[1] != a || flat.InnerExceptions[2] != a || flat.InnerExceptions[3] != b) return -2;
        return Hash(flat.Message);
    }

    public static int AggregateSequence(int x)
    {
        var items = new Exception[2];
        items[0] = new Exception(Name(x));
        items[1] = items[0];
        var error = new AggregateException((IEnumerable<Exception>)items);
        if (error.InnerExceptions.Count != items.Length || error.InnerExceptions[0] != items[1]) return -1;
        try { return Hash(error.InnerExceptions[x].Message); }
        catch (ArgumentOutOfRangeException) { return x; }
    }

    public static int InvalidElements(int x)
    {
        try
        {
            if (x < 0) throw new AggregateException((Exception[])null);
            throw new AggregateException(new Exception[1]);
        }
        catch (ArgumentException error) { return Hash(error.Message); }
    }

    public static int Missing(int x)
    {
        string name = Name(x);
        return unchecked(Hash(new MissingFieldException(name, "f").Message)
            + Hash(new MissingMethodException(name, (string)null).Message) * 31
            + Hash(new MissingMemberException(name, "m").Message) * 37);
    }

    public static int BadImage(int x)
    {
        var cause = new Exception("inner");
        var error = new BadImageFormatException("message", Name(x), cause);
        if (error.InnerException != cause || error.FusionLog != null) return -1;
        var other = new BadImageFormatException("file", Name(x));
        return Hash(error.FileName) ^ Hash(other.Message);
    }

    public static int InvalidCast(int x)
    {
        var error = new InvalidCastException(Name(x), x);
        return error.HResult ^ Hash(error.Message);
    }

    public static int Finite(int x)
    {
        double number = x;
        var cause = new Exception(Name(x));
        var a = new NotFiniteNumberException(number);
        var b = new NotFiniteNumberException(Name(x), number);
        var c = new NotFiniteNumberException("c", number, cause);
        if (c.OffendingNumber != number || c.InnerException != cause) return -1;
        return Hash(a.Message) ^ Hash(b.Message) ^ (int)c.OffendingNumber;
    }

    public static int Warning(int x)
    {
        var a = new WarningException(Name(x), "url");
        var b = new WarningException("msg", Name(x), "topic");
        return Hash(a.HelpUrl) ^ Hash(a.Message) ^ Hash(b.HelpTopic) ^ Hash(b.HelpUrl);
    }

    public static int EnumArgument(int x)
    {
        var error = new InvalidEnumArgumentException("p", x, TypedReference.GetTargetType(__makeref(x)));
        return Hash(error.Message) ^ Hash(error.ParamName);
    }

    public static int Wrapped(int x)
    {
        var error = new RuntimeWrappedException(x);
        GC.Collect();
        return Hash(error.Message) ^ (int)error.WrappedException;
    }

    public static int Unmatched(int x)
    {
        var cause = new Exception("cause");
        var first = new SwitchExpressionException(cause);
        var second = new SwitchExpressionException(x);
        if (first.InnerException != cause || first.UnmatchedValue != null) return -1;
        return (int)second.UnmatchedValue ^ Hash(second.Message);
    }

    public static int TypeName(int x) => Hash(new TypeLoadException(Name(x)).TypeName);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Origin(int value, Exception error) { throw error; }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Relay(int value)
    {
        try { Origin(value, new Exception("inner")); }
        catch (Exception caught)
        {
#pragma warning disable CA2200 // Compare a fresh throw against CIL rethrow.
            if (value < 0) throw caught;
#pragma warning restore CA2200
            throw;
        }
    }

    public static int RethrowFrames(int input)
    {
        try { Relay(input); }
        catch (Exception error) { return Hash(error.StackTrace); }
        return -1;
    }

    public static int DispatchFrames(int input)
    {
        try { Origin(input, new Exception("inner")); }
        catch (Exception error)
        {
            var saved = ExceptionDispatchInfo.Capture(error);
            try { saved.Throw(); }
            catch (Exception next) { return Hash(next.StackTrace); }
        }
        return -1;
    }

    private static bool Accept(Exception error) => error.Message == "accepted";

    private static bool Interrupt(Exception error)
    {
        throw new InvalidOperationException("interrupted", error);
    }

    public static int HandlePartial(int x)
    {
        var accepted = new Exception("accepted");
        var first = new Exception("first");
        var nested = new AggregateException("nested", accepted);
        var items = new Exception[4];
        items[0] = first;
        items[1] = accepted;
        items[2] = nested;
        items[3] = x < 0 ? accepted : first;
        var source = new AggregateException("source", items);
        try { source.Handle(new Func<Exception, bool>(Accept)); }
        catch (AggregateException error)
        {
            var remaining = error.InnerExceptions;
            if (error == source || error.InnerException != first || source.InnerExceptions.Count != 4) return -1;
            if (remaining.Count != (x < 0 ? 2 : 3)) return -2;
            if (remaining[0] != first || remaining[1] != nested || (x >= 0 && remaining[2] != first)) return -3;
            return Hash(error.Message);
        }
        return -4;
    }

    public static int HandleComplete(int x)
    {
        var items = new Exception[x < 0 ? 0 : 2];
        if (x >= 0) items[0] = items[1] = new Exception("accepted");
        var source = new AggregateException(items);
        source.Handle(new Func<Exception, bool>(Accept));
        return source.InnerExceptions.Count;
    }

    public static int HandleCallbackFailure(int x)
    {
        var cause = new Exception(Name(x));
        var source = new AggregateException("outer", cause);
        try { source.Handle(new Func<Exception, bool>(Interrupt)); }
        catch (InvalidOperationException error)
        {
            return error.InnerException == cause ? Hash(error.Message) : -1;
        }
        return -2;
    }

    public static int HandleNull(int x)
    {
        try { new AggregateException().Handle(null); }
        catch (ArgumentNullException error) { return Hash(error.ParamName) ^ x; }
        return -1;
    }

    public static int ContractMessage(int x)
    {
        string condition = x < 0 ? null : x == 0 ? "" : "condition";
        string message = x < 0 ? "detail" : x == 0 ? null : "failure";
        int result = 17;
        for (int k = 0; k < 6; ++k)
            result = unchecked(result * 31 + Hash(ContractHelper.RaiseContractFailedEvent(
                (System.Diagnostics.Contracts.ContractFailureKind)k, message, condition, null)));
        return result;
    }

    public static int ContractInvalid(int x)
    {
        try
        {
            ContractHelper.RaiseContractFailedEvent(
                (System.Diagnostics.Contracts.ContractFailureKind)(x <= 0 ? -1 : 6), "detail", "condition", null);
        }
        catch (ArgumentException e) { return Hash(e.ParamName) ^ Hash(e.Message); }
        return -1;
    }
}
