public interface IRoot<T>
{
    int Read(T x) => 17;
    T Echo(T x) => x;
    int Spare(T x) => 23;
    int Rank<U>(T x, U y) => 101;
    U Keep<U>(T x, U y) => y;
}

public interface ILeft<T> : IRoot<T>
{
    int IRoot<T>.Read(T x) => 31;
    int IRoot<T>.Rank<U>(T x, U y) => 103;
}

public interface IRight<T> : IRoot<T> { int IRoot<T>.Read(T x) => 43; }
public interface IJoin<T> : ILeft<T>, IRight<T> { int IRoot<T>.Read(T x) => 59; }
public interface IBackup<T> : IRoot<T> { int IRoot<T>.Spare(T x) => 61; }
public interface IBlocked<T> : IRoot<T> { abstract int IRoot<T>.Read(T x); }
public interface IRestore<T> : IBlocked<T> { int IRoot<T>.Read(T x) => 67; }

public class Plain : IRoot<int> { }
public sealed class Inherited : Plain { }
public class Left : Plain, ILeft<int> { }
public sealed class Joined : IJoin<int> { }
public sealed class Reversed : IRight<int>, ILeft<int>, IJoin<int> { }
public sealed class Restored : IRestore<int> { }
public sealed class Unsigned : IRoot<uint> { }
public sealed class Dual : ILeft<int>, IRight<uint> { }
public sealed class Winner : ILeft<int>, IRight<int> { public int Read(int x) => x + 89; }
public sealed class Explicit : Left, IRoot<int> { int IRoot<int>.Read(int x) => x - 91; }
public class Rebound : Left, IRoot<int> { public virtual int Read(int x) => x + 97; }
public sealed class Override : Rebound { public override int Read(int x) => x - 107; }
public sealed class Hidden : Rebound { public new int Read(int x) => x - 109; }

public interface IAbstract<T> { int Adjust(T x); }
public interface IConcrete<T> : IAbstract<T> { int IAbstract<T>.Adjust(T x) => 113; }
public sealed class Filled : IConcrete<int> { }
public interface IOrder<X, Y> : IRoot<Y> { Y IRoot<Y>.Echo(Y x) => x; }
public sealed class Pair : IOrder<string, int> { }
public sealed class Text : IRoot<string> { }

public class Earlier : IRoot<int> { int IRoot<int>.Read(int x) => x + 157; }
public sealed class Later : Earlier, IJoin<int> { }
public sealed class Remapped : Earlier, IJoin<int> { public int Read(int x) => x - 163; }
public sealed class Repeated : Earlier, IRoot<int> { int IRoot<int>.Read(int x) => x + 167; }
