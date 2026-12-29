using System;
using System.Collections.Generic;
using System.Numerics;

namespace Components;

// The matching first TypeDef in Caller has the same token but a distinct identity.
public class Native { }
public class Projection<T> { }
public class PairSlots<A, B>
{
    public static int Read<W>() => 42;
    public static int NeedLeft<W>() where W : A => 42;
    public static int NeedRight<W>() where W : B => 42;
}

#if REBASED
public unsafe class ArrayLift<T> :
    PairSlots<delegate* unmanaged[Cdecl, SuppressGCTransition]<Native, T, int>[], T> { }
#else
public class ArrayLift<T> { public static int Read<U>() => 42; }
#endif

#if REBASED
public class Blend<T> : PairSlots<Native, T> { }
public class Inverse<T> : PairSlots<T, Native> { }
public class NestedBlend<T> : PairSlots<Projection<T[,]>, T[][]> { }
public class Dropping<T> : PairSlots<Native, int> where T : class { }
public class SourceBlend<T> : PairSlots<T, T[]> { }
#else
public class Blend<T>
{
    public static int Read<W>() => 42;
    public static int NeedLeft<W>() => 42;
    public static int NeedRight<W>() => 42;
}
public class Inverse<T> { public static int Read<W>() => 42; }
public class NestedBlend<T> { public static int Read<W>() => 42; }
public class Dropping<T> { public static int Read<W>() => 42; }
public class SourceBlend<T> { public static int Read<W>() => 42; }
#endif

#if REBASED
public class Flow<T> : Contracts.Weave<Native, T> { }
public class Rotate<T, U> : Contracts.Reverse<U, T> { }
public class Discard<T> : Contracts.Erase<T> { }
public class Retained<T> : Contracts.Erase<T> where T : class { }
public class Refined<T> : Contracts.Erase<T> where T : Native { }
public class Unproven<T> : Contracts.Relation<T, T> { }
public class Related<T, U> : Contracts.Relation<T, U> where T : IComparable<T> { }
public class OtherBound<T, U> : Contracts.Relation<T, U> where T : IComparable<U> { }
public class Guarded<T> : Contracts.Erase<int> where T : class { }
public class Fixed : Contracts.Erase<int> { }
#else
public class Flow<T>
{
    public static int Read<U>() => 42;
    public static int Check<U>() => 42;
}
public class Rotate<T, U> { public static int Read<V>() => 42; }
public class Discard<T> { public static int Read<U>() => 42; }
public class Retained<T> { public static int Read<U>() => 42; }
public class Refined<T> { public static int Read<U>() => 42; }
public class Unproven<T> { public static int Read<U>() => 42; }
public class Related<T, U> { public static int Read<V>() => 42; }
public class OtherBound<T, U> { public static int Read<V>() => 42; }
public class Guarded<T> { public static int Read<U>() => 42; }
public class Fixed { public static int Plain() => 42; }
#endif

public class Issued : Contracts.Ticket { }
public class Holder<T> where T : Contracts.IPolicy { }
public static class Shared
{
    public static int Any<T>() => 1;
    public static int Accept<T>() where T : Contracts.IPolicy => 2;
    public static int Read<T>() where T : Contracts.ISource<Contracts.Ticket> => 3;
    public static int Pair<T, U>() where T : Contracts.ISource<U> where U : Contracts.Ticket => 4;
    public static int Integers<T>() where T : IEnumerable<int> => 5;
    public static int Objects<T>() where T : IEnumerable<object> => 6;
    public static int ReadOnly<T>() where T : IReadOnlyList<object> => 7;
    public static int Items<T>() where T : System.Collections.IEnumerable => 8;
    public static int Tickets<T>() where T : IEnumerable<Contracts.Ticket> => 9;
    public static int Exchange<T>() where T : IObserver<string>, IObservable<object> => 10;
}

public static class ScalarConstraints
{
    public static void Value<T>() where T : struct { }
    public static void Reference<T>() where T : class { }
    public static void New<T>() where T : new() { }
    public static void Comparable<T>() where T : IComparable<T> { }
    public static void Equatable<T>() where T : IEquatable<T> { }
    public static void Convertible<T>() where T : IConvertible { }
    public static void Formattable<T>() where T : IFormattable { }
    public static void Parsable<T>() where T : IParsable<T> { }
    public static void Utf8<T>() where T : IUtf8SpanParsable<T> { }
    public static void Number<T>() where T : INumber<T> { }
    public static void Signed<T>() where T : ISignedNumber<T> { }
    public static void Unsigned<T>() where T : IUnsignedNumber<T> { }
    public static void Shift<T>() where T : IShiftOperators<T, int, T> { }
    public static void Floating<T>() where T : IFloatingPoint<T> { }
    public static void Binary<T>() where T : IBinaryNumber<T> { }
    public static void Unmanaged<T>() where T : unmanaged { }
    public static void Allows<T>() where T : allows ref struct { }
    public static void Enumerable<T>() where T : System.Collections.IEnumerable { }
    public static void Integers<T>() where T : IEnumerable<int> { }
    public static void Characters<T>() where T : IEnumerable<char> { }
    public static void Objects<T>() where T : IList<object> { }
    public static void ReadOnly<T>() where T : IReadOnlyCollection<object> { }
    public static void ObjectSequence<T>() where T : IEnumerable<object> { }
    public static void TextComparison<T>() where T : IComparable<string> { }
    public static void Structural<T>() where T : System.Collections.IStructuralComparable { }
    public static void Enumeration<T>() where T : Enum { }
    public static void Relation<T, U>() where T : U { }
}

public enum Code : uint { Zero }
[Contracts.IsByRefLike]
public struct Plain { public string Text; }
public ref struct Transient { public int Value; }
public interface ITextList : IList<string>, IReadOnlyList<string> { }
public interface IIntegerList : IList<int> { }
public interface IObjectComparison : IComparable<object> { }

// A wide, unrelated declaration must not disable ordinary generic calls.
public static class Unused
{
    public static void Wide<
        T00, T01, T02, T03, T04, T05, T06, T07, T08, T09,
        T10, T11, T12, T13, T14, T15, T16, T17, T18, T19,
        T20, T21, T22, T23, T24, T25, T26, T27, T28, T29,
        T30, T31, T32, T33, T34, T35, T36, T37, T38, T39,
        T40, T41, T42, T43, T44, T45, T46, T47, T48, T49,
        T50, T51, T52, T53, T54, T55, T56, T57, T58, T59,
        T60, T61, T62, T63, T64>() { }
}

public class Item { }
public class Child : Item { }
public class Unrelated { }
public class Container<T> where T : Item { }

public static class Operations
{
    public static decimal Amount(decimal x) => x;
    public static DateTime Time(DateTime x) => x;
    public static Array BaseArray(Array x) => x;
    public static T Identity<T>(T x) => x;
    public static T IdentityByRefLike<T>(T x) where T : allows ref struct => x;
    public static T First<T>(T x, T y) => x;
    public static int Unit<T>() => 42;
    public static int Value<T>(int x) where T : struct => x + 1;
    public static int Comparable<T>(int x) where T : IComparable<T> => x + 2;
    public static int Select<T>(int x) => x + 3;
    public static int Select<T>(string x) => x.Length;
    public static int Select<T>(Item x) => 4;
    public static int Select<T>(Unrelated x) => 5;
    public static int Select<T>(Container<Child> x) => 6;
    public static int Select<T>(Func<T, int> f) => 7;
    public static int Require<T>() where T : Item => 8;
    public static int RequireNested<T>() where T : Container<Child> => 9;
    private static void Keep<T>(ref T value) { }
    public static U Pair<T, U>(T x, U y) where T : struct where U : IComparable<U>
    {
        T a = x;
        U b = y;
        uint c = 3;
        Keep(ref a);
        Keep(ref b);
        Keep(ref c);
        return b;
    }
    public static H Last<A, B, C, D, E, F, G, H>(H x)
    {
        H local = x;
        Keep(ref local);
        return local;
    }
    public static I Ninth<A, B, C, D, E, F, G, H, I>(I x) => x;
    public static int Hidden<T, U>(int x) => x;
    public static U BadLocal<T, U>(U x)
    {
        string local = "x";
        Keep(ref local);
        return x;
    }
}

public static class Ops<T> where T : struct
{
    public static T Identity(T x) => x;
    public static U Convert<U>(T x, U y) where U : IComparable<U> => y;
}

public static class Outer<T> where T : Item
{
    public static class Inner<U> where U : T
    {
        public static V Select<V>(V x) where V : struct => x;
    }
}
