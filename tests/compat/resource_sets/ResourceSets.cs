using System.Globalization;
using System.Reflection;
using System.Resources;
using System.Runtime.Loader;

public static class Probes
{
    private static int mode;
    private static int calls;

    private static Assembly? SelectProvider(object? sender, ResolveEventArgs args)
    {
        if (sender != AppDomain.CurrentDomain || args.RequestingAssembly != Assembly.GetExecutingAssembly()
            || args.Name != "Labels.resources") throw new InvalidOperationException();

        int n = ++calls;
        if (mode == 4) return args.RequestingAssembly;
        if (mode != 3 && mode != n) return null;

        var input = Assembly.GetExecutingAssembly().GetManifestResourceStream("Catalog.dll")!;
        var result = AssemblyLoadContext.Default.LoadFromStream(input);
        input.Close();
        return result;
    }

    private static int Execute(int provider, int path)
    {
        mode = provider;
        calls = 0;
        var domain = AppDomain.CurrentDomain;
        var handler = new ResolveEventHandler(SelectProvider);
        var labels = new ResourceManager("Labels", Assembly.GetExecutingAssembly());
        int code = 0;
        domain.ResourceResolve += handler;
        try
        {
            if (path == 4) code = labels.GetString("Title")!.Length;
            else
            {
                var set = labels.GetResourceSet(CultureInfo.InvariantCulture, path >= 2, (path & 1) != 0);
                if (set != null) code = set.GetString("Title")!.Length;
            }
        }
        catch (MissingManifestResourceException) { code = 99; }
        finally { domain.ResourceResolve -= handler; }
        return calls * 100 + code;
    }

    // The C ABI consumer invokes a separate method for each pair. The first
    // digit is the handler policy, the second is the lookup operation.
    public static int Path00(int x) => x ^ Execute(0, 0);
    public static int Path01(int x) => x ^ Execute(0, 1);
    public static int Path02(int x) => x ^ Execute(0, 2);
    public static int Path03(int x) => x ^ Execute(0, 3);
    public static int Path04(int x) => x ^ Execute(0, 4);

    public static int Path10(int x) => x ^ Execute(1, 0);
    public static int Path11(int x) => x ^ Execute(1, 1);
    public static int Path12(int x) => x ^ Execute(1, 2);
    public static int Path13(int x) => x ^ Execute(1, 3);
    public static int Path14(int x) => x ^ Execute(1, 4);

    public static int Path20(int x) => x ^ Execute(2, 0);
    public static int Path21(int x) => x ^ Execute(2, 1);
    public static int Path22(int x) => x ^ Execute(2, 2);
    public static int Path23(int x) => x ^ Execute(2, 3);
    public static int Path24(int x) => x ^ Execute(2, 4);

    public static int Path30(int x) => x ^ Execute(3, 0);
    public static int Path31(int x) => x ^ Execute(3, 1);
    public static int Path32(int x) => x ^ Execute(3, 2);
    public static int Path33(int x) => x ^ Execute(3, 3);
    public static int Path34(int x) => x ^ Execute(3, 4);

    public static int Path40(int x) => x ^ Execute(4, 0);
    public static int Path41(int x) => x ^ Execute(4, 1);
    public static int Path42(int x) => x ^ Execute(4, 2);
    public static int Path43(int x) => x ^ Execute(4, 3);
    public static int Path44(int x) => x ^ Execute(4, 4);

    // Only the Microsoft reference process enters Main.
    private static void Main()
    {
        Console.WriteLine(Environment.Version);
        for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 5; ++j)
        {
            var name = $"Path{i}{j}";
            var f = typeof(Probes).GetMethod(name)!.CreateDelegate<Func<int, int>>();
            Console.WriteLine($"Probes\t{name}\t{f(0)}\t{f(1)}\t{f(-1)}\t{f(int.MinValue)}\t{f(int.MaxValue)}");
        }
    }
}
