using System.Reflection;

#if FRESH
[assembly: AssemblyVersion("3.1.0.0")]
#else
[assembly: AssemblyVersion("1.0.0.0")]
#endif

namespace Freight;

public class Outer
{
    public class Packet
    {
        public class Label { }
        private class Detail { }
        public static int Echo(int x) => x;
    }

    public class Route { }
    public class ROUTE { }
    public ref struct Window { }
}
