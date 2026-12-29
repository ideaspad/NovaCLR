using System;
using System.Collections.Generic;

namespace SignatureCases;

public sealed class Container<T>
{
    public sealed class Inner<U>
    {
        public int Id { get; init; }
        public T[] Vector;
        public U[,] Matrix;
        public Dictionary<T[], List<U[,]>> Data;

        public V Select<V>(T[,,] first, U[][] second, V value) => value;

        public Dictionary<T[], List<U[,]>> Project(Dictionary<T[], List<U[,]>> values) => values;
    }
}

public ref struct Borrow<T>
{
    public ref T Value;
    public Borrow(ref T value) => Value = ref value;
}

public static unsafe class Shapes
{
    public static int Field;
    public static volatile int Published;
    public static int* Address;
    public static delegate* unmanaged[Cdecl, SuppressGCTransition]<int*, void> Callback;

    public static int Pick(int value) => value;
    public static uint Pick(uint value) => value;
    public static int[] Pick(int[] value) => value;
    public static int[,] Pick(int[,] value) => value;
    public static int* Pick(int* value) => value;
    public static ref readonly int Pick(in int value) => ref value;
    public static Container<string>.Inner<long>[] Closed(Container<string>.Inner<long>[] value) => value;
    public static void Primitive(TypedReference data, nint offset, nuint size, void** pointer) { }
    public static void Optional(int first, __arglist) { }
    public static void Touch(ref int value) { }
    public static void Pass(delegate*<ref int, ref readonly long> callback) { }
    public static void Pass(delegate* unmanaged[Cdecl, SuppressGCTransition]<int*, void> callback) { }
}
