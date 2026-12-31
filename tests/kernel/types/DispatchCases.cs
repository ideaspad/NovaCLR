namespace DispatchCases;

public interface ILeft { int Read(int value); }
public interface IRight { int Read(int value); }
public interface IFactory { static abstract int Create(int value); }
public interface IDefault { int Read(int value) => value; }
public interface IValue<T> { T Read(T value); }
public interface IInherited { int Read(int value); }

public class Base : ILeft, IRight
{
    public virtual int Read(long value) => -1;
    public virtual int Read(int value) => value + 1;
    int IRight.Read(int value) => value + 2;
}

public class Derived : Base { public override int Read(int value) => value + 3; }
public class Hidden : Derived { public new virtual int Read(int value) => value + 4; }
public class Last : Hidden { public sealed override int Read(int value) => value + 5; }
public class Inherited : Base, IInherited {}
public class DefaultOnly : IDefault {}
public interface IFirst : IDefault { int IDefault.Read(int value) => value + 10; }
public interface ISecond : IDefault { int IDefault.Read(int value) => value + 11; }
public class Diamond : IFirst, ISecond
{
    public int Read(int value) => value + 12;
}

public class Both : IValue<int>, IValue<uint>
{
    int IValue<int>.Read(int value) => value + 7;
    uint IValue<uint>.Read(uint value) => value + 8;
}

public struct Counter : ILeft, IFactory
{
    public int Count;
    public int Read(int value) => Count += value;
    public static int Create(int value) => value + 6;
}
