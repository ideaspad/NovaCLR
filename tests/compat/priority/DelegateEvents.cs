#nullable disable
using System;
using System.Reflection;

public static class DelegateEventCases
{
    private sealed class Receiver
    {
        public int Total;
        public int Add(int x) => Total = unchecked(Total + x);
        public int Subtract(int x) => Total = unchecked(Total - x);

        public void Loaded(object sender, AssemblyLoadEventArgs args)
        {
            Total = unchecked(Total * 5 + (sender == this ? 17 : 9)
                + (args.LoadedAssembly == Assembly.GetExecutingAssembly() ? 23 : 0));
        }

        public Assembly Resolve(object sender, ResolveEventArgs args)
        {
            Total = unchecked(Total * 11 + args.Name.Length + (sender == this ? 1 : 0));
            return args.RequestingAssembly;
        }

        public void Unhandled(object sender, UnhandledExceptionEventArgs args)
        {
            Total = unchecked(Total * 13 + (sender == this ? 37 : 0) + (args.IsTerminating ? 41 : 0));
        }
    }

    public static int LoadEvent(int x)
    {
        var receiver = new Receiver { Total = x };
        var handler = new AssemblyLoadEventHandler(receiver.Loaded);
        var args = new AssemblyLoadEventArgs(Assembly.GetExecutingAssembly());
        handler(receiver, args);
        handler(null, args);
        try { handler.BeginInvoke(receiver, args, null, null); }
        catch (PlatformNotSupportedException) { receiver.Total ^= 1; }
        try { handler.EndInvoke(null); }
        catch (PlatformNotSupportedException) { receiver.Total ^= 2; }
        return receiver.Total;
    }

    public static int ResolveEvent(int x)
    {
        var receiver = new Receiver { Total = x };
        var handler = new ResolveEventHandler(receiver.Resolve);
        var assembly = Assembly.GetExecutingAssembly();
        var args = new ResolveEventArgs("fixture", assembly);
        if (handler(receiver, args) != assembly) return 1;
        if (handler(null, new ResolveEventArgs("missing")) != null) return 2;
        try { handler.BeginInvoke(null, args, null, null); }
        catch (PlatformNotSupportedException) { receiver.Total ^= 1; }
        try { handler.EndInvoke(null); }
        catch (PlatformNotSupportedException) { receiver.Total ^= 2; }
        return receiver.Total;
    }

    public static int UnhandledEvent(int x)
    {
        var receiver = new Receiver { Total = x };
        var handler = new UnhandledExceptionEventHandler(receiver.Unhandled);
        var args = new UnhandledExceptionEventArgs(receiver, x < 0);
        handler(receiver, args);
        handler(null, args);
        try { handler.BeginInvoke(null, args, null, null); }
        catch (PlatformNotSupportedException) { receiver.Total ^= 1; }
        try { handler.EndInvoke(null); }
        catch (PlatformNotSupportedException) { receiver.Total ^= 2; }
        return receiver.Total;
    }

    private static int Transform(int x) => unchecked(x * 31 + 7);

    public static int StaticMethod(int x)
    {
        var source = new Func<int, int>(Transform);
        var first = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), source.Method);
        var second = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), source.Method, true);
        return unchecked(first(x) + 3 * second(x));
    }

    public static int InstanceMethod(int x)
    {
        var original = new Receiver();
        var other = new Receiver { Total = 29 };
        var source = new Func<int, int>(original.Add) + new Func<int, int>(original.Subtract);
        var last = source.Method;
        var first = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), other, last);
        var second = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), original, last, false);
        if (first == null || second == null) return 0;
        return unchecked(first(x) + 3 * second(x) + other.Total);
    }

    public static int OpenMethod(int x)
    {
        var receiver = new Receiver { Total = 5 };
        var source = new Func<int, int>(receiver.Add);
        var open = (Func<Receiver, int, int>)Delegate.CreateDelegate(typeof(Func<Receiver, int, int>), source.Method);
        return open(new Receiver { Total = x }, 41) ^ receiver.Total;
    }

    public static int WrongMethod(int x)
    {
        var source = new Func<int, int>(Transform);
        int flags = Delegate.CreateDelegate(typeof(Predicate<int>), source.Method, false) == null ? 1 : 0;
        try { Delegate.CreateDelegate(typeof(Predicate<int>), source.Method, true); }
        catch (ArgumentException) { flags |= 2; }
        try { Delegate.CreateDelegate(typeof(Predicate<int>), (MethodInfo)null, false); }
        catch (ArgumentNullException) { flags |= 4; }
        return x ^ flags;
    }
}
