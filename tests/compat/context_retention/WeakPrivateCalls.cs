using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class WeakPrivateCalls
{
    private const string Worker = "Worker, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";
    private delegate int Step(int value);
    private delegate int OpenStep(Holder receiver, int value);

    private static Type Read(AssemblyLoadContext owner, string file)
    {
        var source = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(source);
        source.Close();
        return image.GetType("Tools.Entry", true)!;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Func<int, int> Take(string file, bool release, string name)
    {
        var owner = new AssemblyLoadContext("lease", true);
        var call = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), Read(owner, file), name);
        if (release) owner.Unload();
        return call;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Step Named()
    {
        var owner = new AssemblyLoadContext("lease", true);
        var call = (Step)Delegate.CreateDelegate(typeof(Step), Read(owner, "Other.dll"), "Next");
        owner.Unload();
        return call;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Outstanding()
    {
        int count = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == Worker) ++count;
        return count;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Outstanding();
    }

    // Never measure the death of a delegate on the frame that created or read it.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Release(bool unload) => new WeakReference(Take("Initial.dll", unload, "Next"));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Fresh(int x, WeakReference stale)
    {
        var current = Take("Other.dll", true, "Next");
        return Drain() == 1 && !stale.IsAlive && stale.Target == null && current(x) == (x ^ 74);
    }

    private static int WithoutOwner(int x, bool unload)
    {
        var stale = Release(unload);
        int flags = Drain() == 0 ? 1 : 0;
        if (!stale.IsAlive && stale.Target == null) flags |= 2;
        if (Fresh(x, stale)) flags |= 4;
        if (Drain() == 0 && !stale.IsAlive) flags |= 8;
        return x ^ flags;
    }

    public static int Orphan(int x) => WithoutOwner(x, true);
    public static int Implicit(int x) => WithoutOwner(x, false);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Retain(int x, WeakReference watch)
    {
        var call = Take("Initial.dll", true, "Next");
        watch.Target = call;
        var typed = new WeakReference<Func<int, int>>(call);
        int flags = Drain() == 1 && watch.IsAlive ? 1 : 0;
        if (ReferenceEquals(call, watch.Target)) flags |= 2;
        if (typed.TryGetTarget(out var found) && ReferenceEquals(found, call) &&
            found(x) == (x ^ 20) && call(x) == (x ^ 21)) flags |= 4;
        return flags;
    }

    public static int Rooted(int x)
    {
        var watch = new WeakReference(null);
        int flags = Retain(x, watch);
        if (Drain() == 0 && !watch.IsAlive && watch.Target == null) flags |= 8;
        return x ^ flags;
    }

    private sealed class Holder
    {
        public Func<int, int>? Call;
        public OpenStep? Apply;
        public int Echo(int x) => x ^ 20;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Store(Holder box, bool clone)
    {
        var call = Take("Initial.dll", true, "Next");
        box.Call = clone ? (Func<int, int>)call.Clone() : call;
        return new WeakReference(call);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Invoke(Holder box, int x, int seed) => box.Call!(x) == (x ^ seed);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool SourceAlive(Holder box, WeakReference original) =>
        original.IsAlive && original.Target != null && !ReferenceEquals(box.Call, original.Target);

    public static int Clone(int x)
    {
        var box = new Holder();
        var original = Store(box, true);
        int flags = Drain() == 1 ? 1 : 0;
        if (SourceAlive(box, original)) flags |= 2;
        if (Invoke(box, x, 20)) flags |= 4;
        box.Call = null;
        if (Drain() == 0 && !original.IsAlive) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CloneChain(Holder box, WeakReference source, WeakReference middle)
    {
        var call = Take("Initial.dll", true, "Next");
        var copy = (Func<int, int>)call.Clone();
        box.Call = (Func<int, int>)copy.Clone() + Take("Other.dll", true, "Next");
        // Observe the source only after both clones and the pair were constructed.
        source.Target = call;
        middle.Target = copy;
    }

    public static int NestedClone(int x)
    {
        var source = new WeakReference(null);
        var middle = new WeakReference(null);
        var box = new Holder();
        CloneChain(box, source, middle);
        int flags = Drain() == 2 && source.IsAlive ? 1 : 0;
        if (!middle.IsAlive) flags |= 2;
        if (Invoke(box, x, 74)) flags |= 4;
        box.Call = null;
        if (Drain() == 0 && !source.IsAlive) flags |= 8;
        return x ^ flags;
    }

    private static int StaticEcho(int x) => x ^ 20;
    private static int Bound(object? target, int x) => target == null ? x ^ 20 : x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference LocalSource(Holder box, int mode)
    {
        Func<int, int> call;
        if (mode == 0) call = new Func<int, int>(StaticEcho);
        else if (mode == 1) call = new Holder().Echo;
        else
        {
            var source = new Func<object?, int, int>(Bound);
            call = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), null, source.Method);
        }
        box.Call = (Func<int, int>)call.Clone();
        return new WeakReference(call);
    }

    private static int Local(int x, int mode)
    {
        var box = new Holder();
        var original = LocalSource(box, mode);
        int flags = Drain() == 0 ? 1 : 0;
        if (mode == 0 ? SourceAlive(box, original) : !original.IsAlive) flags |= 2;
        if (Invoke(box, x, 20)) flags |= 4;
        box.Call = null;
        if (Drain() == 0 && !original.IsAlive) flags |= 8;
        return x ^ flags;
    }

    public static int LocalStatic(int x) => Local(x, 0);
    public static int LocalClosed(int x) => Local(x, 1);
    public static int ClosedNull(int x) => Local(x, 2);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference OpenSource(Holder box)
    {
        var bound = new Func<int, int>(box.Echo);
        var call = (OpenStep)Delegate.CreateDelegate(typeof(OpenStep), bound.Method);
        box.Apply = (OpenStep)call.Clone();
        return new WeakReference(call);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool InvokeOpen(Holder box, int x) => box.Apply!(box, x) == (x ^ 20);

    public static int OpenInstance(int x)
    {
        var box = new Holder();
        var original = OpenSource(box);
        int flags = Drain() == 0 ? 1 : 0;
        if (original.IsAlive) flags |= 2;
        if (InvokeOpen(box, x)) flags |= 4;
        box.Apply = null;
        if (Drain() == 0 && !original.IsAlive) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Replace(Holder box, WeakReference watch, int x)
    {
        if (!ReferenceEquals(watch.Target, box.Call) || box.Call!(x) != (x ^ 20)) return false;
        box.Call = Take("Other.dll", true, "Next");
        return true;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Rebind(Holder box, WeakReference watch, int x)
    {
        watch.Target = box.Call;
        return Drain() == 1 && ReferenceEquals(watch.Target, box.Call) && box.Call!(x) == (x ^ 74);
    }

    public static int Retarget(int x)
    {
        var box = new Holder();
        var watch = Store(box, false);
        int flags = Drain() == 1 && Replace(box, watch, x) ? 1 : 0;
        if (Drain() == 1 && !watch.IsAlive && watch.Target == null) flags |= 2;
        if (Rebind(box, watch, x)) flags |= 4;
        box.Call = null;
        if (Drain() == 0 && !watch.IsAlive) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Func<int, int> Pair(WeakReference first, WeakReference second)
    {
        var left = Take("Initial.dll", true, "Next");
        var right = Take("Other.dll", true, "Next");
        first.Target = left;
        second.Target = right;
        return left + right;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Func<int, int> WatchedPair(WeakReference first, WeakReference second, WeakReference list)
    {
        var pair = Pair(first, second);
        list.Target = pair;
        return pair;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadSnapshot(WeakReference first, WeakReference second, WeakReference list, int x)
    {
        var items = WatchedPair(first, second, list).GetInvocationList();
        int flags = Drain() == 2 ? 1 : 0;
        if (ReferenceEquals(first.Target, items[0]) && ((Func<int, int>)items[0])(x) == (x ^ 20)) flags |= 2;
        if (ReferenceEquals(second.Target, items[1]) && ((Func<int, int>)items[1])(x) == (x ^ 74)) flags |= 4;
        return flags;
    }

    public static int List(int x)
    {
        var first = new WeakReference(null);
        var second = new WeakReference(null);
        var list = new WeakReference(null);
        int flags = ReadSnapshot(first, second, list, x);
        // A tiered JIT can keep GetInvocationList's receiver until this helper returns.
        if (Drain() == 0 && !first.IsAlive && !second.IsAlive && !list.IsAlive) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InvokePair(WeakReference first, WeakReference second, int x)
    {
        var pair = Pair(first, second);
        var watch = new WeakReference<Func<int, int>>(pair);
        int flags = Drain() == 2 && first.IsAlive && second.IsAlive ? 1 : 0;
        if (watch.TryGetTarget(out var found) && ReferenceEquals(pair, found) && found(x) == (x ^ 74)) flags |= 2;
        if (pair(x) == (x ^ 75)) flags |= 4;
        return flags;
    }

    public static int Multicast(int x)
    {
        var first = new WeakReference(null);
        var second = new WeakReference(null);
        int flags = InvokePair(first, second, x);
        if (Drain() == 0 && !first.IsAlive && !second.IsAlive) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static IEnumerable<int> Project(int x, WeakReference watch)
    {
        var call = Take("Initial.dll", true, "Next");
        watch.Target = call;
        return new[] { x }.Select(call);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Evaluate(int x, WeakReference watch)
    {
        var query = Project(x, watch);
        int flags = Drain() == 1 && watch.IsAlive ? 1 : 0;
        if (query.First() == (x ^ 20)) flags |= 2;
        if (query.First() == (x ^ 21)) flags |= 4;
        return flags;
    }

    public static int Query(int x)
    {
        var watch = new WeakReference(null);
        int flags = Evaluate(x, watch);
        if (Drain() == 0 && !watch.IsAlive) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CatchOverflow(int x, WeakReference watch)
    {
        var call = Take("Initial.dll", true, "Checked");
        watch.Target = call;
        int flags = 0;
        try { _ = call(int.MaxValue); }
        catch (OverflowException)
        {
            if (Drain() == 1 && watch.IsAlive) flags |= 1;
            if (ReferenceEquals(watch.Target, call)) flags |= 2;
        }
        if (call(x & 7) == (x & 7) + 1) flags |= 4;
        return flags;
    }

    public static int Overflow(int x)
    {
        var watch = new WeakReference(null);
        int flags = CatchOverflow(x, watch);
        if (Drain() == 0 && !watch.IsAlive) flags |= 8;
        return x ^ flags;
    }

    // The native host processes the groups in order and reuses the image.
    private static Func<int, int>? saved;
    private static WeakReference<Func<int, int>>? observed;
    private static int cursor;

    public static int Save(int x)
    {
        saved = null;
        int flags = Drain() == 0 ? 1 : 0;
        saved = Take("Initial.dll", true, "Next");
        observed = new WeakReference<Func<int, int>>(saved);
        if (Drain() == 1) flags |= 2;
        if (observed.TryGetTarget(out var call) && ReferenceEquals(call, saved)) flags |= 4;
        cursor = 20;
        if (saved(x) == (x ^ cursor)) flags |= 8;
        return x ^ flags;
    }

    public static int Recall(int x)
    {
        int flags = Drain() == 1 ? 1 : 0;
        if (observed!.TryGetTarget(out var call))
        {
            if (ReferenceEquals(call, saved)) flags |= 2;
            if (call(x) == (x ^ ++cursor)) flags |= 4;
        }
        if (saved!(x) == (x ^ ++cursor)) flags |= 8;
        return x ^ flags;
    }

    public static int Drop(int x)
    {
        saved = null;
        int flags = Drain() == 0 ? 1 : 0;
        if (!observed!.TryGetTarget(out var call) && call == null) flags |= 2;
        if (Take("Initial.dll", true, "Next")(x) == (x ^ 20)) flags |= 4;
        if (!observed.TryGetTarget(out _)) flags |= 8;
        return x ^ flags;
    }

    public static int OutputSlot(int x)
    {
        var call = Take("Initial.dll", true, "Next");
        var weak = new WeakReference<Func<int, int>>(call);
        Step other = Named();
        object alias = other;
        Interlocked.CompareExchange(ref other, null!, null!);
        Interlocked.CompareExchange(ref alias, null!, null!);
        int flags = Drain() == 2 ? 1 : 0;
        if (!weak.TryGetTarget(out var found)) return x ^ flags;
        if (found(x) == (x ^ 20) && ReferenceEquals(found, call)) flags |= 2;
        if (other(x) == (x ^ 74)) flags |= 4;
        if (ReferenceEquals(other, alias)) flags |= 8;
        return x ^ flags;
    }

    private static void Main()
    {
        Console.WriteLine(Environment.Version);
        var type = typeof(WeakPrivateCalls);
        var methodInfo = type.GetMethod(nameof(OutputSlot))!;
        var body = methodInfo.GetMethodBody()!;
        var il = body.GetILAsByteArray()!;
        int address = Enumerable.Range(0, il.Length - 6).Single(i =>
            il[i] == 0x12 && il[i + 2] == 0x6f && il[i + 6] == 0x0a &&
            type.Module.ResolveMethod(BitConverter.ToInt32(il, i + 3))!.Name == "TryGetTarget");
        if (body.LocalVariables[il[address + 1]].LocalType != typeof(Func<int, int>))
            throw new InvalidOperationException("Wrong output type");
        int Slot(Type value) => body.LocalVariables.Single(v => v.LocalType == value).LocalIndex;
        File.WriteAllLines("slots.txt", new[] {
            Convert.ToHexString(il), address.ToString(), methodInfo.MetadataToken.ToString("X8"),
            Slot(typeof(Step)).ToString(), Slot(typeof(object)).ToString()
        });
        var drain = type.GetMethod(nameof(Drain), BindingFlags.Static | BindingFlags.NonPublic)!;
        var loop = drain.GetMethodBody()!.GetILAsByteArray()!;
        var sites = new List<string>();
        for (int i = 0; i + 5 <= loop.Length; ++i)
        {
            if (loop[i] != 0x28) continue;
            int token = BitConverter.ToInt32(loop, i + 1);
            var called = type.Module.ResolveMethod(token)!;
            sites.Add($"{called.DeclaringType!.FullName}::{called.Name}\t{drain.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}");
            i += 4;
        }
        File.WriteAllLines("drain.txt", sites);
        var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
        foreach (var method in type.GetMethods(BindingFlags.Static | BindingFlags.Public).OrderBy(m => m.MetadataToken))
        {
            var run = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine($"WeakPrivateCalls\t{method.Name}\t" + string.Join("\t", inputs.Select(run)));
        }
    }
}
