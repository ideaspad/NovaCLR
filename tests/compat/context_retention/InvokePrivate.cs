using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

public static class InvokePrivate
{
    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int Ordinary(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var image = Read(owner, "Initial.dll");
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Next")!;
        object? value = method.Invoke(null, new object[] { x });
        owner.Unload();
        return (int)value!;
    }

    public static int Virtual(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var image = Read(owner, "Other.dll");
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Next")!;
        var value = method.Invoke(null, BindingFlags.Default, null, new object[] { x }, null);
        owner.Unload();
        return (int)value!;
    }

    public static int Attempts(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var image = Read(owner, "Initial.dll");
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Next")!;
        int flags = 0;
        try { _ = method.Invoke(null, null); }
        catch (TargetParameterCountException) { flags |= 1; }
        try { _ = method.Invoke(null, new object[] { "x" }); }
        catch (ArgumentException) { flags |= 2; }
        var args = new object[] { x };
        if ((int)method.Invoke(null, args)! == (x ^ 20)) flags |= 4;
        if ((int)args[0] == x && (int)method.Invoke(null, args)! == (x ^ 21)) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Mixed(int x)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var first = Read(a, "Initial.dll").GetType("Tools.Entry", true)!.GetMethod("Next")!;
        var other = Read(b, "Other.dll").GetType("Tools.Entry", true)!.GetMethod("Next")!;
        var left = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), first);
        var right = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), other);
        int flags = (int)first.Invoke(null, new object[] { x })! == (x ^ 20) ? 1 : 0;
        if ((int)right.DynamicInvoke(x)! == (x ^ 74)) flags |= 2;
        a.Unload();
        b.Unload();
        if (left(x) == (x ^ 21)) flags |= 4;
        if ((int)other.Invoke(null, new object[] { x })! == (x ^ 75)) flags |= 8;
        return x ^ flags;
    }

    public static int Dynamic(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var type = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!;
        var callback = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), type, "Next");
        owner.Unload();
        return (int)callback.DynamicInvoke(x)!;
    }

    public static int DynamicThrow(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var type = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!;
        var callback = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), type, "Checked");
        int flags = 0;
        try { _ = callback.DynamicInvoke(int.MaxValue); }
        catch (TargetInvocationException error)
        {
            if (error.InnerException is OverflowException) flags |= 1;
        }
        try { _ = callback(int.MaxValue); }
        catch (OverflowException) { flags |= 2; }
        try { _ = callback.DynamicInvoke(null); }
        catch (TargetParameterCountException) { flags |= 4; }
        if ((int)callback.DynamicInvoke(4)! == 5) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Wrapped(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var type = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!;
        var check = type.GetMethod("Checked")!;
        int flags = 0;
        try { _ = check.Invoke(null, new object[] { int.MaxValue }); }
        catch (TargetInvocationException error)
        {
            if (error.InnerException is OverflowException) flags |= 1;
            if (error.InnerException!.InnerException == null) flags |= 2;
        }
        try { _ = check.Invoke(null, BindingFlags.DoNotWrapExceptions, null, new object[] { int.MaxValue }, null); }
        catch (OverflowException) { flags |= 4; }
        if ((int)check.Invoke(null, new object[] { 0 })! == 1) flags |= 8;
        owner.Unload();
        return x ^ flags;
    }

    public static int Missing(int x)
    {
        var a = new AssemblyLoadContext("same", true);
        var b = new AssemblyLoadContext("same", true);
        var relay = Read(a, "Relay.dll").GetType("Tools.Relay", true)!.GetMethod("Forward")!;
        _ = Read(b, "Other.dll");
        int flags = 0;
        try { _ = relay.Invoke(null, new object[] { x }); }
        catch (TargetInvocationException error)
        {
            if (error.InnerException is FileNotFoundException) flags |= 1;
        }
        var added = Read(a, "Initial.dll");
        if (AssemblyLoadContext.GetLoadContext(added) == a) flags |= 2;
        if ((int)relay.Invoke(null, new object[] { x })! == (x ^ 19)) flags |= 4;
        a.Unload();
        b.Unload();
        if ((int)relay.Invoke(null, new object[] { x })! == (x ^ 19)) flags |= 8;
        return x ^ flags;
    }

    private static MethodInfo? saved;
    private static int next;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Count()
    {
        int count = 0;
        foreach (var image in AppDomain.CurrentDomain.GetAssemblies())
            if (image.FullName == "Worker, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null") ++count;
        return count;
    }

    private static int Drain()
    {
        for (int i = 0; i < 4; ++i)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }
        return Count();
    }

    public static int Save(int x)
    {
        saved = null;
        if (Drain() != 0) return x;
        var owner = new AssemblyLoadContext("saved", true);
        saved = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!.GetMethod("Next")!;
        next = 20;
        owner.Unload();
        return (int)saved.Invoke(null, new object[] { x })! == (x ^ next) ? x ^ 15 : x;
    }

    public static int Recall(int x)
    {
        if (Drain() != 1) return x;
        return (int)saved!.Invoke(null, new object[] { x })! == (x ^ ++next) ? x ^ 15 : x;
    }

    public static int Drop(int x)
    {
        saved = null;
        return Drain() == 0 ? x ^ 15 : x;
    }

    public static int Parameters(int x)
    {
        var owner = new AssemblyLoadContext("two", true);
        var entry = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!;
        var method = entry.GetMethod("Combine")!;
        int flags = 0;
        try { _ = method.Invoke(null, new object[] { x }); }
        catch (TargetParameterCountException) { flags |= 1; }
        if ((int)method.Invoke(null, new object[] { x, (short)-3 })! == (unchecked(x - 3) ^ 19)) flags |= 2;
        if ((int)method.Invoke(null, new object?[] { x, null })! == (x ^ 19)) flags |= 4;
        owner.Unload();
        if ((int)method.Invoke(null, new object[] { x, (byte)5 })! == (unchecked(x + 5) ^ 19)) flags |= 8;
        return x ^ flags;
    }

    public static int Reject(int x)
    {
        var owner = new AssemblyLoadContext("boundary", true);
        var entry = Read(owner, "Initial.dll").GetType("Tools.Entry", true)!;
        saved = entry.GetMethod("Next")!;
        next = 19;
        var incompatible = entry.GetMethod("Incompatible")!;
        owner.Unload();
        // Boolean shares the I4 evaluation-stack shape but has another CLI signature.
        return x ^ (int)incompatible.Invoke(null, new object[] { x < 0 })!;
    }

    public static int AfterReject(int x)
    {
        if (Drain() != 1) return x;
        return (int)saved!.Invoke(null, new object[] { x })! == (x ^ ++next) ? x ^ 15 : x;
    }

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("InvokePrivate\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        if (args.Length != 0 && args[0] == "--boundary")
        {
            Write(nameof(Reject), Reject);
            Write(nameof(AfterReject), AfterReject);
            Write(nameof(Drop), Drop);
            return;
        }
        Write(nameof(Ordinary), Ordinary);
        Write(nameof(Parameters), Parameters);
        Write(nameof(Virtual), Virtual);
        Write(nameof(Attempts), Attempts);
        Write(nameof(Mixed), Mixed);
        Write(nameof(Dynamic), Dynamic);
        Write(nameof(DynamicThrow), DynamicThrow);
        Write(nameof(Wrapped), Wrapped);
        Write(nameof(Missing), Missing);
        Write(nameof(Save), Save);
        Write(nameof(Recall), Recall);
        Write(nameof(Drop), Drop);
    }
}
