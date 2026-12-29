using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class PrivateCalls
{
    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Func<int, int> Bind(Assembly image, string name)
        => (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), image.GetType("Tools.Entry", true)!, name);

    public static int Lookup(int x)
    {
        var owner = new AssemblyLoadContext("worker", true);
        var image = Read(owner, "Initial.dll");
        var type = image.GetType("Tools.Entry", true)!;
        int flags = type.Assembly == image ? 1 : 0;
        if (type == image.GetType("Tools.Entry")) flags |= 2;
        if (image.GetType("Tools.Other") == null) flags |= 4;
        if (AssemblyLoadContext.GetLoadContext(type.Assembly) == owner) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Next(int x)
    {
        var owner = new AssemblyLoadContext("worker", true);
        var image = Read(owner, "Initial.dll");
        var step = Bind(image, "Next");
        int result = step(x);
        owner.Unload();
        return result;
    }

    public static int Parallel(int x)
    {
        var a = new AssemblyLoadContext("worker", true);
        var b = new AssemblyLoadContext("worker", true);
        var left = Read(a, "Initial.dll");
        var right = Read(b, "Initial.dll");
        var first = Bind(left, "Next");
        var last = Bind(right, "Next");
        int flags = first(x) == (x ^ 20) ? 1 : 0;
        if (first(x) == (x ^ 21)) flags |= 2;
        if (last(x) == (x ^ 20)) flags |= 4;
        if (Bind(left, "Peek")(x) == (x ^ 21) && Bind(right, "Peek")(x) == (x ^ 20)) flags |= 8;
        a.Unload();
        b.Unload();
        return x ^ flags;
    }

    private const string Worker = "Worker, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Outstanding()
    {
        int images = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == Worker) ++images;
        return images;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; i++)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Outstanding();
    }

    public static int Identity(int x)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var left = Read(a, "Initial.dll");
        var right = Read(b, "Other.dll");
        var first = left.GetType("Tools.Entry", true)!;
        var other = right.GetType("tools.entry", true, true)!;
        int flags = first != other && first == left.GetType("Tools.Entry") ? 1 : 0;
        if (first.Name == "Entry" && first.Namespace == "Tools" && other.FullName == "Tools.Entry") flags |= 2;
        if (Assembly.GetAssembly(first) == left && other.Assembly == right) flags |= 4;
        try { _ = left.GetType("Tools.Missing", true); }
        catch (TypeLoadException) { flags |= 8; }
        a.Unload();
        b.Unload();
        return x ^ flags;
    }

    public static int Exact(int x)
    {
        var a = new AssemblyLoadContext("signatures", true);
        var image = Read(a, "Initial.dll");
        var t = image.GetType("Tools.Entry", true)!;
        int flags = 0;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), t, "Incompatible", false, false) == null) flags |= 1;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), t, "Combine", false, false) == null) flags |= 2;
        try { _ = Delegate.CreateDelegate(typeof(Func<int, int>), t, "next"); }
        catch (ArgumentException) { flags |= 4; }
        var add = (Func<int, int, int>)Delegate.CreateDelegate(typeof(Func<int, int, int>), t, "comBine", true);
        if (add(x, -3) == (unchecked(x - 3) ^ 19)) flags |= 8;
        a.Unload();
        return x ^ flags;
    }

    public static int Targets(int x)
    {
        var first = new AssemblyLoadContext("same", true);
        var other = new AssemblyLoadContext("same", true);
        var a = Read(first, "Initial.dll");
        var b = Read(other, "Other.dll");
        var l = Bind(a, "Next");
        var r = Bind(b, "Next");
        int flags = l == Bind(a, "Next") && l != r ? 1 : 0;
        if (l.Target == null && r.Target == null) flags |= 2;
        if ((l + r)(x) == (x ^ 74)) flags |= 4;
        if (l(x) == (x ^ 21) && r(x) == (x ^ 75)) flags |= 8;
        first.Unload();
        other.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Func<int, int> Take(string file, bool release)
    {
        var owner = new AssemblyLoadContext("lease", true);
        var bound = Bind(Read(owner, file), "Next");
        if (release) owner.Unload();
        return bound;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Keep(int x, bool release)
    {
        var old = Take("Initial.dll", release);
        int flags = old(x) == (x ^ 20) ? 1 : 0;
        if (Drain() == 1 && old(x) == (x ^ 21)) flags |= 2;
        var newer = Take("Other.dll", true);
        if (Drain() == 2 && newer(x) == (x ^ 74) && old(x) == (x ^ 22)) flags |= 4;
        return flags;
    }

    private static int Lifetime(int x, bool release)
    {
        if (Drain() != 0) return x;
        int flags = Keep(x, release);
        if (Drain() == 0) flags |= 8;
        return x ^ flags;
    }

    public static int LastDelegate(int x) => Lifetime(x, true);
    public static int Implicit(int x) => Lifetime(x, false);

    private sealed class Holder
    {
        public Func<int, int>? Call;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Holder Capture() => new Holder { Call = Take("Other.dll", true) };

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool UseAndClear(Holder box, int x)
    {
        var value = box.Call!(x);
        box.Call = null;
        return value == (x ^ 74);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int KeepField(int x)
    {
        var box = Capture();
        int flags = Drain() == 1 ? 1 : 0;
        if (UseAndClear(box, x)) flags |= 2;
        if (Drain() == 0) flags |= 4;
        return flags;
    }

    public static int Field(int x)
    {
        if (Drain() != 0) return x;
        int flags = KeepField(x);
        if (Drain() == 0) flags |= 8;
        return x ^ flags;
    }

    private static Func<int, int>? saved;
    private static int turn;

    public static int Save(int x)
    {
        saved = null;
        int flags = Drain() == 0 ? 1 : 0;
        turn = 20;
        saved = Take("Initial.dll", true);
        if (Drain() == 1) flags |= 2;
        if (saved(x) == (x ^ turn)) flags |= 4;
        if (saved.Target == null) flags |= 8;
        return x ^ flags;
    }

    public static int Recall(int x)
    {
        int flags = Drain() == 1 ? 1 : 0;
        if (saved != null && saved(x) == (x ^ ++turn)) flags |= 2;
        var next = Take("Other.dll", true);
        if (next(x) == (x ^ 74)) flags |= 4;
        if (saved != null && next != saved) flags |= 8;
        return x ^ flags;
    }

    public static int Drop(int x)
    {
        saved = null;
        return Drain() == 0 ? x ^ 15 : x;
    }

    private static Func<int, int> Forward(AssemblyLoadContext owner)
    {
        var relay = Read(owner, "Relay.dll");
        return (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), relay.GetType("Tools.Relay", true)!, "Forward");
    }

    public static int Dependency(int x)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var left = Forward(a);
        _ = Read(b, "Other.dll");
        var right = Forward(b);
        _ = Read(a, "Initial.dll");
        int flags = right(x) == (x ^ 73) ? 1 : 0;
        if (left(x) == (x ^ 19)) flags |= 2;
        a.Unload();
        b.Unload();
        if (Drain() == 2) flags |= 4;
        if (left(x) == (x ^ 19) && right(x) == (x ^ 73)) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Type TakeType()
    {
        var owner = new AssemblyLoadContext("lease", true);
        var type = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!;
        owner.Unload();
        return type;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int KeepType(int x)
    {
        var type = TakeType();
        int flags = Drain() == 1 ? 1 : 0;
        if (type.FullName == "Tools.Entry" && type.Assembly.FullName == Worker) flags |= 2;
        var call = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), type, "Next");
        if (call(x) == (x ^ 20)) flags |= 4;
        return flags;
    }

    public static int LastType(int x)
    {
        if (Drain() != 0) return x;
        int flags = KeepType(x);
        if (Drain() == 0) flags |= 8;
        return x ^ flags;
    }

    public static int Scope(int x)
    {
        var a = new AssemblyLoadContext("alpha", true);
        var b = new AssemblyLoadContext("beta", true);
        var left = Bind(Read(a, "Initial.dll"), "Identify");
        var right = Bind(Read(b, "Initial.dll"), "Identify");
        int flags = left(x) == (x ^ 15) ? 1 : 0;
        if (right(x) == (x ^ 7)) flags |= 2;
        a.Unload();
        b.Unload();
        if (left(x) == (x ^ 15) && right(x) == (x ^ 7)) flags |= 4;
        if (AssemblyLoadContext.GetLoadContext(Assembly.GetExecutingAssembly()) == AssemblyLoadContext.Default)
            flags |= 8;
        return x ^ flags;
    }

    public static int Depth(int x)
    {
        var owner = new AssemblyLoadContext("depth", true);
        var bind = Bind(Read(owner, "Initial.dll"), "Walk");
        owner.Unload();
        return x ^ bind(x & 7);
    }

    public static int Overflow(int x)
    {
        var owner = new AssemblyLoadContext("checked", true);
        var bind = Bind(Read(owner, "Initial.dll"), "Checked");
        owner.Unload();
        try { return bind(x); }
        catch (OverflowException) { return x; }
    }

    public static int Clone(int x)
    {
        var original = Take("Initial.dll", true);
        var copy = (Func<int, int>)original.Clone();
        int flags = copy == original ? 1 : 0;
        if (copy(x) == (x ^ 20)) flags |= 2;
        if (original(x) == (x ^ 21)) flags |= 4;
        if (copy(x) == (x ^ 22)) flags |= 8;
        return x ^ flags;
    }

    private delegate int Step(int value);

    public static int Local(int x)
    {
        var owner = new AssemblyLoadContext("custom", true);
        var image = Read(owner, "Other.dll");
        var t = image.GetType("Tools.Entry", true)!;
        var step = (Step)Delegate.CreateDelegate(typeof(Step), t, "Next");
        owner.Unload();
        return step(x);
    }

    public static int Reflected(int x)
    {
        var a = new AssemblyLoadContext("pair", true);
        var b = new AssemblyLoadContext("pair", true);
        var left = Read(a, "Initial.dll");
        var right = Read(b, "Initial.dll");
        var type = left.GetType("Tools.Entry", true)!;
        var method = type.GetMethod("Next")!;
        var other = Bind(right, "Next").Method;
        int flags = method.Name == "Next" && method.DeclaringType == type ? 1 : 0;
        if (method != other && method.MetadataToken == other.MetadataToken) flags |= 2;
        var first = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), method);
        if (method == first.Method && first(x) == (x ^ 20)) flags |= 4;
        var wrong = type.GetMethod("Incompatible")!;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), wrong, false) == null) flags |= 8;
        a.Unload();
        b.Unload();
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int KeepMethod(int x)
    {
        var method = Take("Initial.dll", true).Method;
        int flags = Drain() == 1 ? 1 : 0;
        if (method.DeclaringType!.Assembly.FullName == Worker) flags |= 2;
        var call = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), method);
        if (call(x) == (x ^ 20)) flags |= 4;
        return flags;
    }

    public static int LastMethod(int x)
    {
        if (Drain() != 0) return x;
        int flags = KeepMethod(x);
        if (Drain() == 0) flags |= 8;
        return x ^ flags;
    }

    public static int Missing(int x)
    {
        var a = new AssemblyLoadContext("pair", true);
        var b = new AssemblyLoadContext("pair", true);
        var call = Forward(a);
        _ = Read(b, "Other.dll");
        try { return call(x); }
        catch (FileNotFoundException) { return x ^ 15; }
        finally
        {
            a.Unload();
            b.Unload();
        }
    }

    public static int Retry(int x)
    {
        var owner = new AssemblyLoadContext("late", true);
        var call = Forward(owner);
        int flags = 0;
        try { _ = call(x); }
        catch (FileNotFoundException) { flags |= 1; }
        var dependency = Read(owner, "Other.dll");
        if (AssemblyLoadContext.GetLoadContext(dependency) == owner) flags |= 2;
        if (call(x) == (x ^ 73)) flags |= 4;
        owner.Unload();
        if (call(x) == (x ^ 73)) flags |= 8;
        return x ^ flags;
    }

    public static int Ownership(int x)
    {
        var a = new AssemblyLoadContext("owner", true);
        var image = Read(a, "Initial.dll");
        var type = image.GetType("Tools.Entry", true)!;
        var method = type.GetMethod("Next")!;
        int flags = type.IsCollectible ? 1 : 0;
        if (method.IsCollectible) flags |= 2;
        a.Unload();
        if (method.ReflectedType == type && method.DeclaringType == type) flags |= 4;
        if (method.IsCollectible && type.IsCollectible) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int KeepQuery(int x)
    {
        var query = new[] { x }.Select(Take("Initial.dll", true));
        int flags = Drain() == 1 ? 1 : 0;
        if (query.First() == (x ^ 20)) flags |= 2;
        if (query.First() == (x ^ 21)) flags |= 4;
        return flags;
    }

    public static int Query(int x)
    {
        if (Drain() != 0) return x;
        int flags = KeepQuery(x);
        if (Drain() == 0) flags |= 8;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int KeepList(int x)
    {
        var items = (Take("Initial.dll", true) + Take("Other.dll", true)).GetInvocationList();
        int flags = Drain() == 2 ? 1 : 0;
        if (((Func<int, int>)items[0])(x) == (x ^ 20)) flags |= 2;
        if (((Func<int, int>)items[1])(x) == (x ^ 74)) flags |= 4;
        return flags;
    }

    public static int List(int x)
    {
        if (Drain() != 0) return x;
        int flags = KeepList(x);
        if (Drain() == 0) flags |= 8;
        return x ^ flags;
    }

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("PrivateCalls\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Lookup), Lookup);
        Write(nameof(Next), Next);
        Write(nameof(Parallel), Parallel);
        Write(nameof(Identity), Identity);
        Write(nameof(Exact), Exact);
        Write(nameof(Targets), Targets);
        Write(nameof(LastDelegate), LastDelegate);
        Write(nameof(Implicit), Implicit);
        Write(nameof(Field), Field);
        Write(nameof(Save), Save);
        Write(nameof(Recall), Recall);
        Write(nameof(Drop), Drop);
        Write(nameof(Dependency), Dependency);
        Write(nameof(LastType), LastType);
        Write(nameof(Scope), Scope);
        Write(nameof(Depth), Depth);
        Write(nameof(Overflow), Overflow);
        Write(nameof(Clone), Clone);
        Write(nameof(Local), Local);
        Write(nameof(Reflected), Reflected);
        Write(nameof(LastMethod), LastMethod);
        Write(nameof(Missing), Missing);
        Write(nameof(Retry), Retry);
        Write(nameof(Ownership), Ownership);
        Write(nameof(Query), Query);
        Write(nameof(List), List);
    }
}
