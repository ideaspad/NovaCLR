using System;

public static partial class Cases
{
    private static int Fault(int x) => checked(64 / x + x + 1);

    public static int Nested(int x)
    {
        try
        {
            try { return Fault(x); }
            catch (DivideByZeroException) { return -9; }
        }
        catch (ArithmeticException) { return -10; }
    }

    public static int Ordered(int x)
    {
        try { return Fault(x); }
        catch (OverflowException) { return 78; }
        catch (SystemException) { return 79; }
        catch (Exception) { return 80; }
    }

    public static int CatchAll(int x)
    {
        try { return 16 / x; }
        catch (Exception) { return 123; }
    }

    public static int Null(int x)
    {
        int[] values = null;
        try { return values[x]; }
        catch (IndexOutOfRangeException) { return -1; }
        catch (NullReferenceException) { return 17; }
    }

    public static int Mismatch(int x)
    {
        try { return 64 / x; }
        catch (OverflowException) { return -5; }
    }

    public static int Distinct(int x)
    {
        Exception first;
        try { return 16 / x; }
        catch (Exception error) { first = error; }
        try { return 32 / x; }
        catch (Exception error) { return first == error ? 0 : 1; }
    }

    public static int InHandler(int x)
    {
        try
        {
            try { return checked(x + 1); }
            catch (OverflowException) { return 11 / (x - int.MaxValue); }
        }
        catch (DivideByZeroException) { return 77; }
    }

    public static int Cleanup(int x)
    {
        int trace = 1;
        try
        {
            try
            {
                if (x == 0) goto Done;
                if (x == int.MaxValue) throw null;
            }
            finally { trace = trace * 10 + 2; }
            trace = trace * 10 + 3;
        }
        catch (NullReferenceException) { trace = trace * 10 + 4; }
        finally { trace = trace * 10 + 5; }
    Done:
        return trace;
    }

    public static int Rethrow(int x)
    {
        Exception first = null;
        int trace = 0;
        try
        {
            try { return 64 / x; }
            catch (ArithmeticException error)
            {
                first = error;
                throw;
            }
            finally { trace = trace * 10 + 3; }
        }
        catch (DivideByZeroException error) { return first == error ? trace : -1; }
    }

    public static int CleanupReplace(int x)
    {
        int trace = 1;
        try
        {
            try { throw null; }
            finally
            {
                trace = trace * 10 + 2;
                trace = trace * 10 + 4 / x;
            }
        }
        catch (DivideByZeroException) { return trace * 10 + 3; }
        catch (NullReferenceException) { return trace * 10 + 5; }
    }

    private static void TraceFault(int x, int[] trace)
    {
        try { Fault(x); }
        finally { trace[0] = trace[0] * 10 + 2; }
    }

    public static int CrossCleanup(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try
        {
            try { TraceFault(x, trace); }
            finally { trace[0] = trace[0] * 10 + 3; }
        }
        catch (ArithmeticException) { trace[0] = trace[0] * 10 + 4; }
        return trace[0];
    }

    public static int NestedInCleanup(int x)
    {
        int trace = 1;
        try
        {
            try
            {
                if (x == 0) throw null;
            }
            finally
            {
                trace = trace * 10 + 2;
                try { throw null; }
                catch (NullReferenceException) { trace = trace * 10 + 3; }
                trace = trace * 10 + 4;
            }
        }
        catch (NullReferenceException) { trace = trace * 10 + 5; }
        return trace;
    }

    public static int RethrowAfterCatch(int x)
    {
        Exception first = null;
        int trace = 1;
        try
        {
            try { return 64 / x; }
            catch (Exception error)
            {
                first = error;
                try { throw null; }
                catch (NullReferenceException) { trace = trace * 10 + 2; }
                throw;
            }
        }
        catch (DivideByZeroException error) { return first == error ? trace * 10 + 3 : -1; }
    }

    public static int EscapeRethrow(int x)
    {
        try { return Fault(x); }
        catch (ArithmeticException) { throw; }
    }

    public static int EscapeNull(int x)
    {
        if (x == 0) throw null;
        return x;
    }

    private static int Mark(int[] trace, int digit, int value)
    {
        trace[0] = trace[0] * 10 + digit;
        return value;
    }

    public static int FilterOrder(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try { return Fault(x); }
        catch (DivideByZeroException) when (Mark(trace, 2, x) != 0) { return -1; }
        catch (ArithmeticException) when (Mark(trace, 3, x) == 0) { return trace[0] * 10 + 4; }
        catch (Exception) { return trace[0] * 10 + 5; }
    }

    private static int ThrowingFilter(int[] trace)
    {
        Mark(trace, 2, 0);
        throw null;
    }

    public static int FilterThrows(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try { return Fault(x); }
        catch (ArithmeticException) when (ThrowingFilter(trace) != 0) { return -1; }
        catch (DivideByZeroException) { return trace[0] * 10 + 3; }
        catch (ArithmeticException) { return trace[0] * 10 + 4; }
    }

    public static int FilterLocal(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try
        {
            try { Fault(x); }
            finally { trace[0] = trace[0] * 10 + 2; }
        }
        catch (ArithmeticException) when (Mark(trace, 3, x) == 0) { return trace[0] * 10 + 4; }
        catch (ArithmeticException) { return trace[0] * 10 + 5; }
        return trace[0];
    }

    public static int FilterCross(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try { TraceFault(x, trace); }
        catch (ArithmeticException) when (Mark(trace, 3, x) == 0) { return trace[0] * 10 + 4; }
        catch (ArithmeticException) { return trace[0] * 10 + 5; }
        return trace[0];
    }

    private static void RaiseExisting(Exception error) => throw error;

    public static int ThrowExisting(int x)
    {
        Exception seen = null;
        try
        {
            try { return Fault(x); }
            catch (Exception error)
            {
                seen = error;
                RaiseExisting(error);
                return -1;
            }
        }
        catch (Exception error)
        {
            if (seen != error) return -2;
            return error is DivideByZeroException ? 1 : 2;
        }
    }

    public static int InterfaceHierarchy(int x)
    {
        try { return Fault(x); }
        catch (System.Runtime.AmbiguousImplementationException) { return 11; }
        catch (EntryPointNotFoundException) { return 12; }
        catch (TypeLoadException) { return 13; }
        catch (SystemException) { return 14; }
    }

    public static int ThrowNew(int x)
    {
        try
        {
            if (x == 0) throw new InvalidOperationException();
            if (x == 4) throw new ArgumentOutOfRangeException();
            throw new OverflowException();
        }
        catch (ArgumentException error) when (error is ArgumentOutOfRangeException) { return 31; }
        catch (InvalidOperationException) { return 32; }
        catch (ArithmeticException) { return 33; }
    }

    private static int RecoverInsideFilter(int[] trace, int x)
    {
        try
        {
            Mark(trace, 3, x);
            throw null;
        }
        catch (NullReferenceException) { return Mark(trace, 4, x); }
        finally { Mark(trace, 5, x); }
    }

    public static int FilterRecovery(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try { TraceFault(x, trace); }
        catch (ArithmeticException) when (RecoverInsideFilter(trace, x) == 0)
        {
            return trace[0] * 10 + 6;
        }
        catch (ArithmeticException) { return trace[0] * 10 + 7; }
        return trace[0];
    }

    private static int EscapeInsideFilter(int[] trace)
    {
        try
        {
            Mark(trace, 8, 0);
            throw null;
        }
        finally { Mark(trace, 9, 0); }
    }

    public static int FilterCleanupOrder(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try { TraceFault(x, trace); }
        catch (ArithmeticException) when (EscapeInsideFilter(trace) != 0) { return -1; }
        // The helper's exception must not search the interrupted method's handlers.
        catch (NullReferenceException) when (Mark(trace, 7, x) == 0) { return -2; }
        catch (ArithmeticException) when (Mark(trace, 3, x) == 0) { return trace[0] * 10 + 4; }
        catch (ArithmeticException) { return trace[0] * 10 + 5; }
        return trace[0];
    }

    private static int AppendDigit(ref int state, int digit)
    {
        state = state * 10 + digit;
        return state;
    }

    public static int FilterWritesLocal(int x)
    {
        int state = 1;
        try
        {
            try { Fault(x); }
            finally { state = state * 10 + 5; }
        }
        catch (ArithmeticException) when ((state = state * 10 + 2) == x) { return -1; }
        catch (ArithmeticException) when (AppendDigit(ref state, 3) == 123 && x == 0)
        {
            return state * 10 + 6;
        }
        catch (ArithmeticException) { return state * 10 + 7; }
        return state;
    }

    private static int ThrowLocal(int x)
    {
        if (x == 0) throw new LocalFailures.Leaf();
        if (x == int.MaxValue) throw new OtherFailures.Leaf();
        throw new LocalFailures.Root();
    }

    public static int CustomOrder(int x)
    {
        try { return ThrowLocal(x); }
        catch (LocalFailures.Leaf) { return 21; }
        catch (OtherFailures.Leaf) { return 22; }
        catch (LocalFailures.Root) { return 23; }
        catch (Exception) { return -1; }
    }

    public static int CustomEscape(int x)
    {
        try { return ThrowLocal(x); }
        catch (LocalFailures.Root) { throw; }
    }

    public static int CustomIdentity(int x)
    {
        Exception first = null;
        try
        {
            try { return CustomEscape(x); }
            catch (LocalFailures.Root error)
            {
                first = error;
                throw;
            }
        }
        catch (LocalFailures.Leaf error) { return first == error ? 31 : -1; }
        catch (Exception error) { return first == error ? 32 : -2; }
    }

    public static int CustomFilter(int x)
    {
        try { return ThrowLocal(x); }
        catch (LocalFailures.Root error) when (error is OtherFailures.Leaf) { return 41; }
        catch (Exception error) when (error is LocalFailures.Leaf) { return 42; }
        catch (LocalFailures.Root) { return 43; }
    }

    public static int CustomFramework(int x)
    {
        try
        {
            if (x == 0) throw new LocalFailures.MathFault();
            if (x == int.MaxValue) throw new ArithmeticException();
            throw new LocalFailures.Root();
        }
        catch (DivideByZeroException) { return -1; }
        catch (ArithmeticException error) { return error is LocalFailures.MathFault ? 51 : 52; }
        catch (SystemException) { return -2; }
        catch (Exception) { return 53; }
    }
}

namespace LocalFailures
{
    public class Root : Exception { }
    public sealed class Leaf : Root { }
    public sealed class MathFault : ArithmeticException { }
}

namespace OtherFailures
{
    public sealed class Leaf : LocalFailures.Root { }
}
