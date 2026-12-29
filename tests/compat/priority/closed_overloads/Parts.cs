using System.Reflection;
#if NEW
[assembly: AssemblyVersion("2.1.0.0")]
#else
[assembly: AssemblyVersion("1.0.0.0")]
#endif
namespace Fleet;
public class Hub
{
    public interface IMarker { }
    public class Base : IMarker { }
    public class Mid : Base { }
    public sealed class Left : Mid { }
    public sealed class Right { }
    public sealed class Wrap<T> { }
    public interface IPair<T, U> { }
}
