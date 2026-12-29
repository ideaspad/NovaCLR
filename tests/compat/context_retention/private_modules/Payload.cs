using System.Reflection;

#if OLDER
[assembly: AssemblyVersion("1.0.0.0")]
#else
[assembly: AssemblyVersion("2.1.0.0")]
#endif

namespace Depot;

public class Parcel
{
    public class Receipt { }
    private class Hidden { }
}
