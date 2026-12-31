using System;
using System.Runtime.CompilerServices;

// Static metadata for the independent C++ probe. Methods below are ordinary IL.
public struct Pair<T>
{
    public int Tag;
    public T Payload;

    public static int CompareOpen<U>(int value)
        => ReferenceEquals(typeof(Pair<>), typeof(Pair<T>)) ? -1
         : ReferenceEquals(typeof(Pair<U>), typeof(Pair<T>)) ? -2 : value;
}

public static class TypeCases
{
    public static bool Integer() => typeof(int).IsValueType;
    public static bool PairOfInt() => typeof(Pair<int>).IsValueType;
    public static bool PairOfObject() => typeof(Pair<object>).IsValueType;
    public static bool Vector() => typeof(Pair<int>[]).IsValueType;
    public static bool Text() => typeof(string).IsValueType;
    public static bool Root() => typeof(ValueType).IsValueType;
    public static bool Traced() => RuntimeHelpers.IsReferenceOrContainsReferences<Pair<object>>();
    public static bool Untraced() => RuntimeHelpers.IsReferenceOrContainsReferences<Pair<int>>();
    public static int ByType() => typeof(Pair<object>).IsValueType ? 7 : 11;
    public static int ByLayout() => RuntimeHelpers.IsReferenceOrContainsReferences<Pair<int>>() ? 13 : 17;
    public static bool Combined() => Integer() & typeof(Pair<int>).IsValueType & Text();
    public static bool DifferentProperty() => typeof(int).IsArray;
    public static int OpenValue(int value) => typeof(Pair<>).IsValueType ? value : -1;
    public static int OpenInterface(int value) => typeof(IComparable<>).IsValueType ? value : -1;
    public static int GenericIdentity(int value) => Pair<int>.CompareOpen<object>(value);
    public static int FactoryOrder(int value)
        => (0, 0, 0, 0, 0, 0, 0, value).CompareTo((0, 0, 0, 0, 0, 0, 0, 0));
    public static int FactoryEqual(int value)
        => (0, 0, 0, 0, 0, 0, 0, value).Equals((0, 0, 0, 0, 0, 0, 0, 0)) ? 1 : 0;
    public static int FactoryUnsupported(int value)
        => Nullable.Equals<Pair<int>>(new Pair<int> { Tag = value }, new Pair<int>()) ? 1 : 0;
    public static int NullableBox(int value)
    {
        int? item = value == 0 ? null : value;
        return (object)item is IComparable<int> ? 1 : 0;
    }
}
