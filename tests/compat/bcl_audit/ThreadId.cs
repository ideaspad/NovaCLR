using System;
using System.Threading;

#pragma warning disable CS0618 // Exercise the obsolete AppDomain wrapper.
public static class Entry
{
    public static int Direct(int x) => Environment.CurrentManagedThreadId > 0 ? x : ~x;
    public static int Wrapped(int x) => AppDomain.GetCurrentThreadId() > 0 ? x : ~x;
    public static int Match(int x)
    {
        int id = Environment.CurrentManagedThreadId;
        return id == AppDomain.GetCurrentThreadId() && id == Thread.CurrentThread.ManagedThreadId
            && id == Environment.CurrentManagedThreadId ? x : ~x;
    }

    public static int Nested(int x) => Match(Wrapped(x));
    public static int ObjectId(int x) => Thread.CurrentThread.ManagedThreadId > 0 ? x : ~x;
    public static int Twice(int x)
    {
        Thread first = Thread.CurrentThread;
        GC.Collect();
        Thread second = Thread.CurrentThread;
        return ReferenceEquals(first, second) && first.IsAlive ? x : ~x;
    }

    public static int Alive(int x) => Thread.CurrentThread.IsAlive ? x : ~x;
    public static int NullAlive(int x)
    {
        Thread value = null;
        try { return value.IsAlive ? ~x : x + 1; }
        catch (NullReferenceException) { return x; }
    }

    public static int NullAccess(int x)
    {
        Thread value = null;
        try { return value.ManagedThreadId; }
        catch (NullReferenceException) { return x; }
    }

    private static Thread saved;
    public static int Captured(int publish)
    {
        if (publish != 0) saved = Thread.CurrentThread;
        GC.Collect();
        return saved.ManagedThreadId;
    }

    public static int SavedState(int x)
    {
        GC.Collect();
        return (ReferenceEquals(Thread.CurrentThread, saved) ? 2 : 0) + (saved.IsAlive ? 1 : 0);
    }

    public static int Read(int x) => AppDomain.GetCurrentThreadId();
    public static int Identity(int x) => Environment.CurrentManagedThreadId;

    public static void Main()
    {
        int owner = Captured(1);
        if (SavedState(0) != 3) throw new Exception("Owner identity");
        int worker = 0;
        bool valid = false;
        var thread = new Thread(() =>
        {
            valid = Captured(0) == owner && SavedState(0) == 1;
            worker = Captured(1);
            valid &= SavedState(0) == 3 && Twice(1) == 1 && worker != owner && worker > 0 && Read(0) == worker && Identity(0) == worker;
        });
        thread.Start();
        thread.Join();
        if (!valid || SavedState(0) != 0 || Captured(0) != worker || Read(0) != owner || Identity(0) != owner || owner <= 0)
            throw new Exception("Invalid execution or captured thread identity");

        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (Func<int, int> test in new Func<int, int>[] { Direct, Wrapped, Match, Nested, ObjectId, Twice, Alive, NullAlive, NullAccess })
        {
            int[] results = Array.ConvertAll(values, value => test(value));
            Console.WriteLine("Entry\t" + test.Method.Name + "\t" + string.Join("\t", results));
        }
    }
}
