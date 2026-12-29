using System;
using System.IO;
using System.Reflection.Emit;
using static System.Reflection.Emit.OpCodes;

public static class Wide
{
    private static readonly ulong[] Boundary = {
        0, 1, 2, 3, 7, 8, 15, 16, 31, 32, 33, 63, 64, 65, 127, 128, 255, 256,
        32767, 32768, 65535, 65536, int.MaxValue, 0x80000000, uint.MaxValue,
        0x100000000, 3037000499, 3037000500, long.MaxValue - 1, long.MaxValue,
        0x8000000000000000, 0x8000000000000001, 0xAAAAAAAAAAAAAAAA, 0x5555555555555555,
        0xFFFFFFFF7FFFFFFF, 0xFFFFFFFF80000000, 0xFFFFFFFFFFFF7FFF, 0xFFFFFFFFFFFF8000,
        0xFFFFFFFFFFFFFF7F, 0xFFFFFFFFFFFFFF80, ulong.MaxValue - 64, ulong.MaxValue - 1,
        ulong.MaxValue
    };

    private static ulong seed = 0x9E3779B97F4A7C15;
    private static ulong Next()
    {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    }

    private static ulong Bits(long value) => unchecked((ulong)value);
    private static ulong Low(int value) => unchecked((uint)value);
    private static ulong Test(bool value) => value ? 1UL : 0UL;

    // Each vector carries both input slots, CLI opcode and independently
    // observed result. A fault carries zero result bits.
    private static void Write(BinaryWriter output, OpCode op, byte source, byte native,
                              ulong x, ulong y, byte width, Func<ulong> evaluate)
    {
        byte error = 0;
        ulong result = 0;
        try
        {
            result = evaluate();
        }
        catch (OverflowException)
        {
            error = 1;
        }
        catch (DivideByZeroException)
        {
            error = 2;
        }
        output.Write(unchecked((ushort)op.Value));
        output.Write(source);
        output.Write(native);
        output.Write(x);
        output.Write(y);
        output.Write(width);
        output.Write(error);
        output.Write(result);
    }

    private static void Pair(BinaryWriter output, ulong x, ulong y)
    {
        long a = unchecked((long)x);
        long b = unchecked((long)y);
        int count = unchecked((int)y);
        void Check(OpCode op, Func<ulong> eval, byte width = 64) =>
            Write(output, op, 64, 0, x, y, width, eval);
        Check(Add, () => unchecked(x + y));
        Check(Sub, () => unchecked(x - y));
        Check(Mul, () => unchecked(x * y));
        Check(Add_Ovf, () => Bits(checked(a + b)));
        Check(Sub_Ovf, () => Bits(checked(a - b)));
        Check(Mul_Ovf, () => Bits(checked(a * b)));
        Check(Add_Ovf_Un, () => checked(x + y));
        Check(Sub_Ovf_Un, () => checked(x - y));
        Check(Mul_Ovf_Un, () => checked(x * y));
        Check(Div, () => Bits(a / b));
        Check(Rem, () => Bits(a % b));
        Check(Div_Un, () => x / y);
        Check(Rem_Un, () => x % y);
        Check(And, () => x & y);
        Check(Or, () => x | y);
        Check(Xor, () => x ^ y);
        Check(Neg, () => Bits(unchecked(-a)));
        Check(Not, () => ~x);
        Check(Shl, () => x << count);
        Check(Shr, () => Bits(a >> count));
        Check(Shr_Un, () => x >> count);
        Check(Ceq, () => Test(a == b), 32);
        Check(Clt, () => Test(a < b), 32);
        Check(Cgt, () => Test(a > b), 32);
        Check(Clt_Un, () => Test(x < y), 32);
        Check(Cgt_Un, () => Test(x > y), 32);
        Check(Brtrue, () => Test(x != 0), 32);
        Check(Brfalse, () => Test(x == 0), 32);
        Check(Beq, () => Test(x == y), 32);
        Check(Bne_Un, () => Test(x != y), 32);
        Check(Bge, () => Test(a >= b), 32);
        Check(Bgt, () => Test(a > b), 32);
        Check(Ble, () => Test(a <= b), 32);
        Check(Blt, () => Test(a < b), 32);
        Check(Bge_Un, () => Test(x >= y), 32);
        Check(Bgt_Un, () => Test(x > y), 32);
        Check(Ble_Un, () => Test(x <= y), 32);
        Check(Blt_Un, () => Test(x < y), 32);
    }

    private static void Casts(BinaryWriter output, ulong raw, byte source, byte native)
    {
        ulong u = source == 32 ? (uint)raw : raw;
        long s = source == 32 ? unchecked((int)raw) : unchecked((long)raw);
        void Check(OpCode op, Func<ulong> eval, byte width = 32) =>
            Write(output, op, source, native, u, 0, width, eval);
        Check(Conv_I1, () => Low(unchecked((sbyte)s)));
        Check(Conv_U1, () => unchecked((byte)u));
        Check(Conv_I2, () => Low(unchecked((short)s)));
        Check(Conv_U2, () => unchecked((ushort)u));
        Check(Conv_I4, () => Low(unchecked((int)s)));
        Check(Conv_U4, () => unchecked((uint)u));
        Check(Conv_I8, () => Bits(s), 64);
        Check(Conv_U8, () => u, 64);
        Check(Conv_Ovf_I1, () => Low(checked((sbyte)s)));
        Check(Conv_Ovf_U1, () => checked((byte)s));
        Check(Conv_Ovf_I2, () => Low(checked((short)s)));
        Check(Conv_Ovf_U2, () => checked((ushort)s));
        Check(Conv_Ovf_I4, () => Low(checked((int)s)));
        Check(Conv_Ovf_U4, () => checked((uint)s));
        Check(Conv_Ovf_I8, () => Bits(s), 64);
        Check(Conv_Ovf_U8, () => checked((ulong)s), 64);
        Check(Conv_Ovf_I1_Un, () => Low(checked((sbyte)u)));
        Check(Conv_Ovf_U1_Un, () => checked((byte)u));
        Check(Conv_Ovf_I2_Un, () => Low(checked((short)u)));
        Check(Conv_Ovf_U2_Un, () => checked((ushort)u));
        Check(Conv_Ovf_I4_Un, () => Low(checked((int)u)));
        Check(Conv_Ovf_U4_Un, () => checked((uint)u));
        Check(Conv_Ovf_I8_Un, () => Bits(checked((long)u)), 64);
        Check(Conv_Ovf_U8_Un, () => u, 64);
        Check(Conv_I, () => native == 32 ? Low(unchecked((int)s)) : Bits(s), native);
        Check(Conv_U, () => native == 32 ? unchecked((uint)u) : u, native);
        Check(Conv_Ovf_I, () => native == 32 ? Low(checked((int)s)) : Bits(s), native);
        Check(Conv_Ovf_U, () => native == 32 ? checked((uint)s) : checked((ulong)s), native);
        Check(Conv_Ovf_I_Un, () => native == 32 ? Low(checked((int)u)) : Bits(checked((long)u)), native);
        Check(Conv_Ovf_U_Un, () => native == 32 ? checked((uint)u) : u, native);
    }

    private static void ConvertAll(BinaryWriter output, ulong raw)
    {
        Casts(output, raw, 32, 32);
        Casts(output, raw, 32, 64);
        Casts(output, raw, 64, 32);
        Casts(output, raw, 64, 64);
    }

    public static void Main(string[] args)
    {
        using var output = new BinaryWriter(File.Create(args[0]));
        foreach (ulong a in Boundary)
        {
            foreach (ulong b in Boundary)
                Pair(output, a, b);
            ConvertAll(output, a);
        }
        for (int i = 0; i < 512; ++i)
        {
            ulong a = Next();
            Pair(output, a, Next());
            ConvertAll(output, a);
        }
        Console.WriteLine($"{Environment.Version} {Boundary.Length} {output.BaseStream.Position / 30}");
    }
}
