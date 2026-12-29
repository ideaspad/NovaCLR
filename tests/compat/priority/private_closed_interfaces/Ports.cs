using System.Reflection;

#if UPDATE
[assembly: AssemblyVersion("2.2.0.0")]
#else
[assembly: AssemblyVersion("1.0.0.0")]
#endif

namespace Depot;

public class Hub
{
    public interface IPair<T, U> { }
    public interface ITag<T> { }
    public interface IBox<T> : ITag<T[]> { }
    public class Box<T> { }
}

public class Cargo { }
public class Stamped<T> : Hub.IPair<T, Cargo>, Hub.ITag<T[]> { }
public class Basic : Hub.ITag<Cargo> { }

#if MIXED
// The default context calls Channel while the private loader independently
// projects the same two closed contracts through this non-generic subclass.
public sealed class Seat : Projected.Channel<int, string>
{
    public Seat(int key) : base(key, "seat", 0) { }
}
#endif
