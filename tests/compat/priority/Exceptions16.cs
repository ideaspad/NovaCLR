#nullable disable
#pragma warning disable SYSLIB0011, SYSLIB0050 // Exercise the unsupported event accessors without invoking BinaryFormatter.
using System;
using System.Runtime.ExceptionServices;

public static class ExceptionHandlingCases
{
    private static int Hash(string text)
    {
        int value = 17;
        for (int i = 0; i < text.Length; i++) value = unchecked(value * 31 + text[i]);
        return value;
    }

    private sealed class LocalException : Exception
    {
        public void Subscribe() => SerializeObjectState += null;
        public void Unsubscribe() => SerializeObjectState -= null;
        private static void Receive(object sender, System.Runtime.Serialization.SafeSerializationEventArgs args)
            => throw new InvalidOperationException("The unsupported event must not invoke its listener.");

        public void Listener(int x)
        {
            var callback = new EventHandler<System.Runtime.Serialization.SafeSerializationEventArgs>(Receive);
            if (x < 0) SerializeObjectState -= callback;
            else SerializeObjectState += callback;
        }
    }

    public static int SerializationEvent(int x)
    {
        var error = new LocalException();
        try
        {
            if (x < 0) error.Unsubscribe();
            else error.Subscribe();
        }
        catch (PlatformNotSupportedException unsupported)
        {
            return Hash(unsupported.Message) ^ unsupported.HResult;
        }
        return -1;
    }

    public static int SerializationListener(int x)
    {
        try { new LocalException().Listener(x); }
        catch (PlatformNotSupportedException unsupported)
        {
            return Hash(unsupported.Message) ^ unsupported.HResult;
        }
        return -1;
    }

    private static int trace;
    private static void Failing(object sender, UnhandledExceptionEventArgs args)
    {
        trace = trace * 10 + 1;
        throw new InvalidOperationException("listener");
    }

    private static void Inspect(object sender, UnhandledExceptionEventArgs args)
    {
        if (sender != null || !args.IsTerminating) trace = -100;
        else trace = unchecked(trace * 10 + (int)args.ExceptionObject);
    }

    public static int RaiseEvent(int x)
    {
        var domain = AppDomain.CurrentDomain;
        var first = new UnhandledExceptionEventHandler(Failing);
        var second = new UnhandledExceptionEventHandler(Inspect);
        trace = 0;
        domain.UnhandledException += first;
        domain.UnhandledException += second;
        try { ExceptionHandling.RaiseAppDomainUnhandledExceptionEvent(x); }
        finally
        {
            domain.UnhandledException -= second;
            domain.UnhandledException -= first;
        }
        ExceptionHandling.RaiseAppDomainUnhandledExceptionEvent(x);
        return trace;
    }

    public static int NullArgument(int x)
    {
        try
        {
            if (x < 0) ExceptionHandling.RaiseAppDomainUnhandledExceptionEvent(null);
            else ExceptionHandling.SetUnhandledExceptionHandler(null);
        }
        catch (ArgumentNullException error) { return Hash(error.ParamName); }
        return -1;
    }

    // Register a passive callback, leaving process exception handling unchanged.
    private static bool Decline(Exception error) => false;

    public static int RegisterOnce(int x)
    {
        var handler = new Func<Exception, bool>(Decline);
        int count = 0;
        try
        {
            ExceptionHandling.SetUnhandledExceptionHandler(handler);
            ++count;
            ExceptionHandling.SetUnhandledExceptionHandler(handler);
        }
        catch (InvalidOperationException error)
        {
            return Hash(error.Message) ^ count ^ x;
        }
        return -1;
    }
}
