#if FORWARDING
using System.Runtime.CompilerServices;

[assembly: TypeForwardedTo(typeof(Contracts.Policy))]
[assembly: TypeForwardedTo(typeof(Contracts.Gate<>))]
#else
namespace Contracts;

// The caller references the facade. Only the forwarded definition supplies
// the actual constraints, so no call can rely on a cached compile-time check.
public static class Policy
{
    public static int Callback<T>() => throw new System.NotSupportedException();
    public static int Marker<T>() => throw new System.NotSupportedException();
    public static int Value<T>() => throw new System.NotSupportedException();
}

public static class Gate<T>
{
    public static int Read() => throw new System.NotSupportedException();
    public static U Invoke<U>(U value) => throw new System.NotSupportedException();
}
#endif
