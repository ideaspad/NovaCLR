extern alias Twin;

using System;
using System.Reflection;
using Transit;
using Other = Twin::Transit;

sealed class Local : Worker
{
    public Local(int value) : base(value + 89) { }
    public override int Step(int x) => x * 97;
    public int Direct(int x) => base.Route<int>(x);
    public int Address(int x) => new Func<int, int>(base.Route<int>)(x);
    public int DirectStamp(int x) => base.Stamp<string>(x);
}

public static class RouterApp
{
    public static int Ordinary(int x)
    {
        Worker w = new Revised(x);
        IRoute<int> face = w;
        return w.Route(x) - face.Route(x - 1);
    }

    public static int Generic(int x)
    {
        var w = new Worker(x);
        return w.Route<int>(x);
    }

    public static int Override(int x)
    {
        Worker w = new Revised(x);
        return w.Route<int>(x) * 5 - w.Route(x);
    }

    public static int Interface(int x)
    {
        IRoute<int> face = new Revised(x);
        return face.Route<int>(x) - face.Route(x);
    }

    public static int Distinct(int x)
    {
        var w = new Revised(x);
        IRoute<int> face = w;
        return w.Route(x) * 7 + w.Route<int>(x) - face.Route<int>(x + 1) * 11 - face.Route(x - 1);
    }

    public static int Mixed(int x)
    {
        IRoute<int> face = new Revised(x);
        return face.Join(x - 1, "value", x + 1) - face.Join(2, x, 3);
    }

    public static int Narrow(int x)
    {
        IRoute<string> face = new TextWorker();
        return face.Route<string>("v") * 5 - face.Route("v") + face.Join("a", x, 3);
    }

    public static int Named(int x)
    {
        var w = new Worker(x);
        return w.Echo<int>(x + 1) + w.Echo<string>("text").Length;
    }

    public static int Multiple(int x)
    {
        var w = new Revised(x);
        return w.Stamp<int>(x) * 3 - w.Stamp<string>(x - 1) + w.Reference<string>(x + 1);
    }

    public static int Hidden(int x)
    {
        Shadow shadow = new Alternate(x);
        Worker original = shadow;
        IRoute<int> face = shadow;
        return shadow.Route<int>(x) - original.Route<int>(x) * 5 + face.Route<int>(x);
    }

    public static int Reenter(int x)
    {
        Worker w = new Local(x);
        return w.Stamp<string>(x + 1) - w.Route<int>(x);
    }

    public static int Direct(int x)
    {
        var w = new Local(x);
        return w.Direct(x) + w.DirectStamp(x) - w.Route<int>(x - 1);
    }

    public static int DirectAddress(int x)
    {
        var w = new Local(x);
        return w.Address(x) * 13 - w.Direct(x) + w.Route<int>(x);
    }

    public static int ClassDelegate(int x)
    {
        Worker w = new Revised(x);
        var generic = new Func<int, int>(w.Route<int>);
        var ordinary = new Func<int, int>(w.Route);
        return generic(x) - ordinary(x + 1) + (generic == ordinary ? 101 : 103);
    }

    public static int InterfaceDelegate(int x)
    {
        IRoute<int> face = new Revised(x);
        var generic = new Func<int, int>(face.Route<int>);
        var ordinary = new Func<int, int>(face.Route);
        return ordinary(x - 1) * 3 + generic(x + 1);
    }

    public static int Equal(int x)
    {
        Worker w = new Revised(x);
        IRoute<int> face = w;
        var a = new Func<int, int>(face.Route<int>);
        var b = new Func<int, int>(w.Route<int>);
        return a(x) - b(x) + (a == b ? 107 : 109);
    }

    public static int Different(int x)
    {
        Worker w = new Revised(x);
        var a = new Func<int, int>(w.Stamp<int>);
        var b = new Func<int, int>(w.Stamp<string>);
        return a(x) + b(x + 1) + (a != b ? 113 : 127);
    }

    public static int ReturnArgument(int x)
    {
        Worker w = new Revised(x);
        var f = new Func<int, int>(w.Echo<int>);
        return f(x) + w.Echo<int>(x - 1);
    }

    public static int Alias(int x)
    {
        Worker first = new Revised(x);
        Other.Worker second = new Other.Revised(x);
        return first.Route<int>(x) * 3 - second.Route<int>(x);
    }

    public static int TwinOnly(int x)
    {
        Other.IRoute<int> face = new Other.Worker(x);
        return face.Route<int>(x + 1);
    }

    public static int WrongImage(int x)
    {
        object ob = new Other.Worker(x);
        try { return ((IRoute<int>)ob).Route<int>(x); }
        catch (InvalidCastException) { return ((Other.IRoute<int>)ob).Route<int>(x + 1); }
    }

    private static Func<int, int>? _first;
    private static Func<int, int>? _second;

    public static int Save(int x)
    {
        Worker w = new Revised(x);
        _first = new Func<int, int>(w.Stamp<int>);
        _second = new Func<int, int>(w.Stamp<string>);
        return _first(x) + _second(x - 7);
    }

    public static int Restore(int x)
    {
        GC.Collect();
        return _first!(x - 1) * 7 - _second!(x);
    }

    public static int SaveInterface(int x)
    {
        IRoute<int> face = new Local(x);
        _first = new Func<int, int>(face.Route<int>);
        _second = new Func<int, int>(face.Route);
        return _first(x) - _second(x - 11);
    }

    public static int RestoreInterface(int x) => Restore(x + 17);

    public static int Recover(int x)
    {
        IRoute<int>? face = x == 131 ? new Worker(x) : null;
        try { return face!.Route<int>(x); }
        catch (NullReferenceException) { return new Worker(x).Route<int>(x + 1); }
    }

    public static int SameArity(int x)
    {
        Worker w = new Revised(x);
        IRoute<int> face = w;
        return w.Apply<int>(x) * 3 - face.Apply<int>(x) + w.Apply<string>("v") * 5 - w.Apply<string>(x - 1);
    }

    public static int DifferentSlot(int x)
    {
        Worker w = new Revised(x);
        IRoute<int> face = w;
        var f = new Func<int, int>(face.Apply<int>);
        var g = new Func<int, int>(w.Apply<int>);
        return f(x) - g(x + 1) + (f == g ? 173 : 179);
    }

    public static int Abstract(int x)
    {
        Template item = new Concrete(x);
        var f = new Func<int, int>(item.Compute<int>);
        return item.Compute<int>(x) + f(x - 1) - item.Compute<string>("v");
    }

    public static int AddressFirst(int x)
    {
        Worker w = new Local(x);
        var f = new Func<int, int>(w.Route<int>);
        return f(x) + w.Route<int>(x + 1) - new Local(x - 1).Direct(x);
    }

    public static int CallFirst(int x)
    {
        Worker w = new Local(x);
        var direct = w.Route<int>(x);
        var f = new Func<int, int>(w.Route<int>);
        return direct - f(x + 1) + new Local(x - 1).Address(x);
    }

    public static int InterfaceFirst(int x)
    {
        IRoute<int> face = new Revised(x);
        var normal = face.Route<int>(x);
        var f = new Func<int, int>(face.Route<int>);
        return normal + f(x - 1);
    }

    public static int SaveTwin(int x)
    {
        Worker w = new Revised(x);
        Other.Worker a = new Other.Revised(x - 1);
        _first = new Func<int, int>(w.Route<int>);
        _second = new Func<int, int>(a.Route<int>);
        return _first(x - 1) - _second(x);
    }

    public static int RestoreTwin(int x) => Restore(x + 181);

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        foreach (var method in typeof(RouterApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            if (args.Length != 0) { Sites.Read(method); continue; }
            int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
            var f = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine("RouterApp\t" + method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, f.Invoke)));
        }
        if (args.Length != 0)
        {
            foreach (var method in typeof(Local).GetMethods(BindingFlags.Public | BindingFlags.Instance |
                                                            BindingFlags.DeclaredOnly))
                Sites.Read(method);
            Sites.Metadata();
        }
    }
}
