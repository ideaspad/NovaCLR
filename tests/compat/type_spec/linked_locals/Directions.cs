using System.Runtime.InteropServices;

// The caller sees the same BYREF I4 bytes for every direction. The target
// supplies the Param rows and, for in and ref readonly, the framework marker.
public static class Directions
{
    public static int Mixed(int a, ref int b, out int c, in int d) => c = a + (b += 2) + d;
    public static void Write(out int value) => value = 5;
    public static int Read(in int value) => value;
    public static int Add(ref int value) => ++value;

    public static void Last(out int first, int a1, int a2, int a3, int a4, int a5, int a6, int a7,
                            int a8, int a9, int a10, int a11, int a12, int a13, int a14, int a15,
                            int a16, int a17, int a18, int a19, int a20, int a21, int a22, int a23,
                            int a24, int a25, int a26, int a27, int a28, int a29, int a30, in int last)
        => first = last;

    public static int RawIn([In] ref int value) => ++value;
    public static int Both([In, Out] ref int value) => ++value;
    public static int Optional([Optional] ref int value) => ++value;
    public static int Location(ref readonly int value) => value;
    [return: System.Diagnostics.CodeAnalysis.NotNull]
    public static int WithReturn(ref readonly int value, out int copy) => copy = value;
    public static ref int Escape(ref int value) => ref value;
    public static uint Unsigned(ref uint value) => ++value;
    public static int Generic<T>(ref int value) => ++value;
}

public static class GenericOwner<T>
{
    public static int Add(ref int value) => ++value;
}
