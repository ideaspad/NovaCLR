using System.Reflection;
using System.Runtime.Loader;

// Keep the normal InvokePrivate assembly and its embedded payloads unchanged.
public static class InvokeBudget
{
    private static Assembly Read(AssemblyLoadContext owner, string file)
    {
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(file)!;
        var image = owner.LoadFromStream(stream);
        stream.Close();
        return image;
    }

    public static int Prepare(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var image = Read(owner, "Initial.dll");
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Walk")!;
        owner.Unload();
        return method is null ? x : x + 1;
    }

    public static int Ordinary(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var image = Read(owner, "Initial.dll");
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Walk")!;
        var value = method.Invoke(null, new object[] { x });
        owner.Unload();
        return (int)value!;
    }

    public static int Virtual(int x)
    {
        var owner = new AssemblyLoadContext("private", true);
        var image = Read(owner, "Initial.dll");
        var method = image.GetType("Tools.Entry", true)!.GetMethod("Walk")!;
        var value = method.Invoke(null, BindingFlags.Default, null, new object[] { x }, null);
        owner.Unload();
        return (int)value!;
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (int x in new[] { 0, 8, 12 })
            Console.WriteLine($"{x}\t{Prepare(x)}\t{Ordinary(x)}\t{Virtual(x)}");
    }
}
