using System;
using System.Collections.Generic;

namespace VariantCalls;

public interface IOut<out T> { T Read(); }
public interface IIn<in T> { int Write(T input); }
public interface IBoth<in T, out R> { R Map(T input); }
public interface IFixed<T> { T Read(); }
public interface ISimilar<out T> { T Read(); }
public interface IChild<out T> : IOut<T> { }

public class A { }
public class B : A { }
public class C : A { }
public class Reader : IOut<B> { public virtual B Read() => new B(); }
public sealed class Child : Reader { public override B Read() => null; }
public sealed class Chained : IChild<B> { public B Read() => new B(); }
public sealed class Writer : IIn<A> { int IIn<A>.Write(A input) => input == null ? 7 : 11; }
public sealed class NarrowWriter : IIn<B> { public int Write(B input) => 1; }
public sealed class Both : IBoth<A, B> { public B Map(A input) => input == null ? null : new B(); }
public sealed class Exact : IOut<B>, IOut<A>
{
    B IOut<B>.Read() => null;
    A IOut<A>.Read() => new A();
}
public sealed class Multiple : IOut<C>, IOut<B>
{
    B IOut<B>.Read() => null;
    C IOut<C>.Read() => new C();
}
public class Base : IOut<A> { A IOut<A>.Read() => new A(); }
public sealed class Derived : Base, IOut<B> { B IOut<B>.Read() => null; }
public sealed class ValueReader : IOut<int> { public int Read() => 1; }
public sealed class Fixed : IFixed<B> { public B Read() => null; }
public sealed class Wrong : ISimilar<B> { public B Read() => null; }

public static class Entry
{
    public static int Covariant(int x)
    {
        IOut<A> reader = new Reader();
        return reader.Read() == null ? -1 : x + 1;
    }
    public static int Contravariant(int x)
    {
        IIn<B> writer = new Writer();
        return writer.Write(x == 0 ? null : new B());
    }
    public static int Mixed(int x)
    {
        IBoth<B, A> both = new Both();
        return both.Map(x == 0 ? null : new B()) == null ? 12 : 13;
    }
    public static int Inherited(int x)
    {
        IOut<A> reader = new Child();
        return reader.Read() == null ? x + 2 : -2;
    }
    public static int ParentInterface(int x)
    {
        IOut<A> reader = new Chained();
        return reader.Read() == null ? -3 : x + 3;
    }
    public static int ExactWins(int x)
    {
        IOut<A> reader = new Exact();
        return reader.Read() == null ? -4 : x + 4;
    }
    public static int MetadataOrder(int x)
    {
        IOut<A> reader = new Multiple();
        return reader.Read() == null ? -5 : x + 5;
    }
    public static int ClassLevel(int x)
    {
        IOut<A> reader = new Derived();
        return reader.Read() == null ? x + 6 : -6;
    }
    public static int Rejects(int x)
    {
        object values = new ValueReader();
        object fixedValue = new Fixed();
        object wrong = new Wrong();
        object reverse = new Base();
        object narrow = new NarrowWriter();
        return (values is IOut<object> ? -1 : 0) + (fixedValue is IFixed<A> ? -2 : 0)
             + (wrong is IOut<A> ? -4 : 0) + (reverse is IOut<B> ? -8 : 0)
             + (narrow is IIn<A> ? -16 : 0) + x;
    }
    public static int List(int x)
    {
        ICollection<string> list = new List<string>();
        list.Add("item");
        IEnumerable<object> view = list;
        foreach (object value in view) if (value != null) ++x;
        return x;
    }
    public static int ListSlot(int x)
    {
        IEnumerable<object> view = new List<string>();
        using var cursor = view.GetEnumerator();
        return cursor == null ? -7 : x + 7;
    }
    // Declarations only. Close each signature from the real MethodDef.
    public static void SlotTypes(List<string> list, IEnumerable<object> requested, IEnumerable<string> actual,
        IEnumerator<string> returned, ICollection<object> invariant, IOut<object> boxed, ValueReader value,
        IFixed<A> fixedSlot, Fixed fixedValue, IOut<A> similar, Wrong wrong, IOut<B> reverse, Base wider,
        IIn<A> broadInput, NarrowWriter narrowInput) { }
}
