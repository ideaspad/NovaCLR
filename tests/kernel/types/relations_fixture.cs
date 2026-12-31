// Compile against the stock .NET 10 System.Runtime reference assembly.
// The C++ component reads metadata, it never invokes these methods.
namespace Relations;

public interface ITag {}
public interface IOther {}
public interface IRecursive<T> where T : IRecursive<T>, ITag {}
public interface ISource<out T> {}
public interface ISink<in T> {}
public enum Sample : uint { Zero }
public class Parent {}
public sealed class Child : Parent, IRecursive<Child>, ITag {}
public sealed class HiddenCtor
{
    private HiddenCtor() {}
}

public ref struct Borrowed : ITag
{
    public ref int Value;
}

public struct ContainsReference
{
    public object Value;
}

public static class Inputs
{
    public static void Shape(Child value, Parent parent, IRecursive<Child> recursive,
        ISource<Child> derived, ISource<Parent> basis, ISink<Child> sink, ISink<Parent> all,
        ISource<int> number, ISource<object> anything, Borrowed borrowed, int? optional,
        ITag marker, System.Span<int> span, Sample[] enumArray) {}

    private static int Unmanaged<T>() where T : unmanaged => 8;
    public static int Check() => Unmanaged<Sample>();
    private static int New<T>() where T : class, new() => 1;
    private static int Value<T>() where T : struct => 2;
    private static int Allow<T>() where T : allows ref struct => 4;
    public static int Run() => New<Child>() + Value<int>() + Allow<Borrowed>();
}

public interface IMeasure<out T> { int Measure() => 3; }
public interface IPrecise<out T> : IMeasure<T> { int IMeasure<T>.Measure() => 5; }
public struct Gauge : IPrecise<Child> {}
public interface INoise { int Measure<T>(); }
public class Mixed : IMeasure<Child>, INoise
{
    int INoise.Measure<T>() => 7;
    public int Measure() => 11;
    public virtual int Measure<T>() => 13;
}

public static class Projections
{
    public static void Views(
        System.Collections.Generic.IList<uint> signed,
        System.Collections.Generic.IReadOnlyList<int> unsigned,
        System.Collections.Generic.IEnumerable<object> objects,
        System.Collections.Generic.ICollection<Parent> parents,
        System.Collections.Generic.IReadOnlyCollection<Parent> readParents,
        System.Collections.Generic.IReadOnlyCollection<Child> readChildren,
        System.Collections.ICollection collection,
        IMeasure<Parent> inherited, Gauge gauge, Mixed mixed) {}
}

// C# emits an explicit MethodImpl for this ordinary class reuse slot.
// The type tests select metadata only. They do not run a finalizer.
public class Registered
{
    ~Registered() {}
}

public sealed class Inherits : Registered {}
public sealed class Replaces : Registered
{
    ~Replaces() {}
}

public class Holder<T>
{
    ~Holder() {}
}

public sealed class First : Holder<int> {}
public sealed class Second : Holder<long> {}

#pragma warning disable CS0465
public class Separate
{
    protected virtual void Finalize() {}
}
#pragma warning restore CS0465

public sealed class Overload
{
    public void Finalize(int value) {}
}
