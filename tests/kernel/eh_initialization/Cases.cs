using System;

namespace Steps;

internal static class Marks
{
    internal static int Order;
    internal static int Attempts;
    internal static int Value;
    internal static Exception Saved;
    internal static Exception Cached;

    internal static void Record(int digit)
    {
        Order = checked(Order * 10 + digit);
    }

    internal static int Raise(ref int value)
    {
        try
        {
            value = 1;
            Record(value);
            throw null;
        }
        finally
        {
            GC.Collect();
            Record(value);
            value = 6;
        }
    }
}

internal static class Broken<T>
{
    static Broken()
    {
        Marks.Attempts++;
        Marks.Record(3);
        GC.Collect();
        try
        {
            Marks.Value += (new int[0])[0];
        }
        finally
        {
            Marks.Record(4);
        }
    }

    internal static bool Published() => false;
}

internal static class Reentrant
{
    internal static int State;

    private static bool Inspect(TypeInitializationException ex)
    {
        Marks.Record(State);
        Marks.Saved = ex;
        GC.Collect();
        return ex.InnerException is IndexOutOfRangeException;
    }

    static Reentrant()
    {
        State = 5;
        Marks.Record(1);
        try
        {
            if (Broken<int>.Published())
                State = -1;
        }
        catch (TypeInitializationException error) when (Inspect(error))
        {
            Marks.Record(error == Marks.Saved ? 6 : 0);
            State = 7;
        }
        finally
        {
            Marks.Record(State);
        }
    }

    internal static int Read() => State;
}

public static class Entry
{
    private static bool Reject(ref int value, Exception error)
    {
        Marks.Saved = error;
        value = 2;
        Marks.Record(value);
        try
        {
            return Broken<long>.Published();
        }
        finally
        {
            value = 5;
            Marks.Record(value);
            GC.Collect();
        }
    }

    private static bool Accept(ref int value, Exception error, int input)
    {
        if (error != Marks.Saved || value != 5)
            return false;
        value = 7;
        Marks.Record(value);
        return input > 0;
    }

    public static int FailedFilter(int input)
    {
        int value = 0;
        Marks.Order = 0;
        try
        {
            return Marks.Raise(ref value);
        }
        catch (NullReferenceException first) when (Reject(ref value, first))
        {
            return -1;
        }
        catch (NullReferenceException second) when (Accept(ref value, second, input))
        {
            GC.Collect();
            Marks.Record(second == Marks.Saved ? value : 0);
        }
        catch (NullReferenceException fallback)
        {
            Marks.Record(fallback == Marks.Saved && value == 6 ? 8 : 0);
        }
        return Marks.Order;
    }

    private static bool Remember(TypeInitializationException error, ref int value)
    {
        value = 7;
        GC.Collect();
        if (Marks.Cached == null)
            Marks.Cached = error;
        return error == Marks.Cached && error.InnerException is IndexOutOfRangeException;
    }

    private static int Inside(int input, ref int value)
    {
        try
        {
            Marks.Record(1);
            return Broken<string>.Published() ? input : -1;
        }
        catch (TypeInitializationException error) when (Remember(error, ref value))
        {
            Marks.Record(value);
            try
            {
                if (input < 0)
                    throw null;
            }
            catch (NullReferenceException)
            {
                Marks.Record(2);
            }
            GC.Collect();
            throw;
        }
        finally
        {
            Marks.Record(value);
        }
    }

    private static bool Again(Exception error, ref int value)
    {
        Marks.Record(5);
        value = 6;
        return error == Marks.Cached;
    }

    public static int CachedRethrow(int input)
    {
        int value = 2;
        Marks.Order = 0;
        try
        {
            return Inside(input, ref value);
        }
        catch (TypeInitializationException error) when (Again(error, ref value))
        {
            GC.Collect();
            Marks.Record(value);
            return Marks.Order;
        }
    }

    public static int InInitializer(int input)
    {
        Marks.Order = 0;
        int state = Reentrant.Read();
        Marks.Record(state);
        return checked(Marks.Order * 10 + input);
    }

    private static bool First(ref int value)
    {
        value = 2;
        Marks.Record(value);
        return true;
    }

    private static int Replace(int input, ref int value)
    {
        try
        {
            return Marks.Raise(ref value);
        }
        finally
        {
            Marks.Record(value);
            if (input < 0)
            {
                GC.Collect();
                if (Broken<double>.Published())
                    Marks.Record(0);
            }
        }
    }

    public static int Replacement(int input)
    {
        int value = 0;
        Marks.Order = 0;
        try
        {
            return Replace(input, ref value);
        }
        catch (NullReferenceException) when (First(ref value))
        {
            Marks.Record(7);
        }
        catch (TypeInitializationException error) when (error.InnerException is IndexOutOfRangeException)
        {
            Marks.Record(value);
            Marks.Record(8);
        }
        return Marks.Order;
    }

    private static bool Rebind(ref int branch, ref int alias, int input)
    {
        branch = 2;
        GC.Collect();
        Marks.Record(alias);
        alias = 3;
        Marks.Record(branch);
        if (input < 0)
            throw null;
        return true;
    }

    public static int LocalAlias(int input)
    {
        int value = 0;
        ref int alias = ref value;
        Marks.Order = 0;
        try
        {
            return Marks.Raise(ref alias);
        }
        catch (NullReferenceException) when (Rebind(ref value, ref alias, input))
        {
            Marks.Record(alias);
        }
        catch (NullReferenceException)
        {
            Marks.Record(value + 1);
        }
        return Marks.Order;
    }

    private static bool InnerFilter(ref int value, int input, TypeInitializationException wrapper)
    {
        GC.Collect();
        value = wrapper.InnerException is IndexOutOfRangeException ? 5 : 0;
        Marks.Record(value);
        if (input < 0)
            throw null;
        return input != 0;
    }

    private static bool NestedFilter(ref int value, int input, NullReferenceException original)
    {
        Marks.Saved = original;
        value = 2;
        Marks.Record(value);
        try
        {
            return Broken<byte>.Published();
        }
        catch (TypeInitializationException error) when (InnerFilter(ref value, input, error))
        {
            Marks.Record(value);
            return true;
        }
        finally
        {
            GC.Collect();
            value += 1;
            Marks.Record(value);
        }
    }

    public static int Nested(int input)
    {
        int value = 0;
        Marks.Order = 0;
        try
        {
            return Marks.Raise(ref value);
        }
        catch (NullReferenceException first) when (NestedFilter(ref value, input, first))
        {
            Marks.Record(first == Marks.Saved ? value : 0);
        }
        catch (NullReferenceException prior)
        {
            Marks.Record(prior == Marks.Saved ? value + 1 : 0);
        }
        return Marks.Order;
    }

    private static int SaveResult(int input, ref int value)
    {
        try
        {
            value = 1;
            Marks.Record(value);
            return input + value;
        }
        finally
        {
            try
            {
                if (Broken<short>.Published())
                    Marks.Record(0);
            }
            catch (TypeInitializationException error) when (InnerFilter(ref value, input, error))
            {
                Marks.Record(value);
                value = 6;
            }
            finally
            {
                GC.Collect();
                Marks.Record(value);
            }
        }
    }

    public static int InCleanup(int input)
    {
        int value = 0;
        Marks.Order = 0;
        try
        {
            int result = SaveResult(input, ref value);
            Marks.Record(result);
        }
        catch (TypeInitializationException error) when (error.InnerException is IndexOutOfRangeException)
        {
            Marks.Record(7);
        }
        return Marks.Order;
    }

    private static bool MatchBoth(Exception first, Exception second, ref int value)
    {
        GC.Collect();
        value = first == second ? 0 : 2;
        Marks.Record(value);
        return true;
    }

    public static int DoubleRethrow(int input)
    {
        int value = 0;
        Marks.Order = 0;
        try
        {
            try
            {
                throw null;
            }
            catch (NullReferenceException first)
            {
                Marks.Saved = first;
                Marks.Record(1);
                try
                {
                    try
                    {
                        return (new int[0])[input];
                    }
                    catch (IndexOutOfRangeException second) when (MatchBoth(first, second, ref value))
                    {
                        Marks.Record(value);
                        throw;
                    }
                    finally
                    {
                        Marks.Record(4);
                    }
                }
                catch (IndexOutOfRangeException)
                {
                    Marks.Record(5);
                    GC.Collect();
                }
                throw;
            }
        }
        catch (NullReferenceException original) when (original == Marks.Saved)
        {
            Marks.Record(6);
        }
        return Marks.Order;
    }

    private static bool Lost(Exception original, ref int value)
    {
        Marks.Saved = original;
        Marks.Record(2);
        value = 5;
        return Broken<sbyte>.Published();
    }

    public static int Escape(int input)
    {
        Marks.Order = 0;
        int value = input;
        try
        {
            return Marks.Raise(ref value);
        }
        catch (NullReferenceException first) when (Lost(first, ref value))
        {
            return -1;
        }
        catch (NullReferenceException last)
        {
            GC.Collect();
            Marks.Record(last == Marks.Saved ? value : 0);
            throw;
        }
    }

    public static int CheckEscaped(int input)
    {
        GC.Collect();
        return checked(Marks.Order * 10 + input);
    }

    private ref struct Maybe
    {
        internal ref int Slot;
    }

    private static void WriteOnce(ref int slot, ref int order)
    {
        order = order * 10 + 1;
        try
        {
            GC.Collect();
            if (System.Runtime.CompilerServices.Unsafe.IsNullRef(ref slot))
            {
                // Distinguish this deliberate throw from a null dereference.
                order = order * 10 + 4;
                throw null;
            }
            slot += 3;
            order = order * 10 + 2;
        }
        finally
        {
            GC.Collect();
            order = order * 10 + 3;
        }
    }

    public static int RefOrder(int input)
    {
        int[] data = new int[1];
        data[0] = 7;
        Maybe maybe = default;
        if (input > 0)
            maybe.Slot = ref data[0];
        Marks.Order = 0;
        try
        {
            WriteOnce(ref maybe.Slot, ref Marks.Order);
        }
        catch (NullReferenceException)
        {
            Marks.Record(5);
        }
        GC.Collect();
        return checked(Marks.Order * 100 + data[0]);
    }

    public static int ReadAttempts(int input) => checked(Marks.Attempts * 10 + input);
}
