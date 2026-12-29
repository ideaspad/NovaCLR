extern alias remote;

using System;
using System.Runtime.CompilerServices;
using G = System.Collections.Generic;
using R = remote::Contracts;

namespace Contracts;

public interface IMarker { }
public interface ICallback<T> : IMarker { }
public class Base<T> { }
public class Native : Base<int>, ICallback<int> { }

public class Derived : R.Base<int>, R.ICallback<int> { }
public sealed class Child : Derived { }
public abstract class Abstract : Derived { }
public class Private : Derived
{
    private Private() { }
}

public class Wrong : R.Base<string>, R.ICallback<string> { }
public class Mixed : R.Base<int>, ICallback<int> { }
public struct Value : R.IMarker { }
public struct Plain { }
public enum Choice : byte { Zero }
public class Local<T> : R.Base<T>, R.ICallback<T> { }
public class Family
{
    public sealed class Nested : Derived { }
}

public interface ILayer<T> : R.ICallback<R.Base<T>> { }
public interface IRelay<T> : ILayer<T> { }
public interface WrongBase<T> : R.ICallback<Base<T>> { }
public interface WrongCallback<T> : ICallback<R.Base<T>> { }
public class Outer<T>
{
    public sealed class Inner<U> : IRelay<U> { }
}

public static class Projection<T>
{
    public static int Lift<U>() where U : R.ICallback<R.Base<T>> => R.Policy.Lift<T, U>();
}

public abstract class Ordering<T> : R.Ordering<T> { }
public interface IEquality<T> : R.IEquality<T> { }
public interface IWritable<T> : R.IWritable<T> { }
public interface IReadable<T> : R.IReadable<T> { }

public static class Collections
{
    public static int Order<T>() where T : G.IComparer<R.Native> => R.Policy.Order<T>();
    public static int Equality<T>() where T : G.IEqualityComparer<R.Native> => R.Policy.Equality<T>();
    public static int Writable<T>() where T : G.ISet<R.Native> => R.Policy.Writable<T>();
    public static int Readable<T>() where T : G.IReadOnlySet<R.Native> => R.Policy.Readable<T>();
    public static int Collection<T>() where T : G.ICollection<R.Native> => R.Policy.Collection<T>();
    public static int View<T>() where T : G.IReadOnlyCollection<R.Base<int>> => R.Policy.View<T>();
    public static int Items<T>() where T : G.IEnumerable<R.Base<int>> => R.Policy.Items<T>();
}

public interface IMapSource<K, V> : R.IMapSource<K, V> { }
public interface IReadOnlyMapSource<K, V> : R.IReadOnlyMapSource<K, V> { }
public interface IPairs<K, V> : R.ISource<G.IEnumerable<G.KeyValuePair<K, V>>> { }
public interface IObjects : R.ISource<G.IEnumerable<object>> { }
public interface IDictionary<K, V> { }
public interface IShadow : R.ISource<IDictionary<int, R.Native>> { }

// The outer covariant interface requires a real conversion between the
// nested arguments. Its own base list contains no flattened dictionary views.
public static class Maps
{
    public static int Map<T>() where T : R.ISource<G.IDictionary<int, R.Native>> => R.Policy.Map<T>();
    public static int ReadOnlyMap<T>() where T : R.ISource<G.IReadOnlyDictionary<int, R.Native>> =>
        R.Policy.ReadOnlyMap<T>();
    public static int Entries<T>() where T : R.ISource<G.ICollection<G.KeyValuePair<int, R.Native>>> =>
        R.Policy.Entries<T>();
    public static int ReadOnlyEntries<T>() where T : R.ISource<G.IReadOnlyCollection<G.KeyValuePair<int, R.Native>>> =>
        R.Policy.ReadOnlyEntries<T>();
    public static int Pairs<T>() where T : R.ISource<G.IEnumerable<G.KeyValuePair<int, R.Native>>> =>
        R.Policy.Pairs<T>();
    public static int Raw<T>() where T : R.ISource<System.Collections.IEnumerable> => R.Policy.Raw<T>();
    public static int BaseMap<T>() where T : R.ISource<G.IDictionary<int, R.Base<int>>> => R.Policy.BaseMap<T>();
    public static int BaseReadOnlyMap<T>() where T : R.ISource<G.IReadOnlyDictionary<int, R.Base<int>>> =>
        R.Policy.BaseReadOnlyMap<T>();
    public static int BasePairs<T>() where T : R.ISource<G.IEnumerable<G.KeyValuePair<int, R.Base<int>>>> =>
        R.Policy.BasePairs<T>();
}

public static class Concrete
{
    public static int Direct() => R.Policy.Callback<Derived>();
    public static int Inherited() => R.Policy.Parent<Child>();
    public static int Nested() => R.Policy.Construct<Family.Nested>();
    public static int Marked() => R.Policy.MarkedValue<Value>();
    public static int Enum() => R.Policy.Enumeration<Choice>();
    public static int Constructed() => R.Policy.Callback<Local<int>>();
    public static int Wrapped() => R.Policy.Marker<R.Wrapper<Derived>>();
    public static int TargetOnly() => R.Policy.Callback<R.Native>();
    public static int Owner() => R.Gate<Derived>.Read();
    public static Child Both(Child value) => R.Gate<Derived>.Invoke(value);
    public static int MixedOwner() => R.Gate<R.Native>.Apply<Local<R.Native>>();
    public static int Related() => R.Policy.Related<R.ICallback<int>, Derived>();
    public static int Layer() => R.Policy.Layer<IRelay<int>>();
    public static int Lift() => R.Policy.Lift<R.Base<Native>, IRelay<R.Base<Native>>>();
}

public static class Variable
{
    public static int Marker<T>() where T : R.IMarker => R.Policy.Marker<T>();
    public static int Callback<T>() where T : R.ICallback<int> => R.Policy.Callback<T>();
    public static int Parent<T>() where T : R.Base<int> => R.Policy.Parent<T>();
    public static int Construct<T>() where T : class, R.ICallback<int>, new() => R.Policy.Construct<T>();
    public static int MarkedValue<T>() where T : struct, R.IMarker => R.Policy.MarkedValue<T>();
    public static int Enumeration<T>() where T : struct, Enum => R.Policy.Enumeration<T>();
    public static int Value<T>() where T : struct => R.Policy.Value<T>();
    public static int Wrapped<T>() where T : R.IMarker => R.Policy.Marker<R.Wrapper<T>>();
    public static int Related<T, U>() where T : R.IMarker where U : T => R.Policy.Related<T, U>();
}

public static class Nested<T>
{
    public static int Bind<U>() where U : T => R.Require<T>.Bind<U>();
}

public static class NestedCalls
{
    public static int Folder() =>
        R.Require<Environment.SpecialFolder>.Bind<Environment.SpecialFolder>();
    public static int Namesake() =>
        R.Require<ConfiguredTaskAwaitable.ConfiguredTaskAwaiter>.Bind<ConfiguredTaskAwaitable.ConfiguredTaskAwaiter>();
    public static int Payload() =>
        R.Require<R.Envelope<R.Native>.Payload<Environment.SpecialFolder>>.Bind<R.Envelope<R.Native>.Payload<Environment.SpecialFolder>>();
    public static int Local() =>
        R.Require<ConfiguredTaskAwaitable<Native>.ConfiguredTaskAwaiter>.Bind<ConfiguredTaskAwaitable<Native>.ConfiguredTaskAwaiter>();
}

public static class Forward<T> where T : R.ICallback<int>
{
    public static int Read() => R.Gate<T>.Read();
    public static U Invoke<U>(U value) where U : T => R.Gate<T>.Invoke(value);
    public static int Apply<U>() where U : R.ICallback<T> => R.Gate<T>.Apply<U>();
}
