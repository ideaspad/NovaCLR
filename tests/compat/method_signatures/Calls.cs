namespace SignatureCases;

public static unsafe class Calls
{
    public static int Signed(int value) => Shapes.Pick(value);
    public static uint Unsigned(uint value) => Shapes.Pick(value);
    public static int[] Vector(int[] value) => Shapes.Pick(value);
    public static int[,] Matrix(int[,] value) => Shapes.Pick(value);
    public static int* Pointer(int* value) => Shapes.Pick(value);
    public static ref readonly int Reference(in int input) => ref Shapes.Pick(in input);
    public static Container<string>.Inner<long>[] Closed(Container<string>.Inner<long>[] values) =>
        Shapes.Closed(values);

    public static double Invoke(Container<string>.Inner<long> owner, string[,,] first, long[][] second) =>
        owner.Select(first, second, 0.5);

    public static void Pack(int i, long j, string s) => Shapes.Optional(i, __arglist(j, s));
    public static void Pack(double d) => Shapes.Optional(0, __arglist(d));

    public static int Local()
    {
        int value = Shapes.Field;
        Shapes.Touch(ref value);
        return value;
    }

    public static int Published() => Shapes.Published;
    public static int* Address() => Shapes.Address;
    public static delegate* unmanaged[Cdecl, SuppressGCTransition]<int*, void> Callback() => Shapes.Callback;
    public static ref int Borrowed(Borrow<int> item) => ref item.Value;
    public static string[] Vector(Container<string>.Inner<int> item) => item.Vector;
    public static int[,] Matrix(Container<string>.Inner<int> item) => item.Matrix;
    public static object Data(Container<string>.Inner<int> item) => item.Data;

    public static int Pin(int[] values)
    {
        fixed (int* p = values)
        {
            return *p;
        }
    }

    public static ref readonly long Read(delegate*<ref int, ref readonly long> callback, ref int x)
    {
        Shapes.Pass(callback);
        return ref callback(ref x);
    }

    public static void Send(delegate* unmanaged[Cdecl, SuppressGCTransition]<int*, void> callback, int* x)
    {
        Shapes.Pass(callback);
        callback(x);
    }
}

public static unsafe class Scoped<T>
{
    public static T Run<U>(delegate* managed<T, U, T> callback, T x, U y) => callback(x, y);
    public static U[,] Read<U>(Container<T>.Inner<U> item) => item.Matrix;
}
