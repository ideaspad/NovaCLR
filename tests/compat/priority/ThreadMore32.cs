using System;
using System.Threading;

public static class ThreadMore32Cases
{
    private static int NestedFactory()
    {
        calls++;
        int sum = 0;
        for (int index = 1; index <= 16; ++index)
        {
            var item = new Lazy<int>(index);
            sum += item.Value;
        }
        GC.Collect();
        return sum;
    }

    public static int CallbackStorage(int x)
    {
        calls = 0;
        var lazy = new Lazy<int, int>(new Func<int>(NestedFactory), x);
        var same = (Lazy<int>)lazy;
        int result = lazy.Value;
        return same.Value == result && same.IsValueCreated ? result + lazy.Metadata + calls : -1;
    }

    public static int FactoryArgument(int x)
    {
        calls = 0;
        try { return new Lazy<int, int>(null, x, false).Value; }
        catch (ArgumentNullException e) { if (e.ParamName != "valueFactory") return -1; }
        try { return new Lazy<int>(new Func<int>(Evaluate), (LazyThreadSafetyMode)3).Value; }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.Message != "The mode argument specifies an invalid value. (Parameter 'mode')") return -2;
        }
        return calls;
    }

    public static int EnsureDefaultObjectFlag(int x)
    {
        object gate = null;
        bool ready = x < 0;
        object target = null;
        object first = LazyInitializer.EnsureInitialized(ref target, ref ready, ref gate);
        if (!ready || (gate == null) != (x < 0) || (first == null) != (x < 0)) return -1;
        GC.Collect();
        return ReferenceEquals(target, first) ? 1 : 0;
    }

    public static int EnsureExisting(int x)
    {
        calls = 0;
        object target = x;
        object gate = null;
        object result = LazyInitializer.EnsureInitialized(ref target, ref gate, new Func<object>(CreateBox));
        object another = LazyInitializer.EnsureInitialized(ref target, null);
        return gate == null && calls == 0 && ReferenceEquals(result, another) ? (int)result + 1 : 0;
    }

    private static object CreateBox()
    {
        ++calls;
        GC.Collect();
        return calls + 20;
    }

    private static object NullResult() => null;

    private static string CreateText()
    {
        ++calls;
        return new string('L', calls + 3);
    }

    public static int EnsureDefault(int x)
    {
        object target = null;
        object first = LazyInitializer.EnsureInitialized(ref target);
        GC.Collect();
        object second = LazyInitializer.EnsureInitialized(ref target);
        return first != null && ReferenceEquals(first, second) && ReferenceEquals(target, first) ? x + 7 : 0;
    }

    public static int EnsureObjectFactory(int x)
    {
        object target = null;
        calls = 0;
        object first = LazyInitializer.EnsureInitialized(ref target, new Func<object>(CreateBox));
        GC.Collect();
        object second = LazyInitializer.EnsureInitialized(ref target, new Func<object>(CreateBox));
        return ReferenceEquals(first, second) && ReferenceEquals(target, first) ? (int)second + calls : 0;
    }

    public static int EnsureDefaultFlag(int x)
    {
        object gate = null;
        int value = x;
        bool ready = x >= 0;
        int result = LazyInitializer.EnsureInitialized(ref value, ref ready, ref gate);
        if (!ready || result != value || (gate == null) != (x >= 0)) return -1;
        return value;
    }

    public static int EnsureExplicitFlag(int x)
    {
        object gate = null;
        int value = x;
        bool ready = false;
        calls = 0;
        try { return LazyInitializer.EnsureInitialized(ref value, ref ready, ref gate, new Func<int>(Retry)); }
        catch (InvalidOperationException) { }
        if (value != x || gate == null || ready || Monitor.IsEntered(gate)) return -1;
        object saved = gate;
        int retried = LazyInitializer.EnsureInitialized(ref value, ref ready, ref gate, new Func<int>(Retry));
        int existing = LazyInitializer.EnsureInitialized(ref value, ref ready, ref gate, new Func<int>(Retry));
        return ready && ReferenceEquals(saved, gate) ? retried + existing + calls : -2;
    }

    public static int EnsureLocked(int x)
    {
        object gate = new object();
        object target = null;
        calls = 0;
        lock (gate)
        {
            var created = LazyInitializer.EnsureInitialized(ref target, ref gate, new Func<object>(CreateBox));
            if (!Monitor.IsEntered(gate) || !ReferenceEquals(target, created)) return -1;
        }
        return !Monitor.IsEntered(gate) ? (int)target + x : -2;
    }

    public static int EnsureString(int x)
    {
        string target = x == 0 ? null : "before";
        object gate = null;
        calls = 0;
        string created = LazyInitializer.EnsureInitialized(ref target, ref gate, new Func<string>(CreateText));
        return ReferenceEquals(created, target) && (gate == null) == (x != 0) ? calls + target.Length : -1;
    }

    public static int EnsureRefusal(int x)
    {
        object target = null;
        object gate = null;
        try { return (int)LazyInitializer.EnsureInitialized(ref target, new Func<object>(NullResult)); }
        catch (InvalidOperationException e) { if (e.Message != "ValueFactory returned null.") return -1; }
        try { return (int)LazyInitializer.EnsureInitialized(ref target, ref gate, new Func<object>(NullResult)); }
        catch (InvalidOperationException) { if (gate == null || Monitor.IsEntered(gate)) return -2; }
        bool ready = false;
        object result = LazyInitializer.EnsureInitialized(ref target, ref ready, ref gate, new Func<object>(NullResult));
        return ready && result == null ? x + 5 : -3;
    }

    public static int EnsureNullFactory(int x)
    {
        object gate = null;
        bool ready = false;
        int target = x;
        try { return LazyInitializer.EnsureInitialized(ref target, ref ready, ref gate, null); }
        catch (NullReferenceException) { }
        if (gate == null || Monitor.IsEntered(gate) || ready || target != x) return -1;
        ready = true;
        return LazyInitializer.EnsureInitialized(ref target, ref ready, ref gate, null);
    }

    public static int EnsureAlias(int x)
    {
        calls = 0;
        object alias = null;
        object result = LazyInitializer.EnsureInitialized(ref alias, ref alias, new Func<object>(CreateBox));
        return ReferenceEquals(result, alias) && !Monitor.IsEntered(alias) ? calls : -1;
    }

    private static int calls;

    private static int Evaluate()
    {
        ++calls;
        GC.Collect();
        return calls * 17;
    }

    private static int Retry()
    {
        if (++calls == 1) throw new InvalidOperationException("first");
        return calls;
    }

    public static int NoFactory(int x)
    {
        var first = new Lazy<int>();
        var second = new Lazy<int>(false);
        var third = new Lazy<int>(LazyThreadSafetyMode.PublicationOnly);
        if (first.IsValueCreated || second.IsValueCreated || third.IsValueCreated) return -1;
        int sum = first.Value + second.Value + third.Value;
        return first.IsValueCreated && second.IsValueCreated && third.IsValueCreated ? x + sum : -2;
    }

    public static int AlreadyCreated(int x)
    {
        var value = new Lazy<int>(x);
        return value.IsValueCreated && value.ToString() == x.ToString() ? value.Value ^ 11 : 0;
    }

    public static int Defer(int x)
    {
        calls = 0;
        var lazy = new Lazy<int>(new Func<int>(Evaluate));
        var alias = lazy;
        GC.Collect();
        if (alias.IsValueCreated || calls != 0 || lazy.ToString() != "Value is not created.") return -1;
        int n = alias.Value + lazy.Value;
        return calls == 1 && lazy.IsValueCreated && lazy.ToString() == "17" ? n + x : -2;
    }

    public static int WithBoolean(int x)
    {
        calls = 0;
        var value = new Lazy<int>(new Func<int>(Evaluate), x >= 0);
        return value.Value + value.Value + calls;
    }

    public static int CachedException(int x)
    {
        calls = 0;
        var lazy = new Lazy<int>(new Func<int>(Retry), x < 0 ? LazyThreadSafetyMode.None : LazyThreadSafetyMode.ExecutionAndPublication);
        InvalidOperationException first = null;
        try { return lazy.Value; }
        catch (InvalidOperationException e) { first = e; }
        GC.Collect();
        if (lazy.IsValueCreated) return -1;
        try { return lazy.Value; }
        catch (InvalidOperationException e) { return ReferenceEquals(first, e) && e.Message == "first" ? calls : -2; }
    }

    public static int RetryFactory(int x)
    {
        calls = 0;
        var lazy = new Lazy<int>(new Func<int>(Retry), LazyThreadSafetyMode.PublicationOnly);
        try { return lazy.Value; }
        catch (InvalidOperationException) { }
        if (lazy.IsValueCreated) return -1;
        return lazy.Value * 10 + lazy.Value + calls;
    }

    public static int Metadata(int x)
    {
        var a = new Lazy<int, int>(x);
        var b = new Lazy<int, int>(x + 1, false);
        var c = new Lazy<int, int>(x + 2, LazyThreadSafetyMode.None);
        if (a.IsValueCreated || b.IsValueCreated || c.IsValueCreated) return -1;
        int sum = a.Value + b.Value + c.Value;
        return sum + a.Metadata + b.Metadata + c.Metadata;
    }

    public static int MetadataFactory(int x)
    {
        calls = 0;
        var a = new Lazy<int, int>(new Func<int>(Evaluate), x);
        var b = new Lazy<int, int>(new Func<int>(Evaluate), x + 1, true);
        var c = new Lazy<int, int>(new Func<int>(Evaluate), x + 2, LazyThreadSafetyMode.ExecutionAndPublication);
        int sum = a.Metadata + b.Metadata + c.Metadata;
        if (calls != 0) return -1;
        return sum + a.Value + b.Value + c.Value + a.Value;
    }

    public static int InvalidFactory(int x)
    {
        try { return new Lazy<int>(null, (LazyThreadSafetyMode)3).Value; }
        catch (ArgumentNullException e) { return e.ParamName == "valueFactory" ? x + 1 : 0; }
    }

    public static int InvalidMode(int x)
    {
        try { return new Lazy<int, int>(x, (LazyThreadSafetyMode)(x < 0 ? -1 : 3)).Value; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "mode" && e.ActualValue == null ? 1 : 0; }
    }
}
