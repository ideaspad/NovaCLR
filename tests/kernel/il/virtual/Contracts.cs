namespace CrossFrame;

public interface IWriter
{
#if CONTRACT
    int Put(out int slot, int value);
#else
    int Put(ref int slot, int value);
#endif
}

public class Parent : IWriter
{
#if CONTRACT
    public virtual int Put(out int slot, int value)
#else
    public virtual int Put(ref int slot, int value)
#endif
    {
        slot = value + 11;
        return 4;
    }
}

public sealed class Child : Parent
{
#if CONTRACT
    public override int Put(out int slot, int value)
#else
    public override int Put(ref int slot, int value)
#endif
    {
#if READS
        int old = slot;
        slot = value - 5;
        return old;
#elif PARTIAL
        if (value < 0) return 7;
        slot = value - 5;
        return 2;
#else
        slot = value - 5;
        if (value == 13) throw null;
        return 2;
#endif
    }
}

public readonly struct Parcel : IWriter
{
#if CONTRACT
    public int Put(out int slot, int value)
#else
    public int Put(ref int slot, int value)
#endif
    {
        slot = value + 123;
        return 8;
    }
}
