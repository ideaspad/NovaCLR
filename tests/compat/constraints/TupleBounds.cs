using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.CompilerServices;

namespace Other
{
    public struct ValueTuple<T, U> { }
    public interface ITuple { }
}

namespace TupleBounds
{
    public class PairSource<T> : ISource<(T, int)> { }
    public class OptionalSource<T> : ISource<(T, int)?> { }
    public class NestedSource<T> : OptionalSource<ISource<T>> { }

    public static class Gates
    {
        public static void Shape<T>() where T : struct, ITuple { }
        public static void Structural<T>() where T : IStructuralComparable, IStructuralEquatable { }
        public static void Self<T>() where T : IComparable, IComparable<T>, IEquatable<T> { }
        public static void Value<T>() where T : struct { }
        public static void Create<T>() where T : new() { }
        public static void Order<T, U>() where T : IComparable<U> { }
        public static void Equal<T, U>() where T : IEquatable<U> { }
        public static void Read<T, U>() where T : ISource<(U, int)> { }
        public static void Optional<T, U>() where T : ISource<(U, int)?> { }
    }

    internal static class Cases
    {
        internal static void Compare(string path)
        {
            Type[] types = [
                typeof(ValueTuple), typeof(ValueTuple?), typeof(ValueTuple<int>), typeof(ValueTuple<int?>),
                typeof((Child, int)), typeof((Parent, int)), typeof((int, Child)), typeof((Child, int)?),
                typeof((int, int)), typeof((int, int)?), typeof((int?, int)), typeof((int, int?)),
                typeof((Child, Parent, int)), typeof((Child, Parent, int, string)),
                typeof((int, int, int, int, int)), typeof((int, int, int, int, int, int)),
                typeof((int, int, int, int, int, int, int)), typeof((int, int, int, int, int, int, int, int)),
                typeof((int, int, int, int, int, int, int, int, int)),
                typeof(ValueTuple<int, int, int, int, int, int, int, int>),
                typeof(((int, Child)?, (Parent, int)[])), typeof((Child, int)[]), typeof((Parent, int)[]),
                typeof(PairSource<Child>), typeof(PairSource<Parent>), typeof(OptionalSource<Child>),
                typeof(NestedSource<Child>), typeof(ISource<Child>), typeof(ISource<Parent>),
                typeof(ISource<(Parent, int)>), typeof(ISource<(Child, int)?>),
                typeof(Other.ValueTuple<Child, int>), typeof(Other.ITuple), typeof(Child), typeof(Parent),
                typeof(int), typeof(int?), typeof(object), typeof(ValueType), typeof(Data)
            ];
            if (new HashSet<Type>(types).Count != 40) throw new InvalidDataException();
            var references = FrameworkVariance.References();
            var relation = typeof(Variants).GetMethod(nameof(Variants.Variant))!;
            using var output = new StreamWriter(path);
            void Record(MethodInfo method, params Type[] arguments)
            {
                bool pass = true;
                // Nullable conversion can satisfy IsAssignableFrom without
                // satisfying a dependent generic constraint. Ask the binder.
                try { method.MakeGenericMethod(arguments); }
                catch (ArgumentException) { pass = false; }
                output.Write($"{method.MetadataToken} 0 {arguments.Length} {(pass ? 1 : 0)}");
                foreach (var argument in arguments) Program.Encode(output, argument, references);
                output.WriteLine();
            }
            foreach (var method in typeof(Gates).GetMethods(BindingFlags.Public | BindingFlags.Static))
            foreach (var type in types)
            {
                if (method.GetGenericArguments().Length == 1) Record(method, type);
                else foreach (var target in types) Record(method, type, target);
            }
            foreach (var type in types)
            foreach (var target in types) Record(relation, type, target);
        }

        internal static void Rest(string path)
        {
            using var output = new StreamWriter(path);
            var references = FrameworkVariance.References();
            var method = typeof(Variants).GetMethod(nameof(Variants.Check))!;
            var definition = typeof(ValueTuple<,,,,,,,>);
            Type[] choices = [typeof(int), typeof(object), typeof(string), typeof(int?), typeof(ValueTuple),
                typeof(ValueTuple<int>), typeof((int, Parent)?), typeof(StackData), typeof(Data)];
            foreach (var type in choices)
            foreach (int slot in new[] { 0, 7 })
            {
                var arguments = new Type[8];
                Array.Fill(arguments, typeof(int));
                arguments[slot] = type;
                bool pass = true;
                try { method.MakeGenericMethod(definition.MakeGenericType(arguments)); }
                catch (ArgumentException) { pass = false; }
                output.Write($"{method.MetadataToken} 0 1 {(pass ? 1 : 0)} {references[definition]} 8 1");
                foreach (var argument in arguments) Program.Encode(output, argument, references);
                output.WriteLine();
            }
        }
    }
}

namespace VarianceCases
{
    public interface TupleResult<T> { (T, int) Read(); }
    public interface NullableTupleResult<T> { ISource<(T, int)?> Read(); }
    public interface TupleInput<T> { void Write(ValueTuple<T> value); }
}
