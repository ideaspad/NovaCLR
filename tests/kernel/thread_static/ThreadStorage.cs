using System;

namespace Nova.Tests;

public static class ThreadStorage
{
    private static int marks;
    [ThreadStatic] private static int reads;

    private static class Initial<T>
    {
        private static int stamp;

        static Initial()
        {
            marks = marks * 10 + 2;
            stamp = 3;
            stamp = Read() + 1;
        }

        internal static int Read() => stamp;
    }

    [System.Runtime.CompilerServices.ModuleInitializer]
    public static void Bootstrap()
    {
        marks = marks * 10 + 1;
        int seen = Initial<int>.Read();
        marks = marks * 10 + seen;
    }

    public static int Order(int unused) => marks * 100 + Initial<int>.Read() * 10 + ++reads;

    private static class Number<T>
    {
        [ThreadStatic] internal static T Local;
        internal static T Shared;
    }

    [ThreadStatic] private static int current;

    private struct Link
    {
        private int prior;
        private int value;
        public void Push(ref object cell, int timeout)
        {
            value = timeout;
            prior = current;
            current = cell == null ? -1 : value;
        }
        public void Pop()
        {
            current = prior;
        }
    }

    private ref struct Lease
    {
        private object cell;
        private Link link;
        public Lease(object owner, int value) : this(owner, value, current) { }
        private Lease(object owner, int value, int previous)
        {
            link = default;
            cell = owner;
            link.Push(ref cell, value + previous);
        }
        public void Dispose()
        {
            if (cell != null)
            {
                link.Pop();
                cell = null;
            }
        }
    }

    [System.Runtime.CompilerServices.SkipLocalsInit]
    public static int Nested(int input)
    {
        int expected = input;
        current = 0;
        Lease outer = new Lease(new object(), input);
        try
        {
            Lease inner = new Lease(new object(), 1);
            try
            {
                GC.Collect();
                if (current != input + 1) return -1;
                input = checked(input + 1);
            }
            catch (OverflowException)
            {
                input = -7;
            }
            finally
            {
                inner.Dispose();
            }
            if (current != expected) return -2;
        }
        finally
        {
            outer.Dispose();
        }
        return current == 0 ? input : -3;
    }

    private static class NativeSlots
    {
        internal static readonly nint Bias;
        [ThreadStatic] internal static nint Local;
        internal static nuint Shared;

        static NativeSlots()
        {
            Bias = IntPtr.Zero;
            Shared = UIntPtr.Zero;
            Bias = (nint)11;
            Local = Bias;
        }
    }

    public static int Native(int value)
    {
        int prior = (int)NativeSlots.Local;
        NativeSlots.Local = (nint)(((long)value << 32) | (uint)value);
        int previous = (int)(NativeSlots.Shared >> 32);
        NativeSlots.Shared = (nuint)((ulong)(uint)value << 32);
        ref nuint alias = ref NativeSlots.Shared;
        GC.Collect();
        alias = (nuint)((ulong)alias | 23UL);
        if ((int)NativeSlots.Shared != 23 || (int)((long)NativeSlots.Local >> 32) != value ||
            (int)(NativeSlots.Shared >> 32) != value)
            return -1;
        return prior + previous * 100 + (int)NativeSlots.Bias;
    }

    private static void SetNative(ref nint slot, int value) => slot = value;

    public static int NativeAddress(int value)
    {
        SetNative(ref NativeSlots.Local, value);
        return (int)NativeSlots.Local;
    }

    public static int Wide(int value)
    {
        Number<long>.Local += (long)value << 32;
        Number<double>.Local += value * 0.125;
        Number<float>.Local = value > 0 ? -0.0f : 0.0f;
        Number<long>.Shared = ((long)value << 32) | 23;
        ref long alias = ref Number<long>.Shared;
        GC.Collect();
        alias += 1L << 32;
        if ((int)Number<long>.Shared != 23 || (int)(Number<long>.Shared >> 32) != value + 1)
            return -1;
        return (int)(Number<long>.Local >> 32) * 100 + value * 10
            + (int)(Number<double>.Local * 8) + (1.0f / Number<float>.Local < 0 ? 1 : 0);
    }

    private static void Assign(ref long target, int value) => target = value;

    public static int ThreadAddress(int value)
    {
        Assign(ref Number<long>.Local, value);
        return (int)Number<long>.Local;
    }

    private static int attempts;
    private static int divisor;

    private static class Attempt<T>
    {
        [ThreadStatic] internal static long Stamp;
        internal static readonly long Result;

        static Attempt()
        {
            Stamp = (long)++attempts << 32;
            Result = (long)(84 / divisor) << 32;
        }
    }

    public static int Retry(int value)
    {
        TypeInitializationException first;
        try { return (int)Attempt<long>.Result; }
        catch (TypeInitializationException error) { first = error; }
        divisor = value;
        GC.Collect();
        try { return (int)Attempt<long>.Result; }
        catch (TypeInitializationException error)
        {
            if (first != error)
                return -1;
        }
        int result = (int)(Attempt<int>.Result >> 32);
        return attempts * 1000 + result * 10 + (int)(Attempt<int>.Stamp >> 32);
    }

    private static class Store<T>
    {
        [ThreadStatic] internal static int Value;
        [ThreadStatic] internal static int[] Saved;
        internal static int Starts;

        static Store()
        {
            ++Starts;
            Value = 10;
        }
    }

    public static int Step(int value)
    {
        Store<int>.Value += value;
        ++Store<byte>.Value;
        return Store<int>.Value * 10000 + Store<byte>.Value * 100
            + Store<int>.Starts * 10 + Store<byte>.Starts;
    }

    public static int Save(int value)
    {
        Store<int>.Saved = new int[] { value };
        GC.Collect();
        return Store<int>.Saved[0];
    }

    public static int Read(int unused)
    {
        GC.Collect();
        if (Store<int>.Saved == null)
            return -1;
        if (Store<byte>.Saved != null)
            return -2;
        return Store<int>.Saved[0];
    }

    public static int Clear(int unused)
    {
        Store<int>.Saved = null;
        GC.Collect();
        return Read(0);
    }
}
