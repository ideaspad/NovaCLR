using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

namespace VarianceCases;

public interface Read<T> { T Next(); }
public interface Write<T> { void Put(T item); }
public interface Both<T> { T Exchange(T item); }
public interface Address<T> { ref T Get(); }
public interface Reference<T> { void Store(ref T item); }
public interface ArrayResult<T> { T[] Values(); }
public interface MatrixParameter<T> { void Put(T[,] matrix); }
public interface ConsumedSink<T> { void Consume(ISink<T> sink); }
public interface SinkSource<T> { ISink<ISource<T>> Create(); }
public interface SinkSink<T> { ISink<ISink<T>> Create(); }
public interface Invariant<T> { ITagged<T> Wrap(); }
public interface Mixed<T> { IMap<ISource<T>, ISink<T>> Map(); }
public interface ParentSource<T> : ISource<T> { }
public interface ParentSink<T> : ISink<T> { }
public interface StaticOnly<T> { static T Pass(T x) => x; }
public interface StaticAbstract<T> { static abstract T Produce(); }
public interface Restricted<T> { void Add<U>(U input) where U : T; }
public interface RestrictedNested<T> { void Add<U>(U input) where U : ISink<T>; }
public interface MethodVariable<T> { U Echo<U>(U value); }
public interface Function<T> { Func<T, object> F(); }
public interface NestedFramework<T> { void Set(Action<IEnumerable<T>> value); }
public interface ComparableResult<T> { IComparable<T> Value(); }
public interface EquatableResult<T> { IEquatable<T> Value(); }
public interface ComparisonResult<T> { Comparison<T> Value(); }
public interface PredicateResult<T> { Predicate<T> Value(); }
public interface ConvertedResult<T> { System.Converter<object, T> Value(); }
public interface ConvertedInput<T> { System.Converter<T, object> Value(); }
public interface ConverterPair<T, U> { System.Converter<T, U> Value(); }
public interface ObservableResult<T> { IObservable<T> Value(); }
public interface ObserverResult<T> { IObserver<T> Value(); }
public interface Notify<T> { void Register(IObserver<T> observer); }
public interface NestedConversion<T> { System.Converter<Predicate<T>, IObservable<T>> Value(); }
public interface LocalConversion<T> { Converter<T, object> Value(); }
public delegate Comparison<T> ComparisonFactory<T>();
public delegate Predicate<T> PredicateFactory<T>();
public interface ReadOnlyRef<T> { ref readonly T Access(); }
public interface InParameter<T> { void Put(in T input); }
public interface NestedDelegate<T> { Factory<ISink<T>> Factory(); }
public interface HigherOrder<T, U, V> { Func<T, U, V> Make(); }
public interface Transform<T, U> { U Apply(T item); }
public delegate T Producer<T>();
public delegate void Consumer<T>(T item);
public delegate T RoundTrip<T>(T item);
public delegate ISink<T> Nested<T>(ISource<T> input);
public delegate ITagged<T> Wrapped<T>();
public delegate T[] ArrayFactory<T>();
public delegate U Converter<T, U>(T item);
public delegate void Callback<T, U>(Action<T, U> handler);

static class Loader
{
    public static void Compare(string path)
    {
        byte[] source = File.ReadAllBytes(typeof(Loader).Assembly.Location);
        using var pe = new PEReader(new MemoryStream(source));
        var reader = pe.GetMetadataReader();
        var table = TableIndex.GenericParam;
        int start = pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(table);
        int width = reader.GetTableRowSize(table);
        using var output = new StreamWriter(path);
        foreach (var handle in reader.TypeDefinitions)
        {
            var type = reader.GetTypeDefinition(handle);
            if (reader.GetString(type.Namespace) != "VarianceCases") continue;
            var parameters = type.GetGenericParameters();
            if (parameters.Count == 0) continue;
            int token = MetadataTokens.GetToken(handle);
            int variants = parameters.Count == 1 ? 3 : parameters.Count == 2 ? 9 : 27;
            for (int combination = 0; combination < variants; ++combination)
            {
                var bytes = (byte[])source.Clone();
                int number = combination;
                string changes = "";
                foreach (var parameter in parameters)
                {
                    int offset = start + (MetadataTokens.GetRowNumber(parameter) - 1) * width + 2;
                    if (bytes[offset] != 0) throw new InvalidOperationException("expected invariant parameter");
                    bytes[offset] = (byte)(number % 3);
                    changes += $" {offset} {bytes[offset]}";
                    number /= 3;
                }
                bool loaded = true;
                var context = new AssemblyLoadContext(null, isCollectible: true);
                try
                {
                    var module = context.LoadFromStream(new MemoryStream(bytes)).ManifestModule;
                    var target = module.ResolveType(token);
                    var arguments = new Type[parameters.Count];
                    Array.Fill(arguments, typeof(object));
                    _ = target.MakeGenericType(arguments);
                }
                catch (TypeLoadException) { loaded = false; }
                finally { context.Unload(); }
                output.WriteLine($"{reader.GetString(type.Name)} {token} {(loaded ? 1 : 0)} {parameters.Count}{changes}");
            }
        }
    }
}
