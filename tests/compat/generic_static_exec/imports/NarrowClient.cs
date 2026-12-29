using System;
using Shared;

public static class Guest
{
    private static int Shift(ref sbyte a, ref byte b, in sbyte first, in byte second, int delta)
    {
        a = (sbyte)(a + delta);
        b = (byte)(b + delta);
        return first * 1000 + second;
    }

    public static int BumpBytes(int x) => Shift(ref Cell<sbyte>.Value, ref Cell<byte>.Value,
        in Cell<sbyte>.Value, in Cell<byte>.Value, x);

    public static int ReadBytes(int x) => Cell<sbyte>.Value * 1000 + Cell<byte>.Value;

    public static int SeedWords(int x)
    {
        Cell<short>.Value = (short)x;
        Cell<ushort>.Value = (ushort)x;
        return Cell<short>.Value * 10000 + Cell<ushort>.Value;
    }

    public static int BumpWords(int x)
    {
        ref short left = ref Cell<short>.Value;
        ref ushort right = ref Cell<ushort>.Value;
        left = (short)(left + x);
        right = (ushort)(right + x);
        return left * 10000 + right;
    }

    private static int Read(in sbyte value) => value;
    public static int Frozen(int x) => Read(in Cell<sbyte>.Frozen);


    // Each 64-bit result is reported in two independent I4 rows. Read the
    // underlying bits so that signed zero and NaN payloads are observable.
    private static int Part(int n, int i, uint u, long l, ulong m, float f, double d) => n switch
    {
        0 => i,
        1 => (int)u,
        2 => (int)l,
        3 => (int)(l >> 32),
        4 => (int)m,
        5 => (int)(m >> 32),
        6 => BitConverter.ToInt32(BitConverter.GetBytes(f), 0),
        7 => BitConverter.ToInt32(BitConverter.GetBytes(d), 0),
        _ => BitConverter.ToInt32(BitConverter.GetBytes(d), 4)
    };

    public static int Values(int n) => Part(n, Cell<int>.Value, Cell<uint>.Value,
        Cell<long>.Value, Cell<ulong>.Value, Cell<float>.Value, Cell<double>.Value);

    public static int Locals(int n) => Part(n, ThreadCell<int>.Local, ThreadCell<uint>.Local,
        ThreadCell<long>.Local, ThreadCell<ulong>.Local, ThreadCell<float>.Local, ThreadCell<double>.Local);

    public static int Initials(int n) => Part(n, ThreadCell<int>.Initial, ThreadCell<uint>.Initial,
        ThreadCell<long>.Initial, ThreadCell<ulong>.Initial, ThreadCell<float>.Initial, ThreadCell<double>.Initial);

    public static int SetNumbers(int x)
    {
        Cell<int>.Value = x;
        Cell<uint>.Value = (uint)~x;
        Cell<long>.Value = 0x1122334400000000L | (uint)x;
        Cell<ulong>.Value = 0xfedcba9800000000UL | (uint)~x;
        Cell<float>.Value = BitConverter.Int32BitsToSingle(x);
        Cell<double>.Value = x < 0 ? -0.0 : BitConverter.Int64BitsToDouble(0x7ff8123400000000L | (uint)x);
        return x;
    }

    public static int SetLocals(int x)
    {
        ThreadCell<int>.Local = x;
        ThreadCell<uint>.Local = (uint)~x;
        ThreadCell<long>.Local = 0x1122334400000000L | (uint)x;
        ThreadCell<ulong>.Local = 0xfedcba9800000000UL | (uint)~x;
        ThreadCell<float>.Local = BitConverter.Int32BitsToSingle(x);
        ThreadCell<double>.Local = x < 0 ? -0.0 : BitConverter.Int64BitsToDouble(0x7ff8123400000000L | (uint)x);
        return x;
    }

    private static void AddWide(ref long left, ref ulong right, int x)
    {
        left += (long)x << 32;
        right += (ulong)(uint)x << 32;
    }

    public static int EditNumbers(int x)
    {
        AddWide(ref Cell<long>.Value, ref Cell<ulong>.Value, x);
        ref int i = ref Cell<int>.Value;
        ref float f = ref Cell<float>.Value;
        ref double d = ref Cell<double>.Value;
        i += x;
        f += x;
        d += x;
        return i;
    }

    public static int ThreadValue(int x) => Cell<sbyte>.Local;
    public static int ThreadAdd(int x) => Add(ref Cell<sbyte>.Local, x);
    public static int ReadSlots(int x) => ThreadCell<sbyte>.Local * 1000 + ThreadCell<byte>.Local;
    public static int ReadWords(int x) => ThreadCell<short>.Local * 10000 + ThreadCell<ushort>.Local;
    public static int InitialSlots(int x) => ThreadCell<sbyte>.Initial * 1000 + ThreadCell<byte>.Initial;
    public static int InitialWords(int x) => ThreadCell<short>.Initial * 10000 + ThreadCell<ushort>.Initial;

    public static int ShiftSlots(int x) => Shift(ref ThreadCell<sbyte>.Local, ref ThreadCell<byte>.Local,
        in ThreadCell<sbyte>.Local, in ThreadCell<byte>.Local, x);

    public static int ShiftWords(int x)
    {
        ref short left = ref ThreadCell<short>.Local;
        ref ushort right = ref ThreadCell<ushort>.Local;
        left = (short)(left + x);
        right = (ushort)(right + x);
        return left * 10000 + right;
    }

    public static int ThreadFault(int x)
    {
        try { return ThreadFailure<byte>.Local; }
        catch (System.TypeInitializationException error)
        {
            return error.InnerException is System.DivideByZeroException ? -11 : -1;
        }
    }


    private static int Add(ref sbyte value, int x)
    {
        value = (sbyte)(value + x);
        return value;
    }

    public static int AddFirst(int x) => Add(ref Initialized<sbyte>.Value, x);
    public static int InitialByte(int x) => Read(in Initialized<sbyte>.Initial);
    public static int OtherByte(int x) => Initialized<byte>.Value;

    public static int ChangeWord(int x)
    {
        Initialized<short>.Value = (short)x;
        return Initialized<short>.Value;
    }

    public static int Fault(int x)
    {
        try { Initialized<ushort>.Value = (ushort)x; }
        catch (System.TypeInitializationException error)
        {
            return error.InnerException is System.DivideByZeroException ? -777 : -1;
        }
        return 0;
    }

    public static int SameFailure(int x)
    {
        System.TypeInitializationException first;
        try { return Initialized<ushort>.Initial; }
        catch (System.TypeInitializationException error) { first = error; }
        try { return Initialized<ushort>.Value; }
        catch (System.TypeInitializationException error)
        {
            return ReferenceEquals(first, error) && ReferenceEquals(first.InnerException, error.InnerException) ? 1 : 0;
        }
    }
}
