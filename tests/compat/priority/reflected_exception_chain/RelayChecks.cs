using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using Remote;
using Cell = Remote.Cell<int>;

public sealed class Bridge
{
    public int Inner(int mode)
    {
        var call = typeof(Emitter).GetMethod(nameof(Emitter.Chain))!;
        var remote = new Emitter();
        if (mode == 0) return (int)call.Invoke(remote, new object[] { 1 })!;
        return (int)call.Invoke(remote, BindingFlags.DoNotWrapExceptions, null, new object[] { 1 }, null)!;
    }
}

public static class RelayChecks
{
    private const BindingFlags Direct = BindingFlags.DoNotWrapExceptions;

    private static int Reuse(int x, bool directFirst)
    {
        var source = new Emitter();
        var call = typeof(Emitter).GetMethod(nameof(Emitter.Relay))!;
        var original = new FormatException("payload");
        var args = new object[] { original };
        for (int i = 0; i < 2; ++i)
        {
            bool direct = i == 0 ? directFirst : !directFirst;
            try
            {
                if (direct) call.Invoke(source, Direct, null, args, null);
                else call.Invoke(source, args);
                return -1;
            }
            catch (Exception observed)
            {
                GC.Collect();
                if (direct ? observed is not FormatException : observed is not TargetInvocationException) return -2;
                var leaf = direct ? observed : observed.InnerException;
                if (!ReferenceEquals(leaf, original) || !ReferenceEquals(leaf, args[0]) ||
                    !ReferenceEquals(observed.GetBaseException(), original) || leaf!.Message != "payload") return -3;
                if (i == 0) leaf.HelpLink = "kept";
                else if (original.HelpLink != "kept") return -4;
            }
        }
        args[0] = null!;
        return x ^ (int)call.Invoke(source, args)!;
    }

    public static int DirectFirst(int x) => Reuse(x, true);
    public static int WrappedFirst(int x) => Reuse(x, false);

    private static int Layers(int x, int inner, int flags)
    {
        var method = typeof(Bridge).GetMethod(nameof(Bridge.Inner))!;
        try { return (int)method.Invoke(new Bridge(), (BindingFlags)flags, null, new object[] { inner }, null)!; }
        catch (TargetInvocationException error)
        {
            var layer = error;
            int wrappers = 0;
            while (layer.InnerException is TargetInvocationException child)
            {
                layer = child;
                ++wrappers;
            }
            var middle = layer.InnerException;
            var leaf = error.GetBaseException();
            GC.Collect();
            if (layer.Message != "remote outer" || middle is not ArgumentException ||
                middle.Message != "remote middle" || leaf is not InvalidOperationException ||
                leaf.Message != "remote leaf" || !ReferenceEquals(leaf, middle.InnerException)) return -5;
            return x ^ (10 + wrappers);
        }
    }

    public static int BothWrapped(int x) => Layers(x, 0, (int)BindingFlags.Default);
    public static int OuterWrapped(int x) => Layers(x, 1, (int)BindingFlags.OptionalParamBinding);
    public static int InnerWrapped(int x) => Layers(x, 0, (int)Direct);
    public static int NeitherWrapped(int x) => Layers(x, 1, (int)(Direct | BindingFlags.OptionalParamBinding));

    public static int Explicit(int x)
    {
        var owner = new Emitter();
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Explicit))!;
        var cause = new ArgumentException("leaf");
        var args = new object[] { cause };
        int flags = 0;
        try { method.Invoke(owner, args); }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is TargetInvocationException inner && !ReferenceEquals(e, inner) &&
                ReferenceEquals(cause, inner.InnerException) && ReferenceEquals(cause, e.GetBaseException())) flags |= 1;
        }
        try { method.Invoke(owner, Direct, null, args, null); }
        catch (TargetInvocationException e)
        {
            if (ReferenceEquals(e.InnerException, cause)) flags |= 2;
        }
        try { method.Invoke(owner, Direct, null, new object[] { null! }, null); }
        catch (TargetInvocationException e)
        {
            if (e.InnerException == null && ReferenceEquals(e.GetBaseException(), e)) flags |= 4;
        }
        return x ^ flags;
    }

    public static int BaseCause(int x)
    {
        var original = new DivideByZeroException();
        var layer = new TargetInvocationException(new InvalidOperationException("middle", original));
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Unwrap))!;
        try { method.Invoke(new Emitter(), Direct, null, new object[] { layer }, null); }
        catch (DivideByZeroException e)
        {
            if (ReferenceEquals(e, original) && ReferenceEquals(e, layer.GetBaseException())) return x ^ 21;
        }
        return -1;
    }

    public static int Generic(int x)
    {
        var owner = new Cell();
        var method = typeof(Cell).GetMethod(nameof(Cell.Rethrow))!;
        var cause = new OverflowException();
        var args = new object[] { cause };
        int flags = 0;
        try { method.Invoke(owner, Direct, null, args, null); }
        catch (TargetInvocationException e)
        {
            if (e.Message == "generic outer" && ReferenceEquals(e.InnerException, cause)) flags |= 1;
        }
        try { method.Invoke(owner, args); }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is TargetInvocationException inner && inner.Message == "generic outer" &&
                ReferenceEquals(e.GetBaseException(), cause)) flags |= 2;
        }
        args[0] = null!;
        return x ^ (flags * 10 + (int)method.Invoke(owner, args)!);
    }

    public static int Immediate(int x)
    {
        var original = new InvalidOperationException("middle", new FormatException());
        var layer = new TargetInvocationException(original);
        var method = typeof(Cell).GetMethod(nameof(Cell.FirstCause))!;
        try { method.Invoke(new Cell(), new object[] { layer }); }
        catch (TargetInvocationException e)
        {
            if (ReferenceEquals(original, e.InnerException) &&
                ReferenceEquals(original.InnerException, e.GetBaseException())) return x ^ 31;
        }
        return -1;
    }

    public static int RejectThenRecover(int x)
    {
        var source = new Emitter();
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Chain))!;
        int flags = 0;
        try { method.Invoke(null, Direct, null, null, null); }
        catch (TargetException) { flags |= 1; }
        try { method.Invoke(source, null); }
        catch (TargetParameterCountException) { flags |= 2; }
        try { method.Invoke(source, new object[] { new FormatException() }); }
        catch (ArgumentException) { flags |= 4; }
        try { method.Invoke(source, new object[] { 1 }); }
        catch (TargetInvocationException e)
        {
            if (e.InnerException is TargetInvocationException) flags |= 8;
        }
        return x ^ (flags * 10 + (int)method.Invoke(source, new object[] { 0 })!);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<object> Stash(object[] args)
    {
        var marker = new object();
        var fault = new InvalidOperationException("held");
        fault.Data["marker"] = marker;
        args[0] = fault;
        return new WeakReference<object>(marker);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Check(WeakReference<object> weak) => weak.TryGetTarget(out _);

    public static int Retention(int x)
    {
        var args = new object[1];
        var weak = Stash(args);
        GC.Collect();
        if (!Check(weak)) return -1;
        args[0] = null!;
        GC.Collect();
        return Check(weak) ? -2 : x ^ 41;
    }

    public static void Main()
    {
        // The native host checks the exact uncaught diagnostics separately.
        int count = 0;
        try { Escapes.DirectCold(0); } catch (FormatException) { ++count; }
        try { Escapes.DirectWarm(0); } catch (FormatException) { ++count; }
        try { Escapes.Wrapped(0); }
        catch (TargetInvocationException e) when (e.InnerException is FormatException) { ++count; }
        try { Escapes.Declared(0); }
        catch (TargetInvocationException e) when (e.Message == "remote outer") { ++count; }
        if (count != 4) throw new InvalidOperationException();
        foreach (var method in typeof(RelayChecks).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("RelayChecks\t" + method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue }) Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}

public static class Escapes
{
    private const BindingFlags Direct = BindingFlags.DoNotWrapExceptions;

    public static int DirectCold(int x)
    {
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Relay))!;
        method.Invoke(new Emitter(), Direct, null, new object[] { new FormatException() }, null);
        return x;
    }

    public static int DirectWarm(int x)
    {
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Relay))!;
        var owner = new Emitter();
        method.Invoke(owner, new object[] { null! });
        method.Invoke(owner, Direct, null, new object[] { new FormatException() }, null);
        return x;
    }

    public static int Wrapped(int x)
    {
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Relay))!;
        method.Invoke(new Emitter(), new object[] { new FormatException() });
        return x;
    }

    public static int Declared(int x)
    {
        var method = typeof(Emitter).GetMethod(nameof(Emitter.Chain))!;
        method.Invoke(new Emitter(), Direct, null, new object[] { 1 }, null);
        return x;
    }
}
