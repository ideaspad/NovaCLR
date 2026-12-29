namespace Shared { public struct Tag { } }

namespace Pipeline
{
    public class Step<T, U> : Contracts.Root<(U, T), (T, U)?> { }
}
