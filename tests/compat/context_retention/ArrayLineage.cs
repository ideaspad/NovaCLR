#if ALIASES
extern alias Old;
extern alias Current;
extern alias Twin;
#endif
using System;
using System.Runtime.CompilerServices;

#if BRIDGE
[assembly: TypeForwardedTo(typeof(Family.Root))]
[assembly: TypeForwardedTo(typeof(Family.Middle))]
[assembly: TypeForwardedTo(typeof(Family.Leaf))]
[assembly: TypeForwardedTo(typeof(Family.Sibling))]
[assembly: TypeForwardedTo(typeof(Family.Flag))]
#elif DEFINITIONS
namespace Family
{
    public interface Flag { }
    public class Root : Flag { }
    public class Middle : Root { }
    public class Leaf : Middle
    {
        static Leaf() { Recorder.Count++; }
    }
    public class Sibling : Root { }
    public static class Recorder
    {
        public static int Count;
#if MODULE_INIT
        [ModuleInitializer]
        public static void Initialize() => Count++;
#endif
    }

    public static class Owner
    {
        public static int Warm(int x) => x ^ Array.Empty<Leaf>().Length;

        public static int Allocation(int x)
        {
            Root[] parent = new Leaf[2];
            var value = new Leaf();
            parent[0] = value;
            int flags = ReferenceEquals(parent[0], value) ? 1 : 0;
            try { parent[0] = new Sibling(); }
            catch (ArrayTypeMismatchException) { flags |= 2; }
            GC.Collect();
            if (ReferenceEquals(parent[0], value) && parent is Middle[]) flags |= 4;
            if (parent.GetType() == typeof(Leaf[]) && parent is not Sibling[] && Recorder.Count == 1) flags |= 8;
            return x ^ flags;
        }

        public static int Lazy(int x)
        {
            int before = Recorder.Count;
            Root[] item = Array.Empty<Leaf>();
            int flags = Recorder.Count == before ? 1 : 0;
            if (item is Leaf[] && item is Flag[]) flags |= 2;
            if (!ReferenceEquals(item, Array.Empty<Root>())) flags |= 4;
            if (item.Length == 0 && item.GetType() == typeof(Leaf[])) flags |= 8;
            return x ^ flags;
        }
    }
}
#endif

#if CALLER
namespace Samples
{
    using Family;
#if ORIGINAL
    public static class Direct
#elif LOCAL
    public static class Local
#else
    public static class Forwarded
#endif
    {
        private static T[] Read<T>() where T : class => Array.Empty<T>();
        private static Root[] Widen(Leaf[] child) => child;
        public static int Warm(int x) => x ^ Array.Empty<Leaf>().Length;

        public static int Repeat(int x)
        {
            var first = Array.Empty<Root>();
            var second = Read<Root>();
            int flags = first.Length == 0 && ReferenceEquals(first, second) ? 1 : 0;
            if (!ReferenceEquals(first, Read<Middle>())) flags |= 2;
            if (!ReferenceEquals(first, Array.Empty<object>())) flags |= 4;
            GC.Collect();
            if (ReferenceEquals(second, Array.Empty<Root>()) && second.GetType() == typeof(Root[])) flags |= 8;
            return x ^ flags;
        }

        public static int Covariance(int x)
        {
            Root[] parent = Widen(Read<Leaf>());
            object[] objects = parent;
            int flags = objects is Leaf[] && objects is Middle[] ? 1 : 0;
            if (objects is Root[] && objects is not Sibling[]) flags |= 2;
            if (objects.GetType() == typeof(Leaf[]) && ReferenceEquals(parent, Array.Empty<Leaf>())) flags |= 4;
            GC.Collect();
            if (objects is Flag[] && !ReferenceEquals(objects, Array.Empty<Root>())) flags |= 8;
            return x ^ flags;
        }

        public static int Reject(int x)
        {
            object[] parent = Array.Empty<Root>();
            int flags = parent is not Middle[] && parent is not Leaf[] ? 1 : 0;
            try { parent[0] = new object(); }
            catch (IndexOutOfRangeException) { flags |= 2; }
            if (parent is Flag[] && parent.GetType() == typeof(Root[])) flags |= 4;
            if (Array.Empty<Flag>() is not Root[]) flags |= 8;
            return x ^ flags;
        }

        public static int Narrow(int x)
        {
            object[] parent = Array.Empty<Root>();
            object[] child = Array.Empty<Leaf>();
            int flags = ReferenceEquals((Middle[])child, child) ? 1 : 0;
            if (ReferenceEquals((Root[])child, child)) flags |= 2;
            try { return ((Leaf[])parent).Length; }
            catch (InvalidCastException) { flags |= 4; }
            if (ReferenceEquals((Flag[])child, child)) flags |= 8;
            return x ^ flags;
        }
    }
}
#endif

#if ALIASES
namespace Samples
{
    public static class Aliases
    {
        public static int Shared(int x)
        {
            object[] old = Array.Empty<Old::Family.Leaf>();
            object[] current = Array.Empty<Current::Family.Leaf>();
            int flags = ReferenceEquals(old, current) ? 1 : 0;
            if (old is Current::Family.Root[] && current is Old::Family.Middle[]) flags |= 2;
            if (old is Current::Family.Flag[] && current is Old::Family.Root[]) flags |= 4;
            GC.Collect();
            if (old.GetType() == typeof(Current::Family.Leaf[]) && current.GetType() == typeof(Old::Family.Leaf[]))
                flags |= 8;
            return x ^ flags;
        }

        public static int Separate(int x)
        {
            object[] first = Array.Empty<Current::Family.Leaf>();
            object[] twin = Array.Empty<Twin::Family.Leaf>();
            int flags = ReferenceEquals(first, twin) ? 0 : 1;
            if (first is not Twin::Family.Root[] && twin is not Current::Family.Root[]) flags |= 2;
            if (first is not Twin::Family.Flag[] && twin is not Old::Family.Middle[]) flags |= 4;
            GC.Collect();
            if (twin is Twin::Family.Root[] && twin.GetType() != first.GetType()) flags |= 8;
            return x ^ flags;
        }
    }
}
#endif

#if REFERENCE
public static class Reference
{
    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Console.WriteLine(Family.Owner.Lazy(0));
        Console.WriteLine(Samples.Local.Repeat(0));
        Console.WriteLine(Samples.Local.Covariance(0));
        Console.WriteLine(Samples.Local.Reject(0));
        Console.WriteLine(Samples.Local.Narrow(0));
        Console.WriteLine(Samples.Direct.Repeat(0));
        Console.WriteLine(Samples.Direct.Covariance(0));
        Console.WriteLine(Samples.Direct.Reject(0));
        Console.WriteLine(Samples.Direct.Narrow(0));
        Console.WriteLine(Samples.Forwarded.Repeat(0));
        Console.WriteLine(Samples.Forwarded.Covariance(0));
        Console.WriteLine(Samples.Forwarded.Reject(0));
        Console.WriteLine(Samples.Forwarded.Narrow(0));
        Console.WriteLine(Samples.Aliases.Shared(0));
        Console.WriteLine(Samples.Aliases.Separate(0));
        Console.WriteLine(Family.Recorder.Count);
        Console.WriteLine(Family.Owner.Allocation(0));
        Console.WriteLine(Family.Recorder.Count);
    }
}
#endif
