using System;
using System.IO;
using System.Reflection;
using System.Collections.Generic;

namespace StackBounds;

public interface IKey<T> : IComparable<T>, IEquatable<T> where T : allows ref struct { }

public ref struct Key : IKey<Key>
{
    public int CompareTo(Key other) => 0;
    public bool Equals(Key other) => true;
}

public ref struct Different : IComparable<Key>
{
    public int CompareTo(Key other) => 0;
}

public struct Regular : IKey<Key>
{
    public int CompareTo(Key other) => 0;
    public bool Equals(Key other) => true;
}

// A reference type may expose closed delegates or interfaces over T without
// storing a value of T. The inner parameter must grant its own permission.
public interface ICallbacks<T> : ISource<Action<T>>, ISource<Func<T>>,
    ISource<Predicate<T>>, ISource<Comparison<T>>, ISource<Converter<T, T>> where T : allows ref struct { }
public interface ISequence<out T> : IEnumerable<T>, ISource<IEnumerator<T>> where T : allows ref struct { }
public interface IOrdering<in T> : ISource<IComparer<T>>, ISource<IEqualityComparer<T>> where T : allows ref struct { }
public interface ICombined<T> : ICallbacks<T>, ISequence<T>, IOrdering<T> where T : allows ref struct { }
public class BaseCallbacks<T> : ICallbacks<T> where T : allows ref struct { }
public class ForwardCallbacks<T> : BaseCallbacks<T> where T : allows ref struct { }

public static class Relations
{
    public static void Comparable<T, U>() where T : IComparable<U>, allows ref struct where U : allows ref struct { }
    public static void Equatable<T, U>() where T : IEquatable<U>, allows ref struct where U : allows ref struct { }
    public static void Pair<T, U>() where T : IComparable<U>, IEquatable<U>, allows ref struct where U : allows ref struct { }
    public static void Keyed<T, U>() where T : IKey<U>, allows ref struct where U : allows ref struct { }
    public static void RegularKey<T, U>() where T : IKey<U> where U : allows ref struct { }
    public static void Handler<T, U>() where T : ISource<Action<U>> where U : allows ref struct { }
    public static void Result<T, U>() where T : ISource<Func<U>> where U : allows ref struct { }
    public static void RoundTrip<T, U>() where T : ISource<Converter<U, U>> where U : allows ref struct { }
    public static void Enumerate<T, U>() where T : IEnumerable<U> where U : allows ref struct { }
    public static void Cursor<T, U>() where T : ISource<IEnumerator<U>> where U : allows ref struct { }
    public static void Sort<T, U>() where T : ISource<IComparer<U>> where U : allows ref struct { }
    public static void Hash<T, U>() where T : ISource<IEqualityComparer<U>> where U : allows ref struct { }
    public static void Pipeline<T, U>() where T : ICallbacks<U>, ISequence<U>, IOrdering<U> where U : allows ref struct { }
}

internal static class Cases
{
    internal static void Compare(string path)
    {
        using var output = new StreamWriter(path);
        Type[] sources = [
            typeof(Key), typeof(Different), typeof(Regular), typeof(StackData), typeof(int), typeof(Child),
            typeof(IKey<Key>), typeof(ICallbacks<Key>), typeof(ForwardCallbacks<Key>), typeof(ForwardCallbacks<Parent>),
            typeof(ISequence<Key>), typeof(IOrdering<Key>), typeof(ICombined<Key>), typeof(ICombined<Different>),
            typeof(ICombined<Parent>), typeof(ICombined<Child>), typeof(ICombined<int>), typeof(ICombined<object>)
        ];
        Type[] targets = [typeof(Key), typeof(Different), typeof(StackData), typeof(int),
            typeof(Parent), typeof(Child), typeof(object)];
        var methods = typeof(Relations).GetMethods(BindingFlags.Public | BindingFlags.Static);
        foreach (var from in sources)
        foreach (var to in targets)
        foreach (var method in methods)
        {
            bool pass = true;
            try { method.MakeGenericMethod(from, to); }
            catch (ArgumentException) { pass = false; }
            output.Write($"{method.MetadataToken} 0 2 {(pass ? 1 : 0)}");
            Program.Encode(output, from);
            Program.Encode(output, to);
            output.WriteLine();
        }
    }

    internal static void Slots(string path)
    {
        using var output = new StreamWriter(path);
        var references = FrameworkVariance.References();
        var method = typeof(Variants).GetMethod(nameof(Variants.Check))!;
        Type[] definitions = [typeof(Action<>), typeof(Func<>), typeof(Predicate<>), typeof(Comparison<>),
            typeof(IComparable<>), typeof(IEquatable<>), typeof(IObserver<>), typeof(IObservable<>), typeof(Nullable<>),
            typeof(Action<,>), typeof(Func<,>), typeof(Converter<,>),
            typeof(Progress<>), typeof(IProgress<>), typeof(EventHandler<>), typeof(EventHandler<,>)];
        foreach (var definition in definitions)
        {
            int arity = definition.GetGenericArguments().Length;
            for (int mask = 0; mask < (1 << arity); ++mask)
            {
                var arguments = new Type[arity];
                for (int i = 0; i < arity; ++i)
                    arguments[i] = (mask & (1 << i)) != 0 ? typeof(StackData) : typeof(int);
                bool pass = true;
                try { method.MakeGenericMethod(definition.MakeGenericType(arguments)); }
                catch (ArgumentException) { pass = false; }
                // Emit even a rejected construction, using TypeRef rows from
                // this exact assembly rather than the referenced TypeDef.
                output.Write($"{method.MetadataToken} 0 1 {(pass ? 1 : 0)}");
                output.Write($" {references[definition]} {arity} {(definition.IsValueType ? 1 : 0)}");
                foreach (var argument in arguments) Program.Encode(output, argument);
                output.WriteLine();
            }
        }
    }
}
