namespace Initializers;

public sealed class Explicit : IDefault<int>
{
    public int Run(int x) => x + Log.Count;
}

public sealed class Inherited<T> : IDefault<T> {}

public sealed class Child : Parent<int>
{
    static Child() => Log.Order = 10 * Log.Order + 1;
}

public static class Entry
{
    public static int NullCall(int x)
    {
        IDefault<int> view = x < 0 ? new Inherited<int>() : null;
        try { return view.Run(x); }
        catch (System.NullReferenceException) { return x + 100 * Log.Count; }
    }
    public static int Override(int x) => ((IDefault<int>)new Explicit()).Run(x);
    public static int DefaultInt(int x) => ((IDefault<int>)new Inherited<int>()).Run(x);
    public static int DefaultUInt(int x) => ((IDefault<uint>)new Inherited<uint>()).Run(x);
    public static int NewChild(int x) => new Child().Run(x);

    public static int BoxOnly(int x)
    {
        IRun box = default(Stamp<object>);
        return box == null ? -1 : 100 * Log.Count + x;
    }

    public static int Direct(int x) => default(Stamp<int>).Run(x);
    public static int Boxed(int x) => ((IRun)default(Stamp<string>)).Run(x);

    private static int Via<T>(ref T value, int x) where T : struct, IRun => value.Run(x);

    public static int Constrained(int x)
    {
        Stamp<uint> value = default;
        return Via(ref value, x);
    }

    public static int Relax(int x) => default(Relaxed<uint>).Run(x);
    public static int Read(int x) => default(Relaxed<uint>).Read(x);
    public static int Int(int x) => Stamp<int>.Add(x);
    public static int UInt(int x) => Stamp<uint>.Add(x);
    public static int Text(int x) => Stamp<string>.Add(x);
    public static int Object(int x) => Stamp<object>.Add(x);
    public static int Count(int x) => Log.Count + x;
}
