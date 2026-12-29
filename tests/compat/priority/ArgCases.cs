using System;

// Exercise only the zero-initialized representation. An actual __arglist
// requires a managed vararg call frame and a different set of tests.
public static class ArgCases
{
    public static int EndTwice(int x)
    {
        ArgIterator iterator = default;
        iterator.End();
        iterator.End();
        return x;
    }

    public static int DefaultHash(int x)
    {
        ArgIterator first = default;
        ArgIterator copy = first;
        int before = first.GetHashCode();
        if (x < 0) first.End();
        return before == first.GetHashCode() && before == copy.GetHashCode() ? x : ~x;
    }

    public static int DefaultEquals(int x)
    {
        ArgIterator iterator = default;
        try { return iterator.Equals(x < 0 ? null : (object)x) ? 1 : 0; }
        catch (NotSupportedException) { return x ^ 31; }
    }

    public static int DefaultRemaining(int x)
    {
        ArgIterator iterator = default;
        if (x > 0) iterator.End();
        try { return iterator.GetRemainingCount(); }
        catch (NotSupportedException) { return x ^ 13; }
    }

    public static int DefaultNext(int x)
    {
        ArgIterator iterator = default;
        try
        {
            iterator.GetNextArg();
            return 0;
        }
        catch (NotSupportedException) { return x ^ 37; }
    }

    public static int DefaultTypedNext(int x)
    {
        ArgIterator iterator = default;
        try
        {
            iterator.GetNextArg(TypedReference.TargetTypeToken(__makeref(x)));
            return 0;
        }
        catch (ArgumentNullException) { return x ^ 41; }
    }

    public static int EmptyHandle(int x)
    {
        try
        {
            var iterator = new ArgIterator(default(RuntimeArgumentHandle));
            iterator.End();
            return 0;
        }
        catch (ArgumentException) { return x ^ 47; }
    }

    public static unsafe int EmptyHandleWithPointer(int x)
    {
        try
        {
            new ArgIterator(default(RuntimeArgumentHandle), null);
            return 0;
        }
        catch (ArgumentException) { return x ^ 53; }
    }
}
