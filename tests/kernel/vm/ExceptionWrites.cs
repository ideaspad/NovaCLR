using System;

namespace Nova.Tests;

public static class ExceptionWrites
{
    private sealed class Node
    {
        public int Number;
    }

    private struct Pair
    {
        public Node First;
        public Node Second;
    }

    private static int trace;
    private static Exception seen;

    private static int Write(ref Pair pair, int index)
    {
        try
        {
            pair.First = new Node { Number = 1 };
            return (new int[1])[index];
        }
        finally
        {
            GC.Collect();
            trace = trace * 10 + pair.Second.Number;
            pair.First = new Node { Number = 5 };
        }
    }

    private static bool Inspect(ref Pair pair, Exception error, int mode)
    {
        trace = pair.First.Number * 10 + pair.Second.Number;
        seen = error;
        pair.Second = new Node { Number = 4 };
        try
        {
            if (mode < 0)
                Read(-1);
            return mode > 0;
        }
        finally
        {
            GC.Collect();
            trace = trace * 10 + 3;
        }
    }

    public static int Partial(int mode)
    {
        Pair pair = default;
        pair.Second = new Node { Number = 2 };
        seen = null;
        trace = 0;
        try
        {
            return Write(ref pair, 1);
        }
        catch (IndexOutOfRangeException error) when (Inspect(ref pair, error, mode))
        {
            GC.Collect();
            return seen == error ? trace * 100 + pair.First.Number * 10 + 6 : -1;
        }
        catch (IndexOutOfRangeException error)
        {
            GC.Collect();
            return seen == error ? trace * 100 + pair.First.Number * 10 + 7 : -1;
        }
    }

    private static int Read(int index) => (new int[1])[index];

    public static int Rethrow(int index)
    {
        try
        {
            return Read(index);
        }
        catch (IndexOutOfRangeException error)
        {
            seen = error;
            try
            {
                return checked(index + int.MaxValue);
            }
            catch (OverflowException)
            {
                GC.Collect();
            }
            throw;
        }
    }

    public static int Same(int index)
    {
        try
        {
            return Rethrow(index);
        }
        catch (IndexOutOfRangeException error)
        {
            return seen == error ? 1 : 0;
        }
    }

    private static int Replace(int depth)
    {
        if (depth <= 0)
            return Read(-1);
        try
        {
            return Replace(depth - 1);
        }
        finally
        {
            ++trace;
            Read(depth);
        }
    }

    public static int Cascade(int depth)
    {
        trace = 0;
        try
        {
            return Replace(depth);
        }
        catch (IndexOutOfRangeException)
        {
            return trace;
        }
    }

    private static int Cleanup(int index)
    {
        try
        {
            return Read(index);
        }
        finally
        {
            try
            {
                Read(-1);
            }
            catch (IndexOutOfRangeException)
            {
                GC.Collect();
                trace = trace * 10 + 4;
            }
        }
    }

    public static int Nested(int index)
    {
        trace = 0;
        try
        {
            Cleanup(index);
        }
        catch (IndexOutOfRangeException) when (Observe())
        {
            trace = trace * 10 + 5;
        }
        return trace;
    }

    private struct Cursor : IDisposable
    {
        private int index;

        public Cursor GetEnumerator() => this;
        public bool MoveNext() => ++index <= 2;
        public int Current => index;
        public void Dispose() => trace = trace * 10 + 4;
    }

    private static bool Observe()
    {
        trace = trace * 10 + 3;
        GC.Collect();
        return true;
    }

    public static int Iterate(int failAt)
    {
        trace = 0;
        try
        {
            foreach (int i in new Cursor())
            {
                trace = trace * 10 + i;
                if (i == failAt)
                    Read(i);
            }
        }
        catch (IndexOutOfRangeException) when (Observe())
        {
            trace = trace * 10 + 5;
        }
        return trace;
    }

    public static int Range(int start)
    {
        int[] values = { 1, 2 };
        try
        {
            Array.Fill(values, 7, start, 1);
            return values[0] * 10 + values[1];
        }
        catch (ArgumentOutOfRangeException)
        {
            return -(values[0] * 10 + values[1]);
        }
    }

    // DESIGN-018 G3. The filter writes its caller's local while a callee
    // using that reference is suspended. An exception escaping the filter
    // rejects the clause. A later exception escaping the cleanup replaces it.
    private static bool Change(ref Node current, int mode)
    {
        trace = trace * 10 + 2;
        try
        {
            current = new Node { Number = 9 };
            return checked(mode + int.MaxValue) == 0;
        }
        catch (OverflowException) when (mode != 1)
        {
            trace = trace * 10 + 3;
            return true;
        }
        finally
        {
            GC.Collect();
            trace = trace * 10 + 4;
        }
    }

    private static void Finish(Node current, int saved, int mode)
    {
        trace = trace * 10 + 5;
        if (current.Number != 9 || saved != 37)
        {
            trace = -1000;
            return;
        }
        if (mode == 3 || mode == 4)
        {
            try { throw null; }
            catch (NullReferenceException) when (mode == 3)
            {
                trace = trace * 10 + 6;
            }
        }
    }

    private static int Lower(ref Node current, int mode)
    {
#if DYNAMIC_BLOCK
        Span<int> saved = stackalloc int[mode + 1];
        saved[mode] = 37;
#else
        var saved = new Node { Number = 37 };
#endif
        try { return Read(-1); }
        finally
        {
            GC.Collect();
#if DYNAMIC_BLOCK
            Finish(current, saved[mode], mode);
#else
            Finish(current, saved.Number, mode);
#endif
        }
    }

    public static int Suspended(int mode)
    {
        trace = 1;
        var current = new Node { Number = 1 };
        var backup = new Node { Number = 8 };
        try { return Lower(ref current, mode); }
        catch (IndexOutOfRangeException) when (Change(ref current, mode))
        {
            return trace * 10 + 7;
        }
        catch (IndexOutOfRangeException)
        {
            return trace * 10 + backup.Number;
        }
        catch (NullReferenceException)
        {
            return trace * 10 + 9;
        }
    }
}
