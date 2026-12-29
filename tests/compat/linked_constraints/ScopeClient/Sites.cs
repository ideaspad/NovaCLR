extern alias remote;
using R = remote::Contracts;

namespace ScopeClient;

public sealed class Derived : R.Native { }

public static class Sites
{
    public static int Direct() => Contracts.Policy.Callback<R.Native>();
    public static int ThroughBase() => Contracts.Policy.Callback<Derived>();
    public static int Wrapped() => Contracts.Policy.Marker<R.Wrapper<R.Native>>();
    public static int Owner() => Contracts.Gate<R.Native>.Read();
    public static Derived Both(Derived value) => Contracts.Gate<R.Native>.Invoke(value);
    public static int Primitive() => Contracts.Policy.Value<int>();
}
