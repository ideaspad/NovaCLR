namespace StaticCases;

public interface IStatic<T>
{
    static abstract T Transform(T value);
    static abstract T Other(T value);
}

public interface IChild<T> : IStatic<T> {}

public struct Dual : IChild<int>, IStatic<uint>
{
    static int IStatic<int>.Transform(int value) => value + 2;
    static uint IStatic<uint>.Transform(uint value) => value + 3;
    public static int Other(int value) => value + 4;
    public static uint Other(uint value) => value + 5;
    public static int Transform(int value) => -value;
}

public sealed class Factory<T> : IChild<T> where T : struct
{
    public static T Transform(T value) => value;
    public static T Other(T value) => value;
}

public static class Entry
{
    static T Invoke<TReceiver, T>(T value) where TReceiver : IChild<T>
        => TReceiver.Transform(value);

    public static int Run(int value) => Invoke<Dual, int>(value) + Invoke<Factory<int>, int>(value);

    static bool Negative<T>(T value) where T : System.Numerics.INumberBase<T> => T.IsNegative(value);

    public static int Numeric(int value) => Negative(value) ? 11 : 22;

    public static void Shape(Dual first, Factory<int> second, IStatic<int> signed, IStatic<uint> unsigned) {}
}

public interface IChoose
{
    static virtual int Select<T>(int value) => -1;
}

public struct Choice : IChoose
{
    static int IChoose.Select<T>(int value) => value + 9;
    public static int Trap<T>(T value) => -2;
}

public static class Generic
{
    private static int Pick<T>(int x) where T : IChoose => T.Select<int>(x) + T.Select<uint>(x);
    public static int Run(int x) => Pick<Choice>(x);
    public static int Next<T, U>(int x) where T : IChoose => T.Select<Cell<U>>(x);
    public static int Expand(int x) => Next<Expanding, int>(x);
}

public struct Cell<T> {}

public struct Expanding : IChoose
{
    static int IChoose.Select<T>(int value) => Generic.Next<Expanding, T>(value);
}

public interface IOperation<T>
{
    static abstract int Read<U>(U item, T x) where U : struct;
    static abstract int Read<U>(T x, U a, U b) where U : struct;
    static abstract int Read<U>(T x, U item) where U : struct;
    static abstract int Verify<U>(int x) where U : ITag<U>;
    static abstract int Raw<U>(int x) where U : unmanaged;
    static virtual int Default<U>(T x) where U : ITag<U> => 17;
    static virtual int Offset(int x) => x + 1;
}

public interface ITag<T> where T : ITag<T> {}
public struct Key : ITag<Key> {}
public struct Reader : IOperation<int>
{
    static int IOperation<int>.Read<U>(U item, int x) => x + 2;
    static int IOperation<int>.Read<U>(int x, U a, U b) => x + 3;
    static int IOperation<int>.Read<U>(int x, U item) => x + 8;
    static int IOperation<int>.Verify<U>(int x) => x + 10;
    static int IOperation<int>.Raw<U>(int x) => x + 11;
}

public interface IBase
{
    static virtual int Select<U>(int x) => x + 4;
}
public interface ILeft : IBase
{
    static int IBase.Select<U>(int x) => x + 5;
}
public interface IRight : IBase
{
    static int IBase.Select<U>(int x) => x + 6;
}
public interface IBoth : ILeft, IRight
{
    static int IBase.Select<U>(int x) => x + 7;
}
public interface IReabstract : ILeft
{
    static abstract int IBase.Select<U>(int x);
}
public interface IRival { }
public struct Diamond : IBoth {}
public struct OneSide : ILeft, IRival {}

public static class Open
{
    private static int Invoke<T>(int x) where T : IOperation<int>
        => T.Read<uint>((uint)x, x) + T.Read<int>(x, x, x) + T.Read<uint>(x, (uint)x) +
           T.Verify<Key>(x) + T.Raw<int>(x) + T.Default<Key>(x) + T.Offset(x);
    public static int Use(int x) => Invoke<Reader>(x);
    private static int Via<T>(int x) where T : IBase => T.Select<long>(x);
    public static int Multiple(int x) => Via<Diamond>(x);
    public static int Single(int x) => Via<OneSide>(x);
}
