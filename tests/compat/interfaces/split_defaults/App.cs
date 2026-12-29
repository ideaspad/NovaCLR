using System;
using System.Reflection;

public sealed class CallerBranch : ILeft<int> { }
public sealed class CallerJoin : IRight<int>, ILeft<int>, IJoin<int> { }

public static class App
{
    public static int Root(int x) => ((IRoot<int>)new Plain()).Read(x);
    public static int LocalValue(int x) => ((IRoot<int>)new Local()).Read(x);
    public static int Branch(int x) => ((IRoot<int>)new Left()).Read(x);
    public static int Forward(int x) => ((ILeft<int>)new Left()).Forward<int>(x, x + 97);
    public static int Inherit(int x) => ((IRoot<int>)new Leaf()).Read(x);
    public static int Unique(int x) => ((IRoot<int>)new Joined()).Read(x);
    public static int Restore(int x) => ((IRoot<int>)new Restored()).Read(x);
    public static int UnsignedValue(int x) => ((IRoot<uint>)new Unsigned()).Read((uint)x);
    public static int Reorder(int x) => ((IRoot<int>)new Pair()).Echo(x - 79);
    public static int Fill(int x) => ((IAbstract<int>)new Filled()).Adjust(x);
    public static int ClassFirst(int x) => ((IRoot<int>)new Winner()).Read(x);
    public static int Explicit(int x) => ((IRoot<int>)new Remap()).Read(x);
    public static int AppBranch(int x) => ((IRoot<int>)new CallerBranch()).Read(x);
    public static int AppJoin(int x) => ((IRoot<int>)new CallerJoin()).Read(x);
    public static int DifferentImages(int x) => Root(x) - Branch(x);
    public static int Separate(int x)
    {
        var item = new Split();
        return ((IRoot<int>)item).Read(x) - ((IAnother<int>)item).Read(x);
    }

    public static int Both(int x)
    {
        var item = new Dual();
        return ((IRoot<int>)item).Read(x) - ((IRoot<uint>)item).Read((uint)x);
    }

    public static int Generic(int x)
    {
        var item = new Dual();
        return ((IRoot<int>)item).Rank<string>(x, "left") - ((IRoot<uint>)item).Rank<int>((uint)x, x);
    }

    private static Func<int, int> root;
    private static Func<int, int> branch;
    public static int Save(int x)
    {
        root = ((IRoot<int>)new Plain()).Read;
        branch = ((IRoot<int>)new Left()).Read;
        return x + 3;
    }

    public static int Recall(int x)
    {
        GC.Collect();
        return root(x) - branch(x);
    }

    public static int Control(int x) => x + 83;

    public static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException("unexpected reference runtime");
        if (args.Length != 0)
        {
            if (args[0] == "sites") { Sites.Read(); return; }
            var call = typeof(App).GetMethod(args[0]).CreateDelegate<Func<int, int>>();
            try { Console.WriteLine(call(1)); }
            catch (Exception failure) { Console.WriteLine(failure.GetType().FullName); }
            return;
        }
        foreach (var method in typeof(App).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
            var f = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine("App\t" + method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, f.Invoke)));
        }
    }
}
