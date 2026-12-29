using System;
using System.Reflection;

public sealed class Local : IRoot<int> { }
public sealed class Branch : ILeft<int> { }
public sealed class LocalJoin : IJoin<int> { }

public sealed class LocalWinner : IJoin<int> { int IRoot<int>.Read(int x) => x + 127; }

public static class App
{
    public static int PlainValue(int x) => ((IRoot<int>)new Plain()).Read(x);
    public static int Echo(int x) => ((IRoot<int>)new Plain()).Echo(x + 19);
    public static int Inherit(int x) => ((IRoot<int>)new Inherited()).Read(x);
    public static int LeftValue(int x) => ((IRoot<int>)new Left()).Read(x);
    public static int Unique(int x) => ((IRoot<int>)new Joined()).Read(x);
    public static int Reverse(int x) => ((IRoot<int>)new Reversed()).Read(x);
    public static int Restore(int x) => ((IRoot<int>)new Restored()).Read(x);
    public static int ClassFirst(int x) => ((IRoot<int>)new Winner()).Read(x);
    public static int ClassExplicit(int x) => ((IRoot<int>)new Explicit()).Read(x);
    public static int ClassRebound(int x) => ((IRoot<int>)new Rebound()).Read(x);
    public static int ClassOverride(int x) => ((IRoot<int>)new Override()).Read(x);
    public static int ClassHidden(int x) => ((IRoot<int>)new Hidden()).Read(x);
    public static int UnsignedValue(int x) => ((IRoot<uint>)new Unsigned()).Read((uint)x);
    public static int Both(int x)
    {
        var value = new Dual();
        return ((IRoot<int>)value).Read(x) - ((IRoot<uint>)value).Read((uint)x);
    }
    public static int GenericRoot(int x) => ((IRoot<int>)new Plain()).Rank<int>(x, x + 1);
    public static int GenericBranch(int x) => ((IRoot<int>)new Joined()).Rank<int>(x, x + 1);
    public static int Delegate(int x)
    {
        Func<int, int> read = ((IRoot<int>)new Joined()).Read;
        return read(x);
    }
    public static int LocalRoot(int x) => ((IRoot<int>)new Local()).Read(x);
    public static int LocalBranch(int x) => ((IRoot<int>)new Branch()).Read(x);
    public static int LocalDiamond(int x) => ((IRoot<int>)new LocalJoin()).Read(x);

    public static int LocalExplicit(int x) => ((IRoot<int>)new LocalWinner()).Read(x);
    public static int Fill(int x) => ((IAbstract<int>)new Filled()).Adjust(x);
    public static int Reorder(int x) => ((IRoot<int>)new Pair()).Echo(x - 137);
    public static int TextValue(int x) => ((IRoot<string>)new Text()).Echo("value").Length + x;
    public static int GenericText(int x) => ((IRoot<int>)new Joined()).Rank<string>(x, "value");

    public static int InheritedExplicit(int x) => ((IRoot<int>)new Later()).Read(x);
    public static int Remap(int x) => ((IRoot<int>)new Remapped()).Read(x);
    public static int Repeat(int x) => ((IRoot<int>)new Repeated()).Read(x);

    public static int GenericBoth(int x)
    {
        var item = new Dual();
        return ((IRoot<int>)item).Rank<int>(x, x + 1) - ((IRoot<uint>)item).Rank<int>((uint)x, x);
    }

    public static int GenericResult(int x) => ((IRoot<uint>)new Unsigned()).Keep<string>((uint)x, "answer").Length + x;

    private static Func<int, int> retained;
    private static Func<int, string, int> generic;

    public static int Save(int x)
    {
        retained = ((IRoot<int>)new Joined()).Read;
        generic = ((IRoot<int>)new Left()).Rank<string>;
        return x + 3;
    }

    public static int RestoreDelegate(int x)
    {
        GC.Collect();
        return retained(x) - generic(x, "value");
    }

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
