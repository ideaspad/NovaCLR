namespace Across;

public class Root
{
    public virtual int Read(int x) => unchecked(x + 11);
    public int Inherited(int x) => unchecked(x * 3 + Read(x));
    public virtual int Transform<U>(U value, int x) => unchecked(x + 27);
}

public class Branch : Root
{
    public override int Read(int x) => unchecked(x ^ 117);
    public override int Transform<U>(U value, int x) => unchecked(x + 37);
}

public class NewSlot : Root
{
    public new virtual int Read(int x) => unchecked(x + 61);
}

public static class Forward
{
    public static int Read<T>(T value, int x) where T : Root => value.Read(x);
    public static int Inherited<T>(T value, int x) where T : Root => value.Inherited(x);
}
