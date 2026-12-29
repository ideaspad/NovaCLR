using System;
using System.Runtime.CompilerServices;
using G = System.Collections.Generic;

#if ALTERNATE
using Bound = System.String;
#else
using Bound = System.Int32;
#endif

namespace Contracts;

// The caller intentionally has its own first four definitions with identical names.
public interface IMarker { }
public interface ICallback<T> : IMarker { }
public class Base<T> { }
public class Native : Base<int>, ICallback<int> { }

public interface IRelay<T> : ICallback<Base<T>> { }

public class Wrapper<T> : IMarker where T : IMarker { }

public abstract class Ordering<T> : G.IComparer<T>
{
    public abstract int Compare(T left, T right);
}
public interface IEquality<T> : G.IEqualityComparer<T> { }
public interface IWritable<T> : G.ISet<T> { }
public interface IReadable<T> : G.IReadOnlySet<T> { }

public interface ISource<out T> { }
public interface IMapSource<K, V> : ISource<G.IDictionary<K, V>> { }
public interface IReadOnlyMapSource<K, V> : ISource<G.IReadOnlyDictionary<K, V>> { }

public static class Policy
{
    public static int Marker<T>() where T : IMarker => 1;
    public static int Callback<T>() where T : ICallback<int> => 2;
    public static int Parent<T>() where T : Base<Bound> => 3;
    public static int Construct<T>() where T : class, ICallback<int>, new() => 4;
    public static int MarkedValue<T>() where T : struct, IMarker => 5;
    public static int Enumeration<T>() where T : struct, Enum => 6;
    public static int Value<T>() where T : struct => 7;
    public static int Related<T, U>() where T : IMarker where U : T => 8;
    public static int Layer<T>() where T : ICallback<Base<Bound>> => 11;
    public static int Lift<T, U>() where U : ICallback<Base<T>> => 12;
    public static int Order<T>() where T : G.IComparer<Native> => 13;
    public static int Equality<T>() where T : G.IEqualityComparer<Native> => 14;
    public static int Writable<T>() where T : G.ISet<Native> => 15;
    public static int Readable<T>() where T : G.IReadOnlySet<Native> => 16;
    public static int Collection<T>() where T : G.ICollection<Native> => 17;
    public static int View<T>() where T : G.IReadOnlyCollection<Base<int>> => 18;
    public static int Items<T>() where T : G.IEnumerable<Base<int>> => 19;
    public static int Map<T>() where T : ISource<G.IDictionary<int, Native>> => 20;
    public static int ReadOnlyMap<T>() where T : ISource<G.IReadOnlyDictionary<int, Native>> => 21;
    public static int Entries<T>() where T : ISource<G.ICollection<G.KeyValuePair<int, Native>>> => 22;
    public static int ReadOnlyEntries<T>() where T : ISource<G.IReadOnlyCollection<G.KeyValuePair<int, Native>>> => 23;
    public static int Pairs<T>() where T : ISource<G.IEnumerable<G.KeyValuePair<int, Native>>> => 24;
    public static int Raw<T>() where T : ISource<System.Collections.IEnumerable> => 25;
    public static int BaseMap<T>() where T : ISource<G.IDictionary<int, Base<int>>> => 26;
    public static int BaseReadOnlyMap<T>() where T : ISource<G.IReadOnlyDictionary<int, Base<int>>> => 27;
    public static int BasePairs<T>() where T : ISource<G.IEnumerable<G.KeyValuePair<int, Base<int>>>> => 28;
}

public static class Require<T>
{
    public static int Bind<U>() where U : T => 1;
}

public class Envelope<T> where T : ICallback<int>
{
    public readonly struct Payload<U> where U : struct, Enum { }
}

// Deliberately omit the non-generic awaitable and SpecialFolderOption.
// Their TypeRefs only exist in the caller.
public static class References
{
    public static Type Folder() => typeof(Environment.SpecialFolder);
    public static Type Awaiter() => typeof(ConfiguredTaskAwaitable<int>.ConfiguredTaskAwaiter);
}

public static class Gate<T> where T : ICallback<Bound>
{
    public static int Read() => 9;
    public static U Invoke<U>(U value) where U : T => value;
    public static int Apply<U>() where U : ICallback<T> => 10;
}
