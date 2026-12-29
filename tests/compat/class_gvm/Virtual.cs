public class Root
{
    public virtual int Read<T>(T value, int x) where T : struct => x + 1;
    public virtual int Read<T>(T value, uint x) where T : struct => (int)x + 2;
    public virtual T Pick<T>(T first, T second) => first;
}

public class Middle : Root
{
    public override int Read<T>(T value, int x) => x + 3;
    public override T Pick<T>(T first, T second) => second;
}

public sealed class Inherited : Middle { }

public class Hidden : Middle
{
    public new virtual int Read<T>(T value, int x) => x + 4;
    public override int Read<T>(T value, uint x) => (int)x + 5;
}

public sealed class Leaf : Hidden
{
    public sealed override int Read<T>(T value, int x) => x + 6;
    public int Direct(int x) => base.Read<int>(x, x);
}

public abstract class Required : Middle
{
    public abstract override int Read<T>(T value, int x);
}

public sealed class Complete : Required
{
    public override int Read<T>(T value, int x) => x + 7;
}

public static class VirtualCases
{
    private static int Original(Root value, int x) => value.Read<int>(x, x);
    private static int NewSlot(Hidden value, int x) => value.Read<int>(x, x);
    private static int Unsigned(Root value, int x) => value.Read<int>(x, (uint)x);
    private static int Abstract(Required value, int x) => value.Read<int>(x, x);
    private static T Forward<T>(Root value, T first, T second) => value.Pick<T>(first, second);

    public static int Override(int x) => Original(new Middle(), x);
    public static int Inherit(int x) => Original(new Inherited(), x);
    public static int HiddenPair(int x)
    {
        var value = new Leaf();
        return Original(value, x) + 3 * NewSlot(value, x);
    }
    public static int Overload(int x) => Unsigned(new Leaf(), x);
    public static int Direct(int x) => new Leaf().Direct(x);
    public static int Reabstract(int x) => Abstract(new Complete(), x) + 3 * Original(new Complete(), x);
    public static int TwoTypes(int x)
    {
        var value = new Inherited();
        return Forward(value, 9, x) + 3 * Forward(value, "one", "longer").Length;
    }
    public static int Reversed(int x)
    {
        Root value = new Middle();
        return Forward(value, "one", "longer").Length + 3 * Forward(value, x, 9);
    }
    public static int TextOnly(int x) => x + Forward(new Middle(), "one", "longer").Length;
    public static int Narrow(int x) =>
        Forward(new Middle(), (short)9, (short)x) + 3 * Forward(new Middle(), (ushort)9, (ushort)x);
    public static int Null(int x)
    {
        try { return Original(null, x); }
        catch (System.NullReferenceException) { return x + 13; }
    }
}

public interface IView
{
    int Read<T>(T value, int x) where T : struct;
    int Read<T>(T value, uint x) where T : struct;
    T Pick<T>(T first, T second);
}

public interface IAnother
{
    int Read<T>(T value, int x) where T : struct;
}

public class Reader : IView
{
    public virtual int Read<T>(T value, int x) where T : struct => x + 11;
    public virtual int Read<T>(T value, uint x) where T : struct => (int)x + 12;
    public virtual T Pick<T>(T first, T second) => first;
}

public class ReaderChild : Reader
{
    public override int Read<T>(T value, int x) => x + 13;
    public override T Pick<T>(T first, T second) => second;
}

public class ReaderShadow : ReaderChild
{
    public new virtual int Read<T>(T value, int x) where T : struct => x + 14;
}

public sealed class ReaderRebound : ReaderShadow, IView
{
    public override int Read<T>(T value, int x) => x + 15;
}

public class ExplicitReader : ReaderChild, IView, IAnother
{
    int IView.Read<T>(T value, int x) => x + 16;
    int IView.Read<T>(T value, uint x) => (int)x + 17;
    int IAnother.Read<T>(T value, int x) => x + 18;
    T IView.Pick<T>(T first, T second) => first;
}

public sealed class ExplicitChild : ExplicitReader
{
    public override int Read<T>(T value, int x) => x + 19;
    public override T Pick<T>(T first, T second) => second;
}

public interface IDefault
{
    int Value<T>(T value, int x) where T : struct => x + 21;
}

public interface ISpecific : IDefault
{
    int IDefault.Value<T>(T value, int x) => x + 22;
}

public sealed class DefaultReader : IDefault { }
public interface IMarker { }
public interface IAlternative : IDefault
{
    int IDefault.Value<T>(T value, int x) => x + 24;
}
public interface IReabstract : ISpecific
{
    abstract int IDefault.Value<T>(T value, int x);
}
public sealed class SpecificReader : ISpecific, IMarker { }
public sealed class ConcreteReader : ISpecific
{
    public int Value<T>(T value, int x) where T : struct => x + 23;
}

public static class InterfaceCases
{
    private static int Signed(IView value, int x) => value.Read<int>(x, x);
    private static int Unsigned(IView value, int x) => value.Read<int>(x, (uint)x);
    private static int Another(IAnother value, int x) => value.Read<int>(x, x);
    private static T Pass<T>(IView value, T first, T second) => value.Pick<T>(first, second);
    private static int Default(IDefault value, int x) => value.Value<int>(x, x);

    public static int Implicit(int x) => Signed(new Reader(), x) + 3 * Signed(new ReaderChild(), x);
    public static int Rebound(int x) => Signed(new ReaderShadow(), x) + 3 * Signed(new ReaderRebound(), x);
    public static int Twin(int x)
    {
        var r = new ExplicitReader();
        return Signed(r, x) + 3 * Unsigned(r, x) + 9 * Another(r, x);
    }
    public static int InheritedExplicit(int x)
    {
        var r = new ExplicitChild();
        return Signed(r, x) + 3 * Another(r, x) + 9 * r.Read<int>(x, x);
    }
    public static int SharedSpec(int x) =>
        Pass(new ReaderChild(), 3, x) + 3 * Pass(new ExplicitChild(), "x", "long").Length;
    public static int NarrowSpec(int x) =>
        Pass(new ReaderChild(), (short)1, (short)x) + 3 * Pass(new ReaderChild(), (ushort)1, (ushort)x);
    public static int DefaultBody(int x) => Default(new DefaultReader(), x);
    public static int SpecificBody(int x) => Default(new SpecificReader(), x);
    public static int ConcreteBody(int x) => Default(new ConcreteReader(), x);
    public static int Caught(int x)
    {
        try { return SpecificBody(x); }
        catch (System.Runtime.AmbiguousImplementationException) { return x + 41; }
        catch (System.EntryPointNotFoundException) { return x + 42; }
    }
    public static int NullView(int x)
    {
        try { return Signed(null, x); }
        catch (System.NullReferenceException) { return x + 32; }
    }
}
