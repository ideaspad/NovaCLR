using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

namespace Other
{
    public interface IObserver<in T> { }
    public delegate U Func<in T, out U>(T value);
}

public interface IStream<out T> : IObservable<T> { }
public abstract class StreamBase<T> : IStream<T>
{
    public abstract IDisposable Subscribe(IObserver<T> observer);
}
public abstract class Relay<T> : StreamBase<IObserver<T>> { }
public interface IForward<out T> : IObserver<IObserver<T>> { }
public interface ITransform<in T, out U> : IStream<Func<T, U>> { }
public interface IEmit<out T> : IStream<Converter<Predicate<T>, T>> { }
public interface IWide<in T, out U> :
    ISource<Action<T, T, T, T, T, T, T, T, T, T, T, T, T, T, T, T>>,
    IStream<Func<T, T, T, T, T, T, T, T, T, T, T, T, T, T, T, T, U>> { }

internal static class FrameworkVariance
{
    // Encode actual TypeRef rows from this DLL. A CoreLib TypeDef token
    // would denote an unrelated local definition in the native checker.
    internal static Dictionary<Type, int> References()
    {
        var module = typeof(FrameworkVariance).Module;
        using var input = File.OpenRead(module.FullyQualifiedName);
        using var pe = new PEReader(input);
        var reader = pe.GetMetadataReader();
        var references = new Dictionary<Type, int>();
        foreach (var handle in reader.TypeReferences)
        {
            var row = reader.GetTypeReference(handle);
            if (!reader.StringComparer.Equals(row.Namespace, "System")) continue;
            int token = MetadataTokens.GetToken(handle);
            references.Add(module.ResolveType(token), token);
        }
        return references;
    }

    internal static void Compare(string path)
    {
        Type[] cases = [
            typeof(IObservable<Child>), typeof(IObservable<Parent>), typeof(IObservable<object>),
            typeof(IObservable<int>), typeof(IObservable<Data>), typeof(IObservable<IRoot>),
            typeof(IObserver<Child>), typeof(IObserver<Parent>), typeof(IObserver<object>),
            typeof(IObserver<int>), typeof(IObserver<Data>), typeof(IObserver<IRoot>),
            typeof(IStream<Child>), typeof(StreamBase<Child>), typeof(Relay<Parent>),
            typeof(IObservable<IObserver<Child>>), typeof(IObservable<IObserver<object>>),
            typeof(IObserver<IObserver<Child>>), typeof(IObserver<IObserver<Parent>>), typeof(IForward<Child>),
            typeof(ITransform<Parent, Child>), typeof(IObservable<Func<Child, Parent>>),
            typeof(IObservable<Func<object, Parent>>), typeof(IObservable<Func<Child, string>>),
            typeof(IEmit<Child>), typeof(IObservable<Converter<Predicate<Parent>, Parent>>),
            typeof(IObservable<Converter<Predicate<Parent>, string>>), typeof(IWide<Parent, Child>),
            typeof(Other.IObserver<object>), typeof(Other.Func<Parent, Child>),
            typeof(Action<Child>), typeof(Action<Parent>), typeof(Action<object>), typeof(Action<int>),
            typeof(Action<Parent, object>), typeof(Action<Child, Parent>), typeof(Action<object, Child>),
            typeof(Predicate<Parent>), typeof(Predicate<Child>), typeof(Comparison<Parent>), typeof(Comparison<Child>),
            typeof(Converter<Parent, Child>), typeof(Converter<Child, Parent>), typeof(Converter<object, Parent>),
            typeof(Func<Child>), typeof(Func<Parent>), typeof(Func<object>), typeof(Func<Data>),
            typeof(Func<Parent, Child>), typeof(Func<Child, Parent>), typeof(Func<object, Parent>),
            typeof(Func<Child, Child>), typeof(Func<int, Child>), typeof(Func<int, Parent>),
            typeof(Func<Parent, object, Child>), typeof(Func<Child, Parent, Parent>), typeof(Func<Child, int, Parent>),
            typeof(Func<Child[]>), typeof(Func<Parent[]>), typeof(Func<object>[]), typeof(Func<Child>[]),
            typeof(Factory<Child>), typeof(Action), typeof(Delegate), typeof(MulticastDelegate),
            typeof(ICloneable), typeof(object), typeof(Parent), typeof(Child)
        ];
        var relation = typeof(Variants).GetMethod(nameof(Variants.Variant))!;
        var references = References();
        if (new HashSet<Type>(cases).Count != 69) throw new InvalidDataException();
        using var output = new StreamWriter(path);
        foreach (var from in cases)
        foreach (var to in cases)
        {
            bool pass = true;
            try { relation.MakeGenericMethod(from, to); }
            catch (ArgumentException) { pass = false; }
            if (to.IsAssignableFrom(from) != pass) throw new InvalidDataException($"{from} -> {to}");
            output.Write($"{relation.MetadataToken} 0 2 {(pass ? 1 : 0)}");
            Program.Encode(output, from, references);
            Program.Encode(output, to, references);
            output.WriteLine();
        }
    }
}
