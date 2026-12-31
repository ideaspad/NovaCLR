namespace TransferOrder;

public static class FactoryProbes
{
    private sealed class Leaf { }

    private static Leaf[] Equal(int n)
    {
        if (n == 0) return new Leaf[3];
        return new Leaf[3];
    }

    private static Leaf[] Vary(int n)
    {
        if (n == 0) return new Leaf[3];
        return new Leaf[4];
    }

    private static Leaf[] Optional(int n)
    {
        if (n == 0) return null;
        return new Leaf[3];
    }

    private static object[] Different(int n)
    {
        if (n == 0) return new Leaf[3];
        return new object[3];
    }

    private static object[] Cycle(int n)
    {
        object[] items = new object[3];
        while (--n > 0)
            items = new Leaf[3];
        return items;
    }

    private static object[] Cases(int n)
    {
        switch (n)
        {
            case 0: return new Leaf[3];
            case 1: return new Leaf[4];
            case 2: return new Leaf[5];
            case 3: return new object[3];
            case 4: return new Leaf[6];
            default: return new Leaf[7];
        }
    }

    private static void Redirect(ref object[] items) => items = new Leaf[3];

    private static object[] Exposed(int n)
    {
        var items = new object[n];
        Redirect(ref items);
        return items;
    }

    private static Leaf[] Protected(int n)
    {
        try { return new Leaf[n]; }
        finally { System.GC.Collect(); }
    }

    private static Leaf[] Dynamic(int n) => new Leaf[n];
    private static object[] Input(object[] items) => items;
    private static object[] Failed(int n) => throw new System.Exception();
    private static T[] Make<T>(int n) => new T[3];

    public static int Same(int n) => Equal(n).Length;
    public static int Lengths(int n) => Vary(n).Length;
    public static int Nulls(int n) => Optional(n)?.Length ?? -1;
    public static int Covariant(int n) => Different(n).Length;
    public static int Loop(int n) => Cycle(n).Length;
    public static int Switch(int n) => Cases(n).Length;
    public static int Address(int n) => Exposed(n).Length;
    public static int Cleanup(int n) => Protected(n).Length;
    public static int Parameter(int n) => Dynamic(n).Length;
    public static int Incoming(int n) => Input(new Leaf[n]).Length;
    public static int NoReturn(int n) => Failed(n).Length;
    public static int ClosedA(int n) => Make<Leaf>(n).Length;
    public static int ClosedB(int n) => Make<object>(n).Length;
}
