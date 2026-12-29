extern alias Left;
extern alias Right;
using L = Left::Coincident.Frame.Item;
using R = Right::Coincident.Frame.Item;
using Wire;
using Target = Wire.Api.Methods;

public static unsafe class Sites
{
    public static int LeftItem(L value) => Target.Select(value);
    public static int RightItem(R value) => Target.Select(value);
    public static int Signed(int value) => Target.Select(value);
    public static int Unsigned(uint value) => Target.Select(value);
    public static int Address(ref int value) => Target.Select(ref value);
    public static int Wide(long value) => Target.Select(value);
    public static int Vector(int[] value) => Target.Select(value);
    public static int Matrix(int[,] value) => Target.Select(value);
    public static int Jagged(int[][] value) => Target.Select(value);
    public static int SignedPointer(int* value) => Target.Select(value);
    public static int SignedFunction(delegate*<int, int> value) => Target.Select(value);
    public static int UnsignedFunction(delegate*<uint, int> value) => Target.Select(value);
    public static int LeftHolder(Holder<L> value) => Target.Select(value);
    public static int LocalItem(Api.Item value) => Target.Select(value);
    public static int OtherItem(Left::Coincident.Frame.Other value) => Target.Select(value);
    public static int LeftArray(L[] value) => Target.Select(value);
    public static int LeftFirst(L a, R b) => Target.Select(a, b);
    public static int Cube(int[,,] value) => Target.Select(value);
    public static int UnsignedPointer(uint* value) => Target.Select(value);
    public static int UnmanagedFunction(delegate* unmanaged[Cdecl]<int, int> value) =>
        Target.Select(value);
    public static int RightHolder(Holder<R> value) => Target.Select(value);
    public static int RightArray(R[] value) => Target.Select(value);
    public static int RightFirst(R a, L b) => Target.Select(a, b);
    public static int ReadOnly(ref int value) => Target.Read(ref value);
    public static int Constrained(int value) => Target.Constrain<int>(value);
    public static int OneArgument(int value) => Target.Select<int>(value);
    public static int TwoArguments(int value) => Target.Select<int, string>(value);
    public static int GenericArray(int[] value) => Target.Select<int>(value);
    public static int ClosedInt(int value) => Owner<int>.Echo(value);
    public static string ClosedText(string value) => Owner<string>.Echo(value);
    public static string TypeFirst(int a, string b) => Owner<int>.Mix<string>(a, b);
    public static string MethodFirst(string a, int b) => Owner<int>.Mix<string>(a, b);
    public static int Instance(Service service, int value) => service.Apply(value);
    public static int Repeated(int x, int y) => Target.Select(x) + Target.Select(y);
}

// Checked separately against the reordered dependency.
public static class InheritedSites
{
    public static object Create(int value) => new Service(value);
    public static int Guard(int value) => Service.Guard<int>(value);
    public static int Fixed(int value) => Constant<string>.Pass(value);
    public static int[] VectorCall(int[] value) => Vector<int>.Pass(value);
}
