public class Root
{
    public virtual int Score(int x) => x + 1;
    public virtual int Score(int x, int y) => x + y;
    public int Plain(int x) => x - 11;
}

public class Middle : Root
{
    public override int Score(int x) => x + 2;
}

public class Inherited : Middle
{
    public override int Score(int x, int y) => x - y;
}

public class Final : Middle
{
    public sealed override int Score(int x) => x + 3;
}

public sealed class Beyond : Final { }

public class Hidden : Middle
{
    public new virtual int Score(int x) => x + 4;
}

public sealed class Leaf : Hidden
{
    public override int Score(int x) => x + 5;
    public int Direct(int x) => base.Score(x);
}

public class NonVirtual : Middle
{
    public new int Score(int x) => x + 6;
}

// Unrelated declarations must not poison an ordinary class slot.
public interface IFace { int Score(int x); }
public interface IDefault { int Score(int x) => x; }
public interface IGeneric<T> { int Score(int x); }
public abstract class AbstractRoot { public abstract int Score(int x); }
public abstract class AbstractGeneric<T> { public abstract int Score(int x); }
public class Generic<T> { public virtual int Score(int x) => x; }
public class GenericMethod { public virtual int Score<T>(int x) => x; }
public class Protected { protected virtual int Score(int x) => x; }
public class Explicit : IFace
{
    public virtual int Score(int x) => x + 7;
    int IFace.Score(int x) => x + 8;
}

public static class DispatchCases
{
    private static int BaseSlot(Root receiver, int x) => receiver.Score(x);
    private static int NewSlot(Hidden receiver, int x) => receiver.Score(x);
    private static int Pair(Root receiver, int x) => receiver.Score(x, 13);
    private static int Plain(Root receiver, int x) => receiver.Plain(x);

    public static int Original(int x) => BaseSlot(new Root(), x);
    public static int Override(int x) => BaseSlot(new Middle(), x);
    public static int Inherit(int x) => BaseSlot(new Inherited(), x);
    public static int Overload(int x) => Pair(new Inherited(), x);
    public static int Sealed(int x) => BaseSlot(new Beyond(), x);
    public static int HiddenBase(int x) => BaseSlot(new Hidden(), x);
    public static int HiddenLeaf(int x) => BaseSlot(new Leaf(), x);
    public static int HiddenNew(int x) => NewSlot(new Hidden(), x);
    public static int OverrideNew(int x) => NewSlot(new Leaf(), x);
    public static int Direct(int x) => new Leaf().Direct(x);
    public static int NonVirtualBase(int x) => BaseSlot(new NonVirtual(), x);
    public static int Ordinary(int x) => Plain(new Middle(), x);
}
