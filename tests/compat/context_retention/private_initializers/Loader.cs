using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class Loader
{
    private const string Worker = "PrivateWorker, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null";
    private static Func<int, int> held;

    private static Assembly Read(AssemblyLoadContext owner)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Worker.dll");
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    private static Func<int, int> Bind(Assembly image, string type, string name) =>
        (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), image.GetType(type, true), name);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TypeInitializationException Failure(Func<int, int> call)
    {
        try { call(4); }
        catch (TypeInitializationException error) { return error; }
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TypeInitializationException BindFailure(Assembly image, string method)
    {
        try { Bind(image, "Entry", method); }
        catch (TypeInitializationException error) { return error; }
        return null;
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

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Counters(int n)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var left = Read(a);
        var right = Read(b);
        var first = Bind(left, "Entry", "Next");
        var second = Bind(right, "Entry", "Next");
        int mask = first(n) == (n ^ 21) && first(n) == (n ^ 22) ? 1 : 0;
        if (second(n) == (n ^ 21) && Bind(left, "Entry", "Peek")(n) == (n ^ 22)) mask |= 2;
        a.Unload();
        b.Unload();
        if (Drain() == 2 && first(n) == (n ^ 23) && second(n) == (n ^ 22)) mask |= 4;
        return mask;
    }

    public static int Success(int n)
    {
        int mask = Counters(n);
        if (Drain() == 0) mask |= 8;
        return n ^ mask;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int FailedPair(bool module)
    {
        string name = module ? "bad" : "same";
        var a = new AssemblyLoadContext(name, true);
        var b = new AssemblyLoadContext(name, true);
        var left = Read(a);
        var right = Read(b);
        var error = module ? BindFailure(left, "Next") : Failure(Bind(left, "Broken", "Next"));
        var other = module ? BindFailure(right, "Peek") : Failure(Bind(right, "Broken", "Peek"));
        a.Unload();
        b.Unload();
        int mask = Drain() == 2 ? 1 : 0;
        var again = module ? BindFailure(left, "Peek") : Failure(Bind(left, "Broken", "Peek"));
        var repeated = module ? BindFailure(right, "Next") : Failure(Bind(right, "Broken", "Next"));
        if (error != null && other != null && again != null)
        {
            if (module ? error.InnerException is DivideByZeroException :
                         error.InnerException is OverflowException) mask |= 2;
            if (error.TypeName == (module ? "<Module>" : "Broken")) mask |= 4;
            if (ReferenceEquals(error, again) && ReferenceEquals(error.InnerException, again.InnerException))
                mask |= 8;
            if (!ReferenceEquals(error, other) && !ReferenceEquals(error.InnerException, other.InnerException))
                mask |= 16;
            if (ReferenceEquals(other, repeated)) mask |= 32;
        }
        return mask;
    }

    public static int ModuleFault(int n)
    {
        int mask = FailedPair(true);
        if (Drain() == 0) mask |= 64;
        return n ^ mask;
    }

    public static int TypeFault(int n)
    {
        int mask = FailedPair(false);
        if (Drain() == 0) mask |= 64;
        return n ^ mask;
    }

    private static int Arm(int n)
    {
        held = null;
        int mask = Drain() == 0 ? 1 : 0;
        var a = new AssemblyLoadContext("same", true);
        held = Bind(Read(a), "Broken", "Next");
        a.Unload();
        return n ^ mask;
    }

    private static int Probe(int n)
    {
        var fault = Failure(held);
        return n ^ (fault != null && fault.InnerException is OverflowException ? 2 : 0);
    }

    public static int Hold(int n) => Probe(Arm(n));

    public static int Recall(int n)
    {
        int mask = Drain() == 1 ? 1 : 0;
        var old = Failure(held);
        var fresh = new AssemblyLoadContext("same", true);
        var next = Bind(Read(fresh), "Broken", "Next");
        var current = Failure(next);
        fresh.Unload();
        if (old != null && current != null)
        {
            if (old.InnerException is OverflowException && current.InnerException is OverflowException)
                mask |= 2;
            if (!ReferenceEquals(old, current) && !ReferenceEquals(old.InnerException, current.InnerException))
                mask |= 4;
            if (ReferenceEquals(old, Failure(held)) && ReferenceEquals(current, Failure(next))) mask |= 8;
        }
        return n ^ mask;
    }

    public static int Drop(int n)
    {
        held = null;
        return n ^ (Drain() == 0 ? 1 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int BindingChecks()
    {
        var a = new AssemblyLoadContext("bad", true);
        var image = Read(a);
        var type = image.GetType("Entry", true);
        var method = type.GetMethod("Peek");
        int mask = Delegate.CreateDelegate(typeof(Func<int, int>), type, "Missing", false, false) == null ? 1 : 0;
        try { Delegate.CreateDelegate(typeof(Func<int, int>), method); }
        catch (TypeInitializationException error)
        {
            if (error.InnerException is DivideByZeroException) mask |= 2;
            if (ReferenceEquals(error, BindFailure(image, "Next"))) mask |= 4;
        }
        a.Unload();
        return mask;
    }

    public static int Binding(int n)
    {
        int mask = BindingChecks();
        if (Drain() == 0) mask |= 8;
        return n ^ mask;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReflectionChecks()
    {
        var a = new AssemblyLoadContext("bad", true);
        var image = Read(a);
        var method = image.GetType("Entry", true).GetMethod("Peek");
        int mask = 0;
        try { method.Invoke(null, new object[] { 1 }); }
        catch (TargetInvocationException wrapper)
        {
            if (wrapper.InnerException is TypeInitializationException failure &&
                failure.InnerException is DivideByZeroException) mask |= 1;
            if (ReferenceEquals(wrapper.InnerException, BindFailure(image, "Next"))) mask |= 2;
        }
        a.Unload();
        var b = new AssemblyLoadContext("same", true);
        var other = Read(b);
        var bad = Bind(other, "Broken", "Next");
        var cached = Failure(bad);
        try { bad.DynamicInvoke(0); }
        catch (TargetInvocationException wrapper)
        {
            if (cached != null && ReferenceEquals(cached, wrapper.InnerException)) mask |= 4;
        }
        var check = Bind(other, "Entry", "Checked");
        try { check(int.MaxValue); }
        catch (OverflowException first)
        {
            try { check(int.MaxValue); }
            catch (OverflowException second)
            {
                if (!ReferenceEquals(first, second) && check(1) == 2) mask |= 8;
            }
        }
        b.Unload();
        return mask;
    }

    public static int Reflection(int n)
    {
        int mask = ReflectionChecks();
        if (Drain() == 0) mask |= 16;
        return n ^ mask;
    }

    private static void Row(Func<int, int> test)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine($"Loader\t{test.Method.Name}\t{string.Join('\t', Array.ConvertAll(inputs, test.Invoke))}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Row(Success);
        Row(ModuleFault);
        Row(TypeFault);
        Row(Hold);
        Row(Recall);
        Row(Drop);
        Row(Success);
        Row(Binding);
        Row(Reflection);
    }
}
