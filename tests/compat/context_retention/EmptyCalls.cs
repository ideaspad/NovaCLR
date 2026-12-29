using System.Reflection;
using System.Runtime.Loader;

public static class EmptyCalls
{
    public static int Bare(int x) => Array.Empty<object>().Length ^ x;

    public static int Fresh(int x)
    {
        object[] a = new object[0];
        object[] b = new object[0];
        int flags = a.Length == 0 ? 1 : 0;
        if (b.Length == 0) flags |= 2;
        if (!ReferenceEquals(a, b)) flags |= 4;
        if (ReferenceEquals(a, a)) flags |= 8;
        return x ^ flags;
    }

    public static int Identity(int x)
    {
        var first = Array.Empty<object>();
        var second = Array.Empty<object>();
        int flags = first.Length == 0 ? 1 : 0;
        if (ReferenceEquals(first, second)) flags |= 2;
        if (!ReferenceEquals(first, new object[0])) flags |= 4;
        GC.Collect();
        if (ReferenceEquals(second, Array.Empty<object>())) flags |= 8;
        return x ^ flags;
    }

    public static int Closed(int x)
    {
        var objects = Array.Empty<object>();
        var texts = Array.Empty<string>();
        int flags = ReferenceEquals(objects, texts) ? 0 : 1;
        if (texts.Length == 0) flags |= 2;
        if (ReferenceEquals(texts, Array.Empty<string>())) flags |= 4;
        if (!ReferenceEquals(texts, new string[0])) flags |= 8;
        return x ^ flags;
    }

    private static object[]? saved;
    public static int Save(int x)
    {
        saved = Array.Empty<object>();
        return saved.Length == 0 ? x ^ 15 : x;
    }

    public static int Read(int x)
    {
        GC.Collect();
        return ReferenceEquals(saved, Array.Empty<object>()) ? x ^ 15 : x;
    }

    public static int Drop(int x)
    {
        saved = null;
        GC.Collect();
        return Array.Empty<object>().Length == 0 ? x ^ 15 : x;
    }

    public static int Stored(int x)
    {
        var item = new object[] { x };
        saved = item;
        int flags = saved.Length == 1 ? 1 : 0;
        if (ReferenceEquals(saved, item)) flags |= 2;
        item = new object[0];
        GC.Collect();
        if ((int)saved[0] == x) flags |= 4;
        if (!ReferenceEquals(saved, item)) flags |= 8;
        saved = null;
        return x ^ flags;
    }

    private static int Answer() => 37;
    public static int Invoke(int x)
    {
        Func<int> value = Answer;
        int flags = (int)value.DynamicInvoke()! == 37 ? 1 : 0;
        if ((int)value.DynamicInvoke(new object[0])! == 37) flags |= 2;
        if ((int)value.DynamicInvoke(Array.Empty<object>())! == 37) flags |= 4;
        if ((int)value.DynamicInvoke(null)! == 37) flags |= 8;
        return x ^ flags;
    }

    public static int Private(int x)
    {
        var owner = new AssemblyLoadContext("isolated", true);
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Initial.dll")!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Next")!;
        var callback = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), method);
        int flags = 0;
        try { _ = callback.DynamicInvoke(); }
        catch (TargetParameterCountException) { flags |= 1; }
        try { _ = method.Invoke(null, Array.Empty<object>()); }
        catch (TargetParameterCountException) { flags |= 2; }
        owner.Unload();
        if ((int)callback.DynamicInvoke(x)! == (x ^ 20)) flags |= 4;
        if ((int)method.Invoke(null, new object[] { x })! == (x ^ 21)) flags |= 8;
        return x ^ flags;
    }

    public static int Wrong(int x) => Array.Empty<bool>().Length ^ x;

    private static void Write(string name, Func<int, int> method)
    {
        Console.Write("EmptyCalls\t" + name);
        foreach (int input in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + method(input));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Write(nameof(Bare), Bare);
        Write(nameof(Fresh), Fresh);
        Write(nameof(Identity), Identity);
        Write(nameof(Closed), Closed);
        Write(nameof(Save), Save);
        Write(nameof(Read), Read);
        Write(nameof(Drop), Drop);
        Write(nameof(Stored), Stored);
        Write(nameof(Invoke), Invoke);
        Write(nameof(Private), Private);
        Write(nameof(Wrong), Wrong);
    }
}
