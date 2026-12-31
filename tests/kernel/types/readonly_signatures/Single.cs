namespace Positions;

public ref struct Frozen
{
    public readonly ref readonly int Value;
    public Frozen(ref int x) => Value = ref x;
}

public ref struct Fixed
{
    public readonly ref int Value;
    public Fixed(ref int x) => Value = ref x;
}

public ref struct Readable
{
    public ref readonly int Value;
    public Readable(ref int x) => Value = ref x;
}

public static class UseFields
{
    public static int Read(int x)
    {
        var item = new Frozen(ref x);
        return item.Value * 3;
    }
    public static int FixedWrite(int x)
    {
        var item = new Fixed(ref x);
        item.Value += 7;
        return x;
    }
    public static int Rebind(int x)
    {
        int y = x - 5;
        var item = new Readable(ref x);
        item.Value = ref y;
        return item.Value;
    }
}
