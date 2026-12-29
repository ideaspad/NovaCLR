namespace Projects
{
    public class Router
    {
        private readonly int seed;

        public Router(int x)
        {
#if WEST
            seed = x ^ 79;
#else
            seed = x ^ 13;
#endif
        }

        public virtual int Apply<T>(int value) => unchecked(seed + value);
        public static T Show<T>(T value) => value;
        public virtual T Echo<T>(T value) => value;
        public virtual int Fuse<T>(T first, int second) => unchecked(seed + second);
    }
}

// Same metadata order and MethodDef RIDs. West's Converter has the same
// namespace, name, arity and Invoke slots as the framework delegate.
#if WEST
namespace System
#else
namespace Local
#endif
{
#if ORDINARY
    public sealed class Converter<T, TResult> { }
#else
    public delegate TResult Converter<T, TResult>(T value);
#endif
}

namespace Projects
{
#if SWAPPED
    public delegate T Route<T, TResult>(TResult value);
#elif CONSTRAINED
    public delegate TResult Route<T, TResult>(T value) where T : class;
#else
    public delegate TResult Route<T, TResult>(T value);
#endif
    public delegate TResult Reverse<TResult, T>(T value);
    public delegate int Mark<T>(int value);
    public delegate bool Check<T>(T value);
    public delegate void Record<T>(T value);
    public delegate TResult Duo<T, TOther, TResult>(T first, TOther second);
    public delegate TResult Variant<in T, out TResult>(T value) where T : class;
}
