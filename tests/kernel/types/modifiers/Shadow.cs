// An ordinary same-named type has no authority to define the runtime marker.
namespace System.Runtime.InteropServices
{
    public sealed class InAttribute : System.Attribute { }
}

namespace Shadow
{
    public delegate int Read(in int x);
}
