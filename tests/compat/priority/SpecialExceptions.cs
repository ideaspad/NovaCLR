#nullable disable
using System;

public static class SpecialExceptionCases
{
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int code = 17;
        for (int i = 0; i < value.Length; i++) code = unchecked(code * 31 + value[i]);
        return code;
    }

    private static int Observe(ArgumentException error) =>
        unchecked(Hash(error.Message) * 31 + Hash(error.ParamName) + error.HResult);

    private static string Name(int x) => x == 0 ? null : x == 1 ? "" : "参数";
    private static string Message(int x) => x < 0 ? null : x == 0 ? "" : "detail";

    public static int Parameter(int x)
    {
        var cause = new Exception("reason");
        var error = new ArgumentException(Message(x), Name(x), cause);
        if (error.InnerException != cause) return -1;
        return unchecked(Observe(new ArgumentException(Message(x), Name(x))) + 31 * Observe(error));
    }

    public static int NullArgument(int x) =>
        unchecked(Observe(new ArgumentNullException(Name(x))) * 31 +
                  Observe(new ArgumentNullException(Name(x), Message(x))));

    public static int RangeArgument(int x) =>
        unchecked(Observe(new ArgumentOutOfRangeException(Name(x))) * 31 +
                  Observe(new ArgumentOutOfRangeException(Name(x), Message(x))));

    public static int Duplicate(int x) =>
        unchecked(Observe(new DuplicateWaitObjectException(Name(x))) * 31 +
                  Observe(new DuplicateWaitObjectException(Name(x), Message(x))));

    public static int ActualValue(int x)
    {
        object value = x;
        var error = new ArgumentOutOfRangeException(Name(x), value, Message(x));
        if (error.ActualValue != value) return -1;
        return unchecked(Observe(error) * 31 + (int)error.ActualValue);
    }

    public static int CollectActual(int x)
    {
        // The boxed value survives exclusively through the exception record.
        var error = new ArgumentOutOfRangeException("x", x, "detail");
        GC.Collect();
        return (int)error.ActualValue;
    }

    public static int EmptyActual(int x)
    {
        var error = new ArgumentOutOfRangeException("p", x < 0 ? null : "", "msg");
        return Hash(error.Message);
    }

    public static int Disposed(int x)
    {
        var first = new ObjectDisposedException(Name(x));
        var second = new ObjectDisposedException(Name(x), Message(x));
        return unchecked(Hash(first.Message) + 31 * Hash(second.Message) + 37 * Hash(first.ObjectName));
    }

    public static int DisposedObject(int x)
    {
        object instance = x > 0 ? new object() : null;
        try { ObjectDisposedException.ThrowIf(x != 0, instance); }
        catch (ObjectDisposedException error) { return Hash(error.Message) ^ Hash(error.ObjectName); }
        return x;
    }

    public static int DisposedType(int x)
    {
        try { ObjectDisposedException.ThrowIf(x != 0, TypedReference.GetTargetType(__makeref(x))); }
        catch (ObjectDisposedException error) { return Hash(error.Message) ^ Hash(error.ObjectName); }
        return x;
    }

    public static int TypeInitialization(int x)
    {
        var inner = new Exception("cause");
        var error = new TypeInitializationException(Name(x), inner);
        if (error.InnerException != inner) return -1;
        return Hash(error.TypeName) ^ Hash(error.Message);
    }

    public static int Aggregate(int x)
    {
        var cause = new Exception("cause", new Exception("deep"));
        var middle = new AggregateException(Message(x), cause);
        var outer = new AggregateException(Name(x), middle);
        if (outer.GetBaseException() != cause) return -1;
        var flat = outer.Flatten();
        if (flat == outer || flat.InnerException != cause || flat.GetBaseException() != cause) return -2;
        return unchecked(Hash(outer.Message) * 31 + Hash(flat.Message));
    }

    public static int AggregateNullInner(int x)
    {
        try { throw new AggregateException(Message(x), (Exception)null); }
        catch (ArgumentNullException error) { return Observe(error); }
    }

    public static int AggregateEmpty(int x)
    {
        var error = new AggregateException(x < 0 ? null : "msg");
        var flat = error.Flatten();
        if (flat == error || flat.InnerException != null || flat.GetBaseException() != flat) return -1;
        return Hash(flat.Message);
    }

    public static int NestedEmpty(int x)
    {
        var middle = new AggregateException("inside");
        var error = new AggregateException(x < 0 ? null : "msg", middle);
        var flat = error.Flatten();
        if (error.GetBaseException() != middle || flat.InnerException != null || flat.GetBaseException() != flat)
            return -1;
        return Hash(flat.Message);
    }

    public static int ThrowNull(int x)
    {
        try { ArgumentNullException.ThrowIfNull(x < 0 ? null : new object(), Name(x)); }
        catch (ArgumentNullException error) { return Observe(error); }
        return x;
    }

    public static int ThrowEmpty(int x)
    {
        try { ArgumentException.ThrowIfNullOrEmpty(Message(x), Name(x)); }
        catch (ArgumentException error) { return Observe(error); }
        return x;
    }

    public static int ThrowWhiteSpace(int x)
    {
        try { ArgumentException.ThrowIfNullOrWhiteSpace(x > 0 ? " \t" : Message(x), Name(x)); }
        catch (ArgumentException error) { return Observe(error); }
        return x;
    }

    private static int ObserveRange(ArgumentOutOfRangeException error) =>
        unchecked(Observe(error) * 37 + (int)error.ActualValue);

    public static int NullParameterName(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfNegative(x, null); }
        catch (ArgumentOutOfRangeException error)
        {
            if (error.ParamName != null || (int)error.ActualValue != x) return -1;
            return Hash(error.Message);
        }
        return x;
    }

    public static int ThrowNegative(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfNegative(x, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowNegativeOrZero(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfNegativeOrZero(x, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowZero(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfZero(x, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowEqual(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfEqual(x, 0, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowNotEqual(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfNotEqual(x, 0, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowGreaterThan(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfGreaterThan(x, 0, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowGreaterThanOrEqual(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(x, 0, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowLessThan(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfLessThan(x, 0, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }

    public static int ThrowLessThanOrEqual(int x)
    {
        try { ArgumentOutOfRangeException.ThrowIfLessThanOrEqual(x, 0, "value"); }
        catch (ArgumentOutOfRangeException error) { return ObserveRange(error); }
        return x;
    }
}
