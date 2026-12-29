extern alias Left;
extern alias Right;
using L = Left::Coincident.Frame.Item;
using R = Right::Coincident.Frame.Item;

namespace Wire;

public static class Api
{
    public sealed class Item { }

    public static unsafe class Methods
    {
#if REORDERED
        public static int Select(R value) => 2;
        public static int Select(L value) => 1;
        public static int Select(uint value) => 4;
        public static int Select(int value) => 3;
#elif CHANGED
        public static int Select(L value) => 1;
        public static int Select(int value) => 3;
        public static long Select(uint value) => 4;
#endif
        public static int Select(ref int value) => 5;
        public static int Select(long value) => 6;
        public static int Select(int[] value) => 7;
        public static int Select(int[,] value) => 8;
        public static int Select(int[][] value) => 9;
        public static int Select(int* value) => 10;
        public static int Select(delegate*<int, int> value) => 11;
        public static int Select(delegate*<uint, int> value) => 12;
        public static int Select(Holder<L> value) => 13;
        public static int Select(Item value) => 14;
        public static int Select(Left::Coincident.Frame.Other value) => 15;
        public static int Select(L[] value) => 16;
        public static int Select(L a, R b) => 17;
#if !CHANGED
        public static int Select(int[,,] value) => 18;
        public static int Select(uint* value) => 19;
        public static int Select(delegate* unmanaged[Cdecl]<int, int> value) => 20;
        public static int Select(Holder<R> value) => 21;
        public static int Select(R[] value) => 22;
        public static int Select(R a, L b) => 23;
        public static ref readonly int Read(ref int value) => ref value;
        public static int Constrain<T>(T value) where T : struct => 24;
#else
        public static ref int Read(ref int value) => ref value;
        public static int Constrain<T>(T value) where T : class => 24;
#endif
        public static int Select<T>(T value) => 25;
        public static int Select<T, U>(T value) => 26;
        public static int Select<T>(T[] value) => 27;
#if NORMAL || MOVED
        public static int Select(L value) => 1;
        public static int Select(R value) => 2;
        public static int Select(int value) => 3;
        public static int Select(uint value) => 4;
#endif
    }
}

public class Holder<T> { }

#if REORDERED || MOVED
public class OwnerRoot<TFixed, TValue, TArray>
{
    public static TValue Echo(TValue value) => value;
    public static U Mix<U>(TValue first, U second) => second;
    public static U Mix<U>(U first, TValue second) => first;
}

public class Adapter<T, U> : OwnerRoot<U, T, T[]> { }

public class Owner<T> : Adapter<T, string>
{
    public static uint Echo(uint value) => value;
}

public class OriginalService
{
    public int Apply(int value) => value;
    public static int Guard<U>(U value) where U : struct => 1;
}

public class MiddleService : OriginalService
{
    public MiddleService(int value) { }
    public new int Apply(int value) => value;
    public new static int Guard<U>(U value) where U : class => 2;
}

public sealed class Service : MiddleService
{
    public Service() : base(0) { }
    public int Apply(uint value) => 3;
}

public class ConstantBase<T>
{
    public static int Pass(int value) => value;
}

public class Constant<T> : ConstantBase<int> { }

public class VectorBase<T>
{
    public static T Pass(T value) => value;
}

public class Vector<T> : VectorBase<T[]> { }
#else
public static class Owner<T>
{
    public static T Echo(T value) => value;
    public static U Mix<U>(T first, U second) => second;
    public static U Mix<U>(U first, T second) => first;
}

public sealed class Service
{
    public Service(int value) { }
    public static int Guard<U>(U value) where U : struct => 1;
#if CHANGED
    public static int Apply(int value) => value;
#else
    public int Apply(int value) => value;
#endif
}

public static class Constant<T>
{
    public static int Pass(int value) => value;
}

public static class Vector<T>
{
    public static T[] Pass(T[] value) => value;
}
#endif
