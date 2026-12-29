using System.Reflection;

#if LATER
[assembly: AssemblyVersion("2.2.0.0")]
#else
[assembly: AssemblyVersion("1.0.0.0")]
#endif

namespace Cargo;

public class Box<T> { }
public interface IRoute<T, U> { }
public class Payload { }
public class Crate : IRoute<Box<Payload>, Payload[]>
{
    public class First { }
    public class Second { }
}
