using System;
using System.Collections.Generic;

public sealed class Outer<T>
{
    public sealed class Inner<U> { }

    public static U Select<U>(T ignored, U value) => value;

    public static unsafe Type[] Types<U>() =>
    [
        typeof(Outer<T>.Inner<U>),
        typeof(Outer<string>.Inner<long>[]),
        typeof(Dictionary<T[], List<U[,]>>[,,]),
        typeof(int[][,]),
        typeof(T),
        typeof(U),
        typeof(int**),
        typeof(void*),
        typeof(delegate*<ref int, ref readonly long>),
        typeof(delegate* unmanaged[Cdecl, SuppressGCTransition]<int*, void>),
        typeof(delegate*<T, U, T[]>)
    ];

    public static U Forward<U>(T x, U y) => Select<U>(x, y);
}

public static class Use
{
    public static T Id<T>(T value) => value;
    public static object Local(object value) => Id(value);
    public static int ViaType(string x, int y) => Outer<string>.Select(x, y);
    public static Outer<int>.Inner<long>[] External() => Array.Empty<Outer<int>.Inner<long>>();
    public static int[,] Matrix(int[,] value) => Id(value);
    public static KeyValuePair<string, int[]> Pair(string key, int[] value) =>
        KeyValuePair.Create(key, value);
}
