using System.Reflection;

#if NEWER
[assembly: AssemblyVersion("3.1.0.0")]
#else
[assembly: AssemblyVersion("1.0.0.0")]
#endif

namespace Vessel
{
    public class Container
    {
        public interface IMark { }
        public interface IBlue : IMark { }
        public interface IGreen : IMark { }

        public class Packet : IGreen, IBlue
        {
            public class Seal { }
            private class Secret { }
        }

        private class Hidden
        {
            public class Seal { }
        }

        public class Envelope<T>
        {
            public class Cell<U> { }
            public class Bucket { }
        }

#if NEWER
        public class Extra { }
#endif
    }

    public interface IBasic { }

    internal sealed class Inner
    {
        public class Child { }
    }
}

namespace Other
{
    public interface IMark { }
}
