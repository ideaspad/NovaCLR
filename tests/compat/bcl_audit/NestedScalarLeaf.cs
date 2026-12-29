#if TWIN
namespace System.Text
{
    public static class Ascii
    {
        public static bool IsValid(char x) => x == (char)0x100;
        public static bool IsValid(byte x) => x == 128;
    }
}
#elif BRIDGE
extern alias twin;
using System;
using System.Numerics;
using System.Text;
using UserAscii = twin::System.Text.Ascii;

public static class Bridge
{
    public static int Pair(char x) =>
        (Ascii.IsValid(x) ? 1 : 0) + (Ascii.IsValid((byte)x) ? 2 : 0) + (Ascii.IsValid(x) ? 4 : 0);

    public static int Both(char x) =>
        (UserAscii.IsValid(x) ? 1 : 0) + (Ascii.IsValid(x) ? 2 : 0) +
        (Ascii.IsValid((byte)x) ? 4 : 0) + (UserAscii.IsValid((byte)x) ? 8 : 0);

    public static int TwinOnly(char x) =>
        (UserAscii.IsValid(x) ? 1 : 0) + (UserAscii.IsValid((byte)x) ? 2 : 0);

    public static long Signed(nint x, int step)
    {
        nint y = IntPtr.Add(x, step);
        return IntPtr.Subtract(IntPtr.Add(y, 1), 2);
    }

    public static ulong Unsigned(nuint x, int step) =>
        UIntPtr.Add(UIntPtr.Subtract(x, step), -1);

    public static bool Old(float x) => float.IsNaN(x);
    public static double NonLeaf(double x) => Math.Sin(x);
    public static int Chain(int x)
    {
        uint left = BitOperations.RotateLeft(unchecked((uint)x ^ 0x81234567u), x);
        uint right = BitOperations.RotateRight(left, unchecked(x + 17));
        return unchecked((int)right) ^ (BitOperations.IsPow2((uint)x) ? 1 : 0);
    }
}
#else
using System;
using System.Numerics;
using System.Reflection;
using System.Reflection.Emit;
using System.Linq;

public static class NestedScalarLeaf
{
    public static int Pair(int x) => Bridge.Pair((char)(x == int.MinValue ? 0x100 : x + 127));
    public static int Both(int x) => Bridge.Both((char)(x == int.MinValue ? 0x100 : x + 127));
    public static int TwinOnly(int x) => Bridge.TwinOnly((char)(x == int.MinValue ? 0x100 : x + 127));

    public static int Signed(int x)
    {
        long y = Bridge.Signed((nint)(((long)x << 32) | 0xfffffff0L), x);
        return (int)(y ^ (y >> 32));
    }
    public static int Unsigned(int x)
    {
        ulong y = Bridge.Unsigned((nuint)(((ulong)(uint)x << 32) | 16UL), x);
        return (int)(y ^ (y >> 32));
    }

    public static int Twice(int x) => 3 * Bridge.Pair((char)x) + Bridge.Pair((char)(x + 128));
    public static int Old(int x) => Bridge.Old(x == -1 ? float.NaN : x) ? 1 : 0;
    public static int Intrinsic(int x) => BitOperations.IsPow2((uint)x) ? 1 : 0;
    public static int NonLeaf(int x) => (int)Bridge.NonLeaf(x);
    public static int Left(int x) => unchecked((int)BitOperations.RotateLeft((uint)x ^ 0x81234567u, x + 32));
    public static int Right(int x) => unchecked((int)BitOperations.RotateRight((uint)x ^ 0x81234567u, x - 32));
    public static int SignedLeft(int x) => int.RotateLeft(x ^ 0x12345678, x);
    public static int SignedRight(int x) => int.RotateRight(x ^ 0x12345678, x);
    public static int Chain(int x) => Bridge.Chain(x);
    public static int Choose(int x) => BitOperations.IsPow2((uint)x)
        ? (int)BitOperations.RotateLeft((uint)x, 1)
        : (int)BitOperations.RotateRight((uint)x, 1);
    public static int Control(int x) => BitOperations.PopCount((uint)x);

    static void Write(string name, Func<int, int> method) =>
        Console.WriteLine($"NestedScalarLeaf\t{name}\t{method(0)}\t{method(1)}\t{method(-1)}\t{method(int.MinValue)}\t{method(int.MaxValue)}");

    // Reference-only inventory. Execution and branch selection are checked separately.
    static void Sites()
    {
        var ops = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
            .Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => (ushort)op.Value);
        foreach (var owner in new[] { typeof(NestedScalarLeaf), typeof(Bridge) })
        foreach (var method in owner.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly))
        {
            if (method.Name == "Main") continue;
            var bytes = method.GetMethodBody().GetILAsByteArray();
            for (int i = 0; i < bytes.Length; )
            {
                int offset = i;
                ushort op = bytes[i++];
                if (op == 0xfe) op = (ushort)(0xfe00 | bytes[i++]);
                if (op == 0x28)
                {
                    int member = BitConverter.ToInt32(bytes, i);
                    var target = method.Module.ResolveMethod(member);
                    Console.WriteLine($"{owner.Name}\t{method.Name}\t{method.MetadataToken:X8}\tIL_{offset:X4}\t" +
                        $"{member:X8}\t{target.Module.Assembly.GetName().Name}\t{target.MetadataToken:X8}\t" +
                        $"{target.DeclaringType.FullName}::{target.Name}\t" +
                        $"{Convert.ToHexString(method.Module.ResolveSignature(member))}");
                }
                i += ops[op].OperandType switch
                {
                    OperandType.InlineNone => 0,
                    OperandType.ShortInlineI or OperandType.ShortInlineVar or OperandType.ShortInlineBrTarget => 1,
                    OperandType.InlineVar => 2,
                    OperandType.InlineI8 or OperandType.InlineR => 8,
                    OperandType.InlineSwitch => 4 + BitConverter.ToInt32(bytes, i) * 4,
                    _ => 4,
                };
            }
        }
    }

    public static void Main(string[] args)
    {
        if (args.Length != 0) { Sites(); return; }
        Write(nameof(Pair), Pair);
        Write(nameof(Both), Both);
        Write(nameof(TwinOnly), TwinOnly);
        Write(nameof(Signed), Signed);
        Write(nameof(Unsigned), Unsigned);
        Write(nameof(Twice), Twice);
        Write(nameof(Old), Old);
        Write(nameof(Intrinsic), Intrinsic);
        Write(nameof(Left), Left);
        Write(nameof(Right), Right);
        Write(nameof(SignedLeft), SignedLeft);
        Write(nameof(SignedRight), SignedRight);
        Write(nameof(Chain), Chain);
        Write(nameof(Choose), Choose);
        Write(nameof(Control), Control);
    }
}
#endif
