public interface IRoot<T>
{
    int Read(T x) => 17;
    T Echo(T x) => x;
    int Rank<U>(T x, U y) => 19;
    int Spare(T x) => 23;
}

public interface ILocal<T> : IRoot<T> { int IRoot<T>.Read(T x) => 29; }
public interface IAbstract<T> { int Adjust(T x); }
public sealed class Plain : IRoot<int> { }
public sealed class Local : ILocal<int> { }
public sealed class Unsigned : IRoot<uint> { }
