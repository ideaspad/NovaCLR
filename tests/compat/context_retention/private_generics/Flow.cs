using System;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Flow
{
    private static Func<int, int> _held;

    private static Assembly Read(AssemblyLoadContext owner, string name)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Func<int, int> Bind(Assembly image, string name, string type = "Worker") =>
        (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), image.GetType(type, true), name);

    private static Assembly Install(AssemblyLoadContext owner, bool newer, string worker = "Worker.dll")
    {
        Read(owner, newer ? "Later.dll" : "First.dll");
        Read(owner, "Links.dll");
        return Read(owner, worker);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Active()
    {
        int count = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.IsCollectible && image.GetName().Name == "Nodes") ++count;
        return count;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Active();
    }

    private static int Test(int x, bool newer, string name)
    {
        var owner = new AssemblyLoadContext("grid", true);
        var run = Bind(Install(owner, newer), name);
        int value = run(x);
        owner.Unload();
        return value;
    }

    public static int Control(int x) => Test(x, false, "Control");
    public static int Simple(int x) => Test(x, false, "Simple");
    public static int Higher(int x) => Test(x, true, "Simple");
    public static int Initial(int x) => Test(x, false, "Run");
    public static int Updated(int x) => Test(x, true, "Run");
    public static int AritiesInitial(int x) => Test(x, false, "Arities");
    public static int AritiesUpdated(int x) => Test(x, true, "Arities");

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Pair(int x)
    {
        var a = new AssemblyLoadContext("grid", true);
        var b = new AssemblyLoadContext("grid", true);
        var wa = Install(a, false);
        var wb = Install(b, true);
        var left = Bind(wa, "Run");
        var right = Bind(wb, "Run");
        int mask = left(x) == (x ^ 19) ? 1 : 0;
        if (right(x) == (x ^ 73)) mask |= 2;
        if (Bind(wa, "Arities")(x) == (x ^ 127) && Bind(wb, "Arities")(x) == (x ^ 127)) mask |= 32;
        a.Unload();
        b.Unload();
        if (Drain() == 2 && right(x) == (x ^ 73) && left(x) == (x ^ 19)) mask |= 4;
        return mask;
    }

    public static int Parallel(int x)
    {
        int mask = Drain() == 0 ? 8 : 0;
        mask |= Pair(x);
        if (Drain() == 0) mask |= 16;
        return x ^ mask;
    }

    public static int Lower(int x)
    {
        var a = new AssemblyLoadContext("grid", true);
        var b = new AssemblyLoadContext("grid", true);
        var wrong = Install(a, false, "StrictWorker.dll");
        var valid = Install(b, true, "StrictWorker.dll");
        int mask = 0;
        try { Bind(wrong, "Simple")(x); }
        catch (FileNotFoundException) { mask |= 1; }
        try { Bind(wrong, "Run")(x); }
        catch (FileNotFoundException) { mask |= 2; }
        if (Bind(valid, "Simple")(x) == (x ^ 73) && Bind(valid, "Run")(x) == (x ^ 73)) mask |= 4;
        try { Bind(wrong, "Simple")(x); }
        catch (FileNotFoundException) { mask |= 8; }
        a.Unload();
        b.Unload();
        return x ^ mask;
    }

    public static int Missing(int x)
    {
        var a = new AssemblyLoadContext("grid", true);
        var b = new AssemblyLoadContext("grid", true);
        Read(a, "Links.dll");
        var w = Read(a, "Worker.dll");
        var valid = Install(b, false);
        int mask = Bind(w, "Control")(x) == unchecked(x + 3) ? 1 : 0;
        try { Bind(w, "Simple")(x); }
        catch (FileNotFoundException) { mask |= 2; }
        try { Bind(w, "Run")(x); }
        catch (FileNotFoundException) { mask |= 4; }
        if (Bind(valid, "Run")(x) == (x ^ 19)) mask |= 8;
        a.Unload();
        b.Unload();
        return x ^ mask;
    }

    public static int Retry(int x)
    {
        var a = new AssemblyLoadContext("grid", true);
        var b = new AssemblyLoadContext("grid", true);
        Read(a, "Links.dll");
        var worker = Read(a, "Worker.dll");
        var simple = Bind(worker, "Simple");
        var peer = Bind(Install(b, true), "Run");
        int mask = 0;
        try { simple(x); }
        catch (FileNotFoundException) { mask |= 1; }
        Read(a, "Later.dll");
        try { simple(x); }
        catch (FileNotFoundException) { mask |= 2; }
        try { Bind(worker, "Run")(x); }
        catch (FileNotFoundException) { mask |= 4; }
        if (Bind(Read(a, "StrictWorker.dll"), "Run")(x) == (x ^ 73)) mask |= 8;
        if (peer(x) == (x ^ 73)) mask |= 16;
        a.Unload();
        b.Unload();
        return x ^ mask;
    }

    public static int ExactRetry(int x)
    {
        var a = new AssemblyLoadContext("grid", true);
        Read(a, "Links.dll");
        var worker = Read(a, "Worker.dll");
        var simple = Bind(worker, "Simple");
        var run = Bind(worker, "Run");
        int mask = 0;
        try { simple(x); }
        catch (FileNotFoundException) { mask |= 1; }
        Read(a, "First.dll");
        if (simple(x) == (x ^ 19) && run(x) == (x ^ 19)) mask |= 2;
        a.Unload();
        if (run(x) == (x ^ 19)) mask |= 4;
        return x ^ mask;
    }

    public static int ControlBeforeHigher(int x)
    {
        var a = new AssemblyLoadContext("grid", true);
        Read(a, "Links.dll");
        var worker = Read(a, "Worker.dll");
        int mask = Bind(worker, "Control")(x) == unchecked(x + 3) ? 1 : 0;
        Read(a, "Later.dll");
        if (Bind(worker, "Simple")(x) == (x ^ 73)) mask |= 2;
        if (Bind(worker, "Run")(x) == (x ^ 73)) mask |= 4;
        a.Unload();
        return x ^ mask;
    }

    public static int Save(int x)
    {
        _held = null;
        int mask = Drain() == 0 ? 1 : 0;
        var owner = new AssemblyLoadContext("grid", true);
        var worker = Install(owner, false);
        _held = Bind(worker, "Read");
        if (Bind(worker, "Save")(x) == (x ^ 19)) mask |= 2;
        owner.Unload();
        if (_held(101) == (x ^ 19)) mask |= 4;
        return x ^ mask;
    }

    public static int Recall(int x)
    {
        int mask = Drain() == 1 ? 1 : 0;
        var owner = new AssemblyLoadContext("grid", true);
        var peer = Install(owner, true);
        var read = Bind(peer, "Read");
        if (read(123) == 123) mask |= 2;
        if (Bind(peer, "Save")(x) == (x ^ 73)) mask |= 4;
        owner.Unload();
        if (read(104) == (x ^ 73)) mask |= 8;
        if (_held(203) == (int.MaxValue ^ 19)) mask |= 16;
        return x ^ mask;
    }

    public static int Drop(int x)
    {
        _held = null;
        return x ^ (Drain() == 0 ? 1 : 0);
    }

    public static int FinalizerCollect(int x)
    {
        var owner = new AssemblyLoadContext("grid", true);
        var bad = Read(owner, "BadWorker.dll");
        int value = Bind(bad, "FinalizerCollect", "BadWorker")(x);
        owner.Unload();
        return value;
    }

    public static int WaitFinalizers(int x)
    {
        var owner = new AssemblyLoadContext("grid", true);
        var bad = Read(owner, "BadWorker.dll");
        int value = Bind(bad, "WaitFinalizers", "BadWorker")(x);
        owner.Unload();
        return value;
    }

    private static void Write(Func<int, int> test)
    {
        Console.Write("Flow\t" + test.Method.Name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + test(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (var test in new Func<int, int>[] {
            Control, Simple, Higher, Initial, Updated, AritiesInitial, AritiesUpdated,
            Parallel, Lower, Missing, Retry, ExactRetry, ControlBeforeHigher,
            Save, Recall, Drop, FinalizerCollect, WaitFinalizers
        })
        {
            Write(test);
        }
    }
}
