using System;
using System.IO;
using System.Reflection;
using System.Collections.Generic;

public interface IRoot { }
public interface IChild : IRoot { }
public interface ITagged<T> { }
public class Parent : IChild { }
public class Child : Parent, ITagged<int> { }
public class Another : ITagged<string> { }
public class Private : Parent { private Private() { } }
public class Args : Parent { public Args(int n) { } }
public abstract class Abstract : Parent { public Abstract() { } }
public struct Data : IRoot { }
public ref struct StackData { }
public class Box<T> where T : Parent, IRoot, new() { }
public class Pair<T, U> where T : U { }
namespace Other { public class Parent { } }

public interface ICursor<out T> : IEnumerator<T> { }
public interface IItems<T> : IList<T> { }
public interface ISortedItems<T> : IItems<IComparer<T>> { }
public interface IHashedItems<T> : IItems<IEqualityComparer<T>> { }
namespace Other { public interface IComparer<in T> { } }

public interface ISetItems<T> : IItems<ISet<T>> { }
public interface IReadOnlySetItems<T> : IItems<IReadOnlySet<T>> { }
namespace Other { public interface ISet<T> { } }

public static class SetBounds
{
    public static void Mutable<T, U>() where T : IEnumerable<ISet<U>> { }
    public static void ReadOnly<T, U>() where T : IEnumerable<IReadOnlySet<U>> { }
    public static void Elements<T, U>() where T : IEnumerable<IEnumerable<U>> { }
    public static void Collection<T, U>() where T : IEnumerable<ICollection<U>> { }
    public static void View<T, U>() where T : IEnumerable<IReadOnlyCollection<U>> { }
}

public static class ItemBounds
{
    public static void Sequence<T, U>() where T : IEnumerable<U> { }
    public static void Collection<T, U>() where T : ICollection<U> { }
    public static void List<T, U>() where T : IList<U> { }
    public static void Sorted<T, U>() where T : IEnumerable<IComparer<U>> { }
    public static void SortedList<T, U>() where T : IList<IComparer<U>> { }
    public static void Hashed<T, U>() where T : IEnumerable<IEqualityComparer<U>> { }
    public static void HashedList<T, U>() where T : IList<IEqualityComparer<U>> { }
}
public abstract class Cursor<T> : ICursor<T>
{
    public abstract T Current { get; }
    object System.Collections.IEnumerator.Current => Current!;
    public abstract bool MoveNext();
    public abstract void Reset();
    public abstract void Dispose();
}
public abstract class Batch<T> : Cursor<T[]> { }
namespace Other { public interface IEnumerator<out T> { } }

public static class CursorBounds
{
    public static void Element<T, U>() where T : IEnumerator<U> { }
    public static void Vector<T, U>() where T : IEnumerable<IEnumerator<U>> { }
    public static void Nested<T, U>() where T : IReadOnlyList<IEnumerator<U>[]> { }
    public static void Project<T, U>() where T : ISource<IEnumerator<U>> { }
    public static void Untyped<T>() where T : System.Collections.IEnumerator { }
    public static void Disposable<T>() where T : IDisposable { }
}

public interface ISource<out T> { }
public interface ISink<in T> { }
public interface IMap<in T, out U> { }
public interface IChildSource<out T> : ISource<T> { }
public delegate T Factory<out T>();
public class Base<T> : IChildSource<T>, ITagged<T> { }
public class Mid<T> : Base<T>, ISink<T> { }
public class Leaf : Mid<Child> { }
public class Mapping<T, U> : IMap<T, U> { }
public class Reversed<T, U> : Mapping<U, T> { }
public class Repeated<T> : Mapping<T, T> { }
public class Deep<T> : Base<ISource<T>> { }
public struct Feed<T> : ISource<T> { }
public class OnlyParent<T> where T : Parent { }
public class Container<T> where T : Parent
{
    public static void Take<U>() where U : Base<T> { }
    public static void Produce<U>() where U : ISource<T> { }
    public static void Relate<U>() where U : T { }
    public static void Mixed<U, V>() where U : IMap<T, V> { }
    public static void Chain<U, V>() where U : V where V : T { }
}

public static class Variants
{
    public static void Source<T>() where T : ISource<Parent> { }
    public static void SourceObject<T>() where T : ISource<object> { }
    public static void Sink<T>() where T : ISink<Child> { }
    public static void Invariant<T>() where T : ITagged<Parent> { }
    public static void Map<T>() where T : IMap<Child, Parent> { }
    public static void ExactBase<T>() where T : Base<Child> { }
    public static void Nested<T>() where T : ISource<ISource<Parent>> { }
    public static void Variant<T, U>() where T : U { }
    public static void ByParameter<T, U>() where T : ISource<U> { }
    public static void Check<T>() { }
    public static int Accept<T>() where T : Base<Child> => 1;
    public static int Entry() => Accept<Mid<Child>>();
}

public static class Probe
{
    public static int Scalar<T>(int x) where T : struct => x + 1;
    public static void Overload<T>() where T : class { }
    public static void Overload<T>(int x) where T : new() { }
    public static void Derived<T>() where T : Parent { }
    public static void Marker<T>() where T : IRoot { }
    public static void Tagged<T>() where T : ITagged<int> { }
    public static void Comparable<T>() where T : IComparable<T> { }
    public static void Equatable<T>() where T : IEquatable<T> { }
    public static void Combined<T>() where T : class, IRoot, new() { }
    public static void Dependent<T, U>() where T : U { }
    public static int Entry() => Scalar<int>(41);
}

public static class Program
{
    static int Code(Type t) => t == typeof(int) ? -1 : t == typeof(string) ? -2 :
        t == typeof(object) ? -3 :
        Nullable.GetUnderlyingType(t) != null ? -4 : t.MetadataToken;

    internal static void Encode(TextWriter output, Type type, IReadOnlyDictionary<Type, int> references = null)
    {
        if (type.IsArray)
        {
            output.Write(type.IsSZArray ? " -6 1 0" : $" -7 1 0 {type.GetArrayRank()}");
            Encode(output, type.GetElementType()!, references);
            return;
        }
        Type[] arguments = type.GetGenericArguments();
        int token = Code(type);
        if (references != null && token > 0 && type.Module != typeof(Program).Module)
            token = references[type.IsGenericType ? type.GetGenericTypeDefinition() : type];
        output.Write($" {token} {arguments.Length} {(type.IsValueType ? 1 : 0)}");
        foreach (var argument in arguments) Encode(output, argument, references);
    }

    static void Main(string[] args)
    {
        using var output = new StreamWriter(args[0]);
        Type[] types = [typeof(int), typeof(string), typeof(object), typeof(Parent), typeof(Child),
            typeof(Another), typeof(Private), typeof(Args), typeof(Abstract), typeof(Data),
            typeof(StackData), typeof(IRoot), typeof(IChild), typeof(Other.Parent)];
        void Cases(MemberInfo definition, int arity)
        {
            foreach (Type a in types)
            foreach (Type b in arity == 1 ? new[] { typeof(object) } : types)
            {
                Type[] parameters = arity == 1 ? [a] : [a, b];
                bool accepts = true;
                try
                {
                    if (definition is Type t) t.MakeGenericType(parameters);
                    else ((MethodInfo)definition).MakeGenericMethod(parameters);
                }
                catch (ArgumentException) { accepts = false; }
                output.WriteLine($"{definition.MetadataToken} {arity} {Code(a)} {Code(b)} {(accepts ? 1 : 0)}");
            }
        }
        foreach (var method in typeof(Probe).GetMethods(BindingFlags.Static | BindingFlags.Public))
            if (method.IsGenericMethodDefinition) Cases(method, method.GetGenericArguments().Length);
        Cases(typeof(Box<>), 1);
        Cases(typeof(Pair<,>), 2);
        Console.WriteLine($"runtime={Environment.Version} Entry={Probe.Entry()}");
        Shapes(args[0] + ".shapes");
        ArrayRelations(args[0] + ".arrays");
        CursorRelations(args[0] + ".cursors");
        ItemRelations(args[0] + ".items", typeof(ItemBounds), element =>
            [typeof(ISortedItems<>).MakeGenericType(element), typeof(IHashedItems<>).MakeGenericType(element),
             typeof(IItems<>).MakeGenericType(element),
             typeof(IItems<>).MakeGenericType(typeof(Other.IComparer<>).MakeGenericType(element)),
             element.MakeArrayType()]);
        ItemRelations(args[0] + ".sets", typeof(SetBounds), element =>
            [typeof(ISetItems<>).MakeGenericType(element), typeof(IReadOnlySetItems<>).MakeGenericType(element),
             typeof(IItems<>).MakeGenericType(typeof(Other.ISet<>).MakeGenericType(element)),
             typeof(IItems<>).MakeGenericType(element.MakeArrayType())]);
        FrameworkVariance.Compare(args[0] + ".framework");
        StackBounds.Cases.Compare(args[0] + ".stackbounds");
        StackBounds.Cases.Slots(args[0] + ".stackslots");
        Layered.Cases.Compare(args[0] + ".layered");
        TupleBounds.Cases.Compare(args[0] + ".tuples");
        TupleBounds.Cases.Rest(args[0] + ".rest");
        VarianceCases.Loader.Compare(args[0] + ".variance");
        Calls.Compare(args[0] + ".calls");
    }

    static void ArrayRelations(string path)
    {
        var relation = typeof(Variants).GetMethod(nameof(Variants.Variant))!;
        Type[] elements = [typeof(Child), typeof(Parent), typeof(IChild), typeof(IRoot),
            typeof(Other.Parent), typeof(object), typeof(int), typeof(Data)];
        var cases = new System.Collections.Generic.List<Type>();
        foreach (var element in elements)
        {
            Type vector = element.MakeArrayType();
            Type general = element.MakeArrayType(1);
            cases.AddRange([vector, general, element.MakeArrayType(2),
                vector.MakeArrayType(), general.MakeArrayType(),
                typeof(ISource<>).MakeGenericType(vector), typeof(ISource<>).MakeGenericType(general),
                typeof(ITagged<>).MakeGenericType(vector), typeof(ITagged<>).MakeGenericType(general)]);
        }
        if (new System.Collections.Generic.HashSet<Type>(cases).Count != 72) throw new InvalidDataException();
        using var output = new StreamWriter(path);
        foreach (Type source in cases)
        foreach (Type target in cases)
        {
            bool pass = target.IsAssignableFrom(source);
            bool closed = true;
            try { relation.MakeGenericMethod(source, target); }
            catch (ArgumentException) { closed = false; }
            if (closed != pass) throw new InvalidDataException($"{source} -> {target}");
            output.Write($"{relation.MetadataToken} 0 2 {(pass ? 1 : 0)}");
            Encode(output, source);
            Encode(output, target);
            output.WriteLine();
        }
    }

    static void CursorRelations(string path)
    {
        Type[] sources = [typeof(ICursor<Child>), typeof(Cursor<Parent>), typeof(Batch<Child>),
            typeof(Cursor<int>), typeof(Cursor<Data>), typeof(Batch<int>), typeof(ICursor<IRoot>),
            typeof(Other.IEnumerator<Child>), typeof(IChildSource<Child>), typeof(Child[])];
        Type[] targets = [typeof(Child), typeof(Parent), typeof(IRoot), typeof(Other.Parent),
            typeof(object), typeof(int), typeof(Data), typeof(Child[]), typeof(Parent[]),
            typeof(IRoot[]), typeof(object[]), typeof(int[])];
        using var output = new StreamWriter(path);
        void Record(string name, params Type[] arguments)
        {
            var method = typeof(CursorBounds).GetMethod(name)!;
            bool pass = true;
            try { method.MakeGenericMethod(arguments); }
            catch (ArgumentException) { pass = false; }
            output.Write($"{method.MetadataToken} 0 {arguments.Length} {(pass ? 1 : 0)}");
            foreach (var argument in arguments) Encode(output, argument);
            output.WriteLine();
        }
        foreach (Type source in sources)
        {
            foreach (Type target in targets)
            {
                Record(nameof(CursorBounds.Element), source, target);
                Record(nameof(CursorBounds.Vector), source.MakeArrayType(), target);
                Record(nameof(CursorBounds.Nested), source.MakeArrayType().MakeArrayType(), target);
                Record(nameof(CursorBounds.Project), typeof(Mid<>).MakeGenericType(source), target);
            }
            Record(nameof(CursorBounds.Untyped), source);
            Record(nameof(CursorBounds.Disposable), source);
        }
    }

    static void ItemRelations(string path, Type bounds, Func<Type, Type[]> sources)
    {
        Type[] elements = [typeof(Parent), typeof(Child), typeof(IRoot), typeof(Other.Parent),
            typeof(object), typeof(int), typeof(Data), typeof(Child[]), typeof(Parent[])];
        var methods = bounds.GetMethods(BindingFlags.Static | BindingFlags.Public);
        using var output = new StreamWriter(path);
        foreach (var element in elements)
        foreach (var source in sources(element))
        foreach (var target in elements)
        foreach (var method in methods)
        {
            bool pass = true;
            try { method.MakeGenericMethod(source, target); }
            catch (ArgumentException) { pass = false; }
            var bound = method.GetGenericArguments()[0].GetGenericParameterConstraints()[0];
            Type Close(Type t) => t.IsGenericParameter ? target :
                t.GetGenericTypeDefinition().MakeGenericType(Close(t.GetGenericArguments()[0]));
            if (Close(bound).IsAssignableFrom(source) != pass) throw new InvalidDataException(method.Name);
            output.Write($"{method.MetadataToken} 0 2 {(pass ? 1 : 0)}");
            Encode(output, source);
            Encode(output, target);
            output.WriteLine();
        }
    }

    static void Shapes(string path)
    {
        using var output = new StreamWriter(path);
        int count = 0, accepted = 0;
        Type[] cases = [
            typeof(Parent), typeof(Child), typeof(object), typeof(int), typeof(string), typeof(Leaf),
            typeof(Base<Child>), typeof(Base<Parent>), typeof(Mid<Child>), typeof(Mid<Parent>),
            typeof(Mid<object>), typeof(Mid<int>), typeof(ISource<Parent>), typeof(ISource<Child>),
            typeof(ISource<object>), typeof(ISource<int>), typeof(IChildSource<Child>),
            typeof(ISink<Parent>), typeof(ISink<Child>), typeof(ISink<object>), typeof(ISink<int>),
            typeof(ITagged<Child>), typeof(ITagged<Parent>), typeof(Mapping<Parent, Child>),
            typeof(Reversed<Child, Parent>), typeof(Reversed<Parent, Child>), typeof(Repeated<Child>),
            typeof(Repeated<Parent>), typeof(Deep<Child>), typeof(Deep<object>), typeof(Deep<int>),
            typeof(Feed<Child>), typeof(Feed<int>), typeof(Factory<Child>), typeof(Factory<object>),
            typeof(Factory<int>), typeof(OnlyParent<Child>), typeof(OnlyParent<Parent>),
            typeof(int[]), typeof(Data[]), typeof(Mid<int[]>), typeof(Mid<Data[]>)
        ];
        void Record(MethodInfo method, Type[] parameters)
        {
            bool pass = true;
            try { method.MakeGenericMethod(parameters); }
            catch (ArgumentException) { pass = false; }
            var declaring = method.DeclaringType!.GetGenericArguments();
            output.Write($"{method.MetadataToken} {declaring.Length} {parameters.Length} {(pass ? 1 : 0)}");
            foreach (var argument in declaring) Encode(output, argument);
            foreach (var argument in parameters) Encode(output, argument);
            output.WriteLine();
            ++count;
            if (pass) ++accepted;
        }
        foreach (var method in typeof(Variants).GetMethods(BindingFlags.Static | BindingFlags.Public))
        {
            if (!method.IsGenericMethodDefinition) continue;
            foreach (Type a in cases)
            {
                if (method.GetGenericArguments().Length == 1) Record(method, [a]);
                else foreach (Type b in cases) Record(method, [a, b]);
            }
        }
        foreach (Type owner in new[] { typeof(Container<Parent>), typeof(Container<Child>) })
        foreach (var method in owner.GetMethods(BindingFlags.Static | BindingFlags.Public))
        foreach (Type a in cases)
        {
            if (method.GetGenericArguments().Length == 1) Record(method, [a]);
            else foreach (Type b in cases) Record(method, [a, b]);
        }
        try
        {
            typeof(OnlyParent<>).MakeGenericType(typeof(string));
            throw new InvalidOperationException("unexpected nested instantiation");
        }
        catch (ArgumentException) { }
        Console.WriteLine($"closed cases={count} accepted={accepted} rejected={count-accepted} Entry={Variants.Entry()}");
    }
}
