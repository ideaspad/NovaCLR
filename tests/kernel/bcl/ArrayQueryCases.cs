using System;

namespace Independent
{
    public class Base { }
    public sealed class Leaf : Base { }

    public static class Identity
    {
        static int Compare<T>(T[] vector) => vector.GetType() != typeof(T[]) ? 1 : 0;

        public static int Exact(int x) => x + Compare(new Leaf[2]);
        public static int Covariant(int x) => x + Compare<Base>(new Leaf[2]);
        public static int Foreign(int x) => x + Compare<object>(new Base[2]);

        public static int Combined(int x) =>
            x + 2 * Compare<Base>(new Base[3]) + Compare<Base>(new Leaf[3]);

        public static int Null(int x)
        {
            try { return Compare<Base>(null); }
            catch (NullReferenceException) { return x + 3; }
        }
    }
}
