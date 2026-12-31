namespace Nova.Tests;

using System;
using System.Runtime.CompilerServices;

public static class ExplicitInitialization
{
    public static int Count;
    public class First
    {
        static First() => Count += 10;
    }

    public class BeforeFieldInit
    {
        public static int Value = Increment();
        private static int Increment() => ++Count;
    }

    public class Fails
    {
        static Fails()
        {
            ++Count;
            throw null;
        }
    }

    public static int Run(int arg)
    {
        RuntimeHelpers.RunClassConstructor(typeof(First).TypeHandle);
        RuntimeHelpers.RunClassConstructor(typeof(BeforeFieldInit).TypeHandle);
        RuntimeHelpers.RunClassConstructor(typeof(First).TypeHandle);
        return Count + arg;
    }

    public static int Retry(int arg)
    {
        try
        {
            RuntimeHelpers.RunClassConstructor(typeof(Fails).TypeHandle);
        }
        catch (TypeInitializationException)
        {
            return Count + arg;
        }
        return -1;
    }

    public static int DefaultHandle(int arg)
    {
        RuntimeHelpers.RunClassConstructor(default);
        return arg;
    }

    public static int Split(int arg)
    {
        var handle = arg == 0 ? typeof(First).TypeHandle : typeof(BeforeFieldInit).TypeHandle;
        RuntimeHelpers.RunClassConstructor(handle);
        return arg;
    }
}
