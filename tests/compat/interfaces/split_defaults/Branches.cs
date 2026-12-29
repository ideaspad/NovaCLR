// The first declaration and body intentionally share their RIDs with IRoot.Read.
public interface ILeft<T> : ILocal<T>
{
    int IRoot<T>.Read(T x) => 31;
    int IRoot<T>.Rank<U>(T x, U y) => 37;
    U Forward<U>(T x, U y) => y;
}

public interface IRight<T> : IRoot<T> { int IRoot<T>.Read(T x) => 41; }
public interface IJoin<T> : ILeft<T>, IRight<T> { int IRoot<T>.Read(T x) => 43; }
public interface IBlocked<T> : IRoot<T> { abstract int IRoot<T>.Read(T x); }
public interface IRestore<T> : IBlocked<T> { int IRoot<T>.Read(T x) => 47; }
public interface IBackup<T> : IRoot<T> { int IRoot<T>.Spare(T x) => 53; }
public interface IOrder<X, Y> : IRoot<Y> { Y IRoot<Y>.Echo(Y x) => x; }
public interface IFilled<T> : IAbstract<T> { int IAbstract<T>.Adjust(T x) => 59; }
public interface IAnother<T> { int Read(T x) => 61; }
public interface ISplit<T> : IAnother<T>, IRoot<T> { int IAnother<T>.Read(T x) => 67; }

public class Left : ILeft<int> { }
public sealed class Leaf : Left { }
public sealed class Joined : IJoin<int> { }
public sealed class Restored : IRestore<int> { }
public sealed class Pair : IOrder<string, int> { }
public sealed class Filled : IFilled<int> { }
public sealed class Dual : ILeft<int>, IRight<uint> { }
public sealed class Split : ISplit<int> { }
public sealed class Winner : ILeft<int>, IRight<int> { public int Read(int x) => x + 71; }
public sealed class Remap : Left, IJoin<int> { int IRoot<int>.Read(int x) => x - 73; }
