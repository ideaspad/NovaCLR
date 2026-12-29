// Same namespaces and metadata names as the framework, different assembly.
namespace System
{
    public struct ValueTuple<T, U> { }
    public struct Nullable<T> where T : struct { }
}
