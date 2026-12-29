using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public sealed class ReverseBiasComparer : IComparer<int>
{
    private readonly int _bias;
    public int Calls;

    public ReverseBiasComparer(int bias)
    {
        _bias = bias;
    }

    public int Compare(int x, int y)
    {
        Calls++;
        if (Calls == 3)
        {
            GC.Collect();
        }
        int a = x ^ _bias;
        int b = y ^ _bias;
        if (a > b) return -1;
        if (a < b) return 1;
        return 0;
    }
}

public sealed class ThrowingComparer : IComparer<int>
{
    public int Compare(int x, int y)
    {
        if (x == 999 || y == 999)
            throw new InvalidOperationException("cmp-boom");
        return x.CompareTo(y);
    }
}

public static class Entry
{
    private static int Mix(int h, int v) => unchecked(h * 31 + v);

    private static PriorityQueue<int, int> PassThrough(PriorityQueue<int, int> q, int elem, int prio)
    {
        q.Enqueue(elem, prio);
        return q;
    }

    public static int IntIntHeapAndSizing(int x)
    {
        int h = 17;
        int seed = x & 0x7fff;

        var q = new PriorityQueue<int, int>();
        h = Mix(h, q.Count);
        h = Mix(h, q.Capacity);
        h = Mix(h, q.UnorderedItems.Count);
        h = Mix(h, q.Comparer == Comparer<int>.Default ? 1 : 0);
        h = Mix(h, q.Comparer.Compare(5, 10));
        h = Mix(h, q.Comparer.Compare(10, 5));
        h = Mix(h, q.Comparer.Compare(7, 7));

        // 4-ary heap multi-level sift-up/sift-down + Grow (0->4->8->16->32)
        int[] prios = new int[] {
            50, -10, 20, 5, 100, 0, -100, 15, 15, 3,
            int.MaxValue, int.MinValue, 42, -1, 7, 8, 9, 1, 2, 4,
            -50, 25, 30, -5, 12
        };
        for (int i = 0; i < prios.Length; i++)
        {
            int p = prios[i];
            if (p != int.MinValue && p != int.MaxValue) p += (seed % 7) - 3;
            q.Enqueue(i + 100, p);
        }
        h = Mix(h, q.Count);
        h = Mix(h, q.Capacity);
        h = Mix(h, q.UnorderedItems.Count);

        int prevPrio = int.MinValue;
        bool first = true;
        int popped = 0;
        while (q.TryPeek(out int pe, out int pp))
        {
            int pk = q.Peek();
            if (pk != pe) return -1001;
            if (!q.TryDequeue(out int de, out int dp)) return -1002;
            if (de != pe || dp != pp) return -1003;
            if (!first && dp < prevPrio) return -1004;
            prevPrio = dp;
            first = false;
            popped++;
            h = Mix(h, dp ^ (de & 31));
        }
        h = Mix(h, popped);
        h = Mix(h, q.Count);

        // Exact 90% TrimExcess boundary + EnsureCapacity + Clear
        var q2 = new PriorityQueue<int, int>(10);
        h = Mix(h, q2.Capacity);
        for (int i = 0; i < 9; i++) q2.Enqueue(i, 9 - i);
        q2.TrimExcess(); // 9 < (int)(10 * 0.9) = 9 is false => stays 10
        h = Mix(h, q2.Capacity);
        int top = q2.Dequeue(); // now Count == 8 < 9 => shrinks to 8
        h = Mix(h, top);
        q2.TrimExcess();
        h = Mix(h, q2.Capacity);
        int capAfterEnsure = q2.EnsureCapacity(5); // <= 8 => stays 8
        h = Mix(h, capAfterEnsure);
        int capAfterGrow = q2.EnsureCapacity(20); // > 8 => grows to >= 20
        h = Mix(h, capAfterGrow);
        h = Mix(h, q2.Capacity);
        q2.Clear();
        h = Mix(h, q2.Count);
        q2.TrimExcess(); // 0 < (int)(cap * 0.9) => shrinks to 0
        h = Mix(h, q2.Capacity);

        return h;
    }

    public static int LongDoubleAndReplace(int x)
    {
        int h = 23;
        long baseVal = (long)x * 1000L;

        var q = new PriorityQueue<long, double>(4);
        h = Mix(h, q.Capacity);

        // EnqueueDequeue on empty returns element immediately without modifying queue
        long edEmpty = q.EnqueueDequeue(baseVal + 77L, 5.5);
        h = Mix(h, (int)(edEmpty - baseVal));
        h = Mix(h, q.Count);

        q.Enqueue(baseVal + 1L, 3.5);
        q.Enqueue(baseVal + 2L, -0.0);
        q.Enqueue(baseVal + 3L, double.PositiveInfinity);
        q.Enqueue(baseVal + 4L, double.NegativeInfinity);
        q.Enqueue(baseVal + 5L, double.NaN);
        q.Enqueue(baseVal + 6L, 1.25);
        q.Enqueue(baseVal + 7L, -2.5);
        h = Mix(h, q.Count);
        h = Mix(h, q.Capacity);

        // NaN compares less than everything in Double.CompareTo!
        long p0 = q.Peek();
        h = Mix(h, (int)(p0 - baseVal));

        // EnqueueDequeue with priority > root replaces root and sifts down
        long edReplace = q.EnqueueDequeue(baseVal + 8L, 2.0);
        h = Mix(h, (int)(edReplace - baseVal));

        // EnqueueDequeue with priority <= root returns itself without sifting
        long edKeep = q.EnqueueDequeue(baseVal + 9L, double.NegativeInfinity);
        h = Mix(h, (int)(edKeep - baseVal));

        // DequeueEnqueue staying at root (new prio <= old root)
        long deRoot = q.DequeueEnqueue(baseVal + 10L, double.NegativeInfinity);
        h = Mix(h, (int)(deRoot - baseVal));

        // DequeueEnqueue sifting down (new prio > old root)
        long deSift = q.DequeueEnqueue(baseVal + 11L, 10.0);
        h = Mix(h, (int)(deSift - baseVal));

        while (q.TryDequeue(out long elem, out double prio))
        {
            int ptag = double.IsNaN(prio) ? 999
                     : double.IsNegativeInfinity(prio) ? -888
                     : double.IsPositiveInfinity(prio) ? 888
                     : (int)(prio * 4.0);
            h = Mix(h, (int)(elem - baseVal));
            h = Mix(h, ptag);
        }

        // Empty TryDequeue overwrites pre-populated out slots with default
        long outE = 12345L;
        double outP = 9.5;
        bool ok = q.TryDequeue(out outE, out outP);
        h = Mix(h, ok ? 1 : 0);
        h = Mix(h, outE == 0L ? 1 : 0);
        h = Mix(h, outP == 0.0 ? 1 : 0);

        return h;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference EnqueueDynamic(PriorityQueue<string, int> q, string prefix, int tag, int prio)
    {
        string s = string.Concat(prefix, "-", tag.ToString());
        q.Enqueue(s, prio);
        return new WeakReference(s);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int DequeueLengthOnly(PriorityQueue<string, int> q)
    {
        string s = q.Dequeue();
        return s == null ? -1 : s.Length;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int TryDequeueLengthOnly(PriorityQueue<string, int> q, out int prio)
    {
        bool ok = q.TryDequeue(out string s, out prio);
        return ok ? (s == null ? -1 : s.Length) : -2;
    }

    public static int StringPayloadAndGc(int x)
    {
        int h = 31;
        var q = new PriorityQueue<string, int>();

        var w1 = EnqueueDynamic(q, "first-item", x, 10);
        var w2 = EnqueueDynamic(q, "second-item", x, 5);
        var w3 = EnqueueDynamic(q, "third-item", x, 20);
        var w4 = EnqueueDynamic(q, "fourth-item", x, 15);
        var w5 = EnqueueDynamic(q, "fifth-item", x, 1);

        // All 5 items must remain rooted across GC.Collect() (including after Grow 0->4->8)
        GC.Collect();
        h = Mix(h, w1.IsAlive ? 1 : 0);
        h = Mix(h, w2.IsAlive ? 1 : 0);
        h = Mix(h, w3.IsAlive ? 1 : 0);
        h = Mix(h, w4.IsAlive ? 1 : 0);
        h = Mix(h, w5.IsAlive ? 1 : 0);

        // Dequeue w5 (prio 1) -> RemoveRootNode clears tail slot via initobj!
        int len5 = DequeueLengthOnly(q);
        h = Mix(h, len5);
        GC.Collect();
        h = Mix(h, w5.IsAlive ? 1 : 0); // MUST be 0 (collected!)
        h = Mix(h, w2.IsAlive ? 1 : 0); // MUST be 1 (still queued!)
        h = Mix(h, w1.IsAlive ? 1 : 0); // MUST be 1

        // TryDequeue w2 (prio 5) -> cleared and collected!
        int len2 = TryDequeueLengthOnly(q, out int p2);
        h = Mix(h, len2);
        h = Mix(h, p2);
        GC.Collect();
        h = Mix(h, w2.IsAlive ? 1 : 0); // MUST be 0 (collected!)
        h = Mix(h, w1.IsAlive ? 1 : 0); // MUST be 1
        h = Mix(h, w3.IsAlive ? 1 : 0); // MUST be 1
        h = Mix(h, w4.IsAlive ? 1 : 0); // MUST be 1

        // Clear() calls CoreLib Array.Clear -> ALL remaining strings collected!
        q.Clear();
        GC.Collect();
        h = Mix(h, w1.IsAlive ? 1 : 0); // MUST be 0
        h = Mix(h, w3.IsAlive ? 1 : 0); // MUST be 0
        h = Mix(h, w4.IsAlive ? 1 : 0); // MUST be 0
        h = Mix(h, q.Count);

        // Null string element + empty TryPeek clearing pre-populated out vars
        q.Enqueue(null, 42);
        bool pkOk = q.TryPeek(out string pkStr, out int pkPrio);
        h = Mix(h, pkOk ? 1 : 0);
        h = Mix(h, pkStr == null ? 1 : 0);
        h = Mix(h, pkPrio);
        h = Mix(h, q.Dequeue() == null ? 1 : 0);

        string outS = "sentinel";
        int outP = 777;
        bool emptyPk = q.TryPeek(out outS, out outP);
        h = Mix(h, emptyPk ? 1 : 0);
        h = Mix(h, outS == null ? 1 : 0);
        h = Mix(h, outP);

        return h;
    }

    public static int CustomComparersAndCallbacks(int x)
    {
        int h = 41;
        int bias = x & 7;

        // 1. Explicit Comparer<int>.Default normalized to fast-path
        var qDef = new PriorityQueue<int, int>(Comparer<int>.Default);
        h = Mix(h, qDef.Comparer == Comparer<int>.Default ? 1 : 0);
        qDef.Enqueue(1, 30);
        qDef.Enqueue(2, 10);
        qDef.Enqueue(3, 20);
        h = Mix(h, qDef.Dequeue());
        h = Mix(h, qDef.Dequeue());

        // 2. Comparer<int>.Create(Comparison<int>) max-heap with closure
        int calls = 0;
        var cmpDel = Comparer<int>.Create((int a, int b) => {
            calls++;
            return b.CompareTo(a);
        });
        var qMax = new PriorityQueue<int, int>(cmpDel);
        h = Mix(h, object.ReferenceEquals(qMax.Comparer, cmpDel) ? 1 : 0);
        qMax.Enqueue(10, 5);
        qMax.Enqueue(20, 50);
        qMax.Enqueue(30, 15);
        qMax.Enqueue(40, 100);
        qMax.Enqueue(50, 25);
        GC.Collect(); // closure delegate stays rooted inside PriorityQueue!
        h = Mix(h, qMax.EnqueueDequeue(60, 40)); // 40 < 100 (worse in max-heap) => pops 40 (prio 100)
        h = Mix(h, qMax.DequeueEnqueue(70, 80)); // pops 20 (prio 50), keeps 70 (prio 80) at root
        while (qMax.Count > 0) h = Mix(h, qMax.Dequeue());
        h = Mix(h, calls > 0 ? 1 : 0);

        // 3. Custom IComparer<int> class triggering GC.Collect() mid-Enqueue!
        var rev = new ReverseBiasComparer(bias);
        var qObj = new PriorityQueue<string, int>(8, rev);
        h = Mix(h, object.ReferenceEquals(qObj.Comparer, rev) ? 1 : 0);
        qObj.Enqueue("p1-" + bias, 1);
        qObj.Enqueue("p2-" + bias, 2);
        qObj.Enqueue("p3-" + bias, 3);
        qObj.Enqueue("p4-" + bias, 4);
        qObj.Enqueue("p5-" + bias, 5);
        qObj.Enqueue("p6-" + bias, 6);
        h = Mix(h, qObj.Dequeue().Length);
        h = Mix(h, qObj.EnqueueDequeue("p7-" + bias, 0).Length);
        while (qObj.Count > 0)
        {
            string s = qObj.Dequeue();
            h = Mix(h, s[1] - '0');
        }
        h = Mix(h, rev.Calls > 0 ? 1 : 0);

        // 4. Reference-type TPriority (string): default comparer + StringComparer.OrdinalIgnoreCase
        var qStrOrd = new PriorityQueue<int, string>(StringComparer.OrdinalIgnoreCase);
        h = Mix(h, object.ReferenceEquals(qStrOrd.Comparer, StringComparer.OrdinalIgnoreCase) ? 1 : 0);
        qStrOrd.Enqueue(1, "charlie");
        qStrOrd.Enqueue(2, "ALPHA");
        qStrOrd.Enqueue(3, "bravo");
        qStrOrd.Enqueue(4, null);
        while (qStrOrd.Count > 0) h = Mix(h, qStrOrd.Dequeue());

        var qStrDef = new PriorityQueue<int, string>();
        qStrDef.Enqueue(11, "gamma");
        qStrDef.Enqueue(22, "alpha");
        qStrDef.Enqueue(33, "beta");
        qStrDef.Enqueue(44, null);
        while (qStrDef.Count > 0) h = Mix(h, qStrDef.Dequeue());

        return h;
    }

    public static int ExceptionsAndEdgeCases(int x)
    {
        int h = 53;

        // 1. Negative capacity in .ctor(int)
        try
        {
            _ = new PriorityQueue<int, int>(-1);
            return -2001;
        }
        catch (ArgumentOutOfRangeException ex)
        {
            h = Mix(h, ex.ParamName == "initialCapacity" ? 1 : 0);
            h = Mix(h, ex.Message.Contains("initialCapacity") ? 1 : 0);
            h = Mix(h, ex.Message.Contains("-1") ? 1 : 0);
        }

        // 2. Negative capacity in .ctor(int, IComparer)
        try
        {
            _ = new PriorityQueue<int, int>(-2, Comparer<int>.Default);
            return -2002;
        }
        catch (ArgumentOutOfRangeException ex)
        {
            h = Mix(h, ex.ParamName == "initialCapacity" ? 1 : 0);
        }

        // 3. Negative capacity in EnsureCapacity(int)
        var q = new PriorityQueue<int, int>();
        try
        {
            q.EnsureCapacity(-3);
            return -2003;
        }
        catch (ArgumentOutOfRangeException ex)
        {
            h = Mix(h, ex.ParamName == "capacity" ? 1 : 0);
            h = Mix(h, ex.Message.Contains("capacity") ? 1 : 0);
        }

        // 4. Empty Peek / Dequeue / DequeueEnqueue => InvalidOperationException ("The queue is empty.")
        try
        {
            _ = q.Peek();
            return -2004;
        }
        catch (InvalidOperationException ex)
        {
            h = Mix(h, ex.Message == "The queue is empty." ? 1 : 0);
        }

        try
        {
            _ = q.Dequeue();
            return -2005;
        }
        catch (InvalidOperationException ex)
        {
            h = Mix(h, ex.Message == "The queue is empty." ? 1 : 0);
        }

        try
        {
            _ = q.DequeueEnqueue(1, 2);
            return -2006;
        }
        catch (InvalidOperationException ex)
        {
            h = Mix(h, ex.Message == "The queue is empty." ? 1 : 0);
        }

        // 5. Null receiver => NullReferenceException
        PriorityQueue<int, int> nullQ = null;
        try
        {
            _ = nullQ.Count;
            return -2007;
        }
        catch (NullReferenceException)
        {
            h = Mix(h, 1);
        }

        try
        {
            nullQ.Enqueue(1, 2);
            return -2008;
        }
        catch (NullReferenceException)
        {
            h = Mix(h, 1);
        }

        // 6. Custom comparer exception unwind
        var qThrow = new PriorityQueue<int, int>(new ThrowingComparer());
        qThrow.Enqueue(1, 10);
        try
        {
            qThrow.Enqueue(2, 999);
            return -2009;
        }
        catch (InvalidOperationException ex)
        {
            h = Mix(h, ex.Message == "cmp-boom" ? 1 : 0);
        }

        // 7. Helper parameter/return + ReferenceEquals
        var qSame = PassThrough(q, x, 5);
        h = Mix(h, object.ReferenceEquals(q, qSame) ? 1 : 0);
        h = Mix(h, object.ReferenceEquals(q, qThrow) ? 1 : 0);
        h = Mix(h, q.Dequeue() == x ? 1 : 0);

        return h;
    }

    public static int Control(int x)
    {
        return unchecked(x * 3 + 7);
    }
}
