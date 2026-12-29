#pragma warning disable SYSLIB5003 // Exercise the pinned SVE and SVE2 capability flags.
using System.Runtime.Intrinsics;
using Arm = System.Runtime.Intrinsics.Arm;
using X86 = System.Runtime.Intrinsics.X86;
using Wasm = System.Runtime.Intrinsics.Wasm;

public static class Hardware23Cases
{
    public static int Arm0(int x)
    {
        int flags = 0;
        if (Arm.AdvSimd.IsSupported) flags |= 1;
        if (Arm.AdvSimd.Arm64.IsSupported) flags |= 2;
        if (Arm.Aes.IsSupported) flags |= 4;
        if (Arm.Aes.Arm64.IsSupported) flags |= 8;
        if (Arm.ArmBase.IsSupported) flags |= 16;
        if (Arm.ArmBase.Arm64.IsSupported) flags |= 32;
        if (Arm.Crc32.IsSupported) flags |= 64;
        if (Arm.Crc32.Arm64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!Arm.ArmBase.IsSupported || X86.X86Base.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int Arm1(int x)
    {
        int flags = 0;
        if (Arm.Dp.IsSupported) flags |= 1;
        if (Arm.Dp.Arm64.IsSupported) flags |= 2;
        if (Arm.Rdm.IsSupported) flags |= 4;
        if (Arm.Rdm.Arm64.IsSupported) flags |= 8;
        if (Arm.Sha1.IsSupported) flags |= 16;
        if (Arm.Sha1.Arm64.IsSupported) flags |= 32;
        if (Arm.Sha256.IsSupported) flags |= 64;
        if (Arm.Sha256.Arm64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!Arm.ArmBase.IsSupported || X86.X86Base.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int Arm2(int x)
    {
        int flags = 0;
        if (Arm.Sve.IsSupported) flags |= 1;
        if (Arm.Sve.Arm64.IsSupported) flags |= 2;
        if (Arm.Sve2.IsSupported) flags |= 4;
        if (Arm.Sve2.Arm64.IsSupported) flags |= 8;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!Arm.ArmBase.IsSupported || X86.X86Base.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X860(int x)
    {
        int flags = 0;
        if (X86.Aes.IsSupported) flags |= 1;
        if (X86.Aes.X64.IsSupported) flags |= 2;
        if (X86.Avx.IsSupported) flags |= 4;
        if (X86.Avx.X64.IsSupported) flags |= 8;
        if (X86.Avx10v1.IsSupported) flags |= 16;
        if (X86.Avx10v1.V512.IsSupported) flags |= 32;
        if (X86.Avx10v1.V512.X64.IsSupported) flags |= 64;
        if (X86.Avx10v1.X64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X861(int x)
    {
        int flags = 0;
        if (X86.Avx10v2.IsSupported) flags |= 1;
        if (X86.Avx10v2.V512.IsSupported) flags |= 2;
        if (X86.Avx10v2.V512.X64.IsSupported) flags |= 4;
        if (X86.Avx10v2.X64.IsSupported) flags |= 8;
        if (X86.Avx2.IsSupported) flags |= 16;
        if (X86.Avx2.X64.IsSupported) flags |= 32;
        if (X86.Avx512BW.IsSupported) flags |= 64;
        if (X86.Avx512BW.VL.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X862(int x)
    {
        int flags = 0;
        if (X86.Avx512BW.X64.IsSupported) flags |= 1;
        if (X86.Avx512CD.IsSupported) flags |= 2;
        if (X86.Avx512CD.VL.IsSupported) flags |= 4;
        if (X86.Avx512CD.X64.IsSupported) flags |= 8;
        if (X86.Avx512DQ.IsSupported) flags |= 16;
        if (X86.Avx512DQ.VL.IsSupported) flags |= 32;
        if (X86.Avx512DQ.X64.IsSupported) flags |= 64;
        if (X86.Avx512F.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X863(int x)
    {
        int flags = 0;
        if (X86.Avx512F.VL.IsSupported) flags |= 1;
        if (X86.Avx512F.X64.IsSupported) flags |= 2;
        if (X86.Avx512Vbmi.IsSupported) flags |= 4;
        if (X86.Avx512Vbmi.VL.IsSupported) flags |= 8;
        if (X86.Avx512Vbmi.X64.IsSupported) flags |= 16;
        if (X86.Avx512Vbmi2.IsSupported) flags |= 32;
        if (X86.Avx512Vbmi2.VL.IsSupported) flags |= 64;
        if (X86.Avx512Vbmi2.X64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X864(int x)
    {
        int flags = 0;
        if (X86.AvxVnni.IsSupported) flags |= 1;
        if (X86.AvxVnni.X64.IsSupported) flags |= 2;
        if (X86.AvxVnniInt16.IsSupported) flags |= 4;
        if (X86.AvxVnniInt16.V512.IsSupported) flags |= 8;
        if (X86.AvxVnniInt16.X64.IsSupported) flags |= 16;
        if (X86.AvxVnniInt8.IsSupported) flags |= 32;
        if (X86.AvxVnniInt8.V512.IsSupported) flags |= 64;
        if (X86.AvxVnniInt8.X64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X865(int x)
    {
        int flags = 0;
        if (X86.Bmi1.IsSupported) flags |= 1;
        if (X86.Bmi1.X64.IsSupported) flags |= 2;
        if (X86.Bmi2.IsSupported) flags |= 4;
        if (X86.Bmi2.X64.IsSupported) flags |= 8;
        if (X86.Fma.IsSupported) flags |= 16;
        if (X86.Fma.X64.IsSupported) flags |= 32;
        if (X86.Gfni.IsSupported) flags |= 64;
        if (X86.Gfni.V256.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X866(int x)
    {
        int flags = 0;
        if (X86.Gfni.V512.IsSupported) flags |= 1;
        if (X86.Gfni.X64.IsSupported) flags |= 2;
        if (X86.Lzcnt.IsSupported) flags |= 4;
        if (X86.Lzcnt.X64.IsSupported) flags |= 8;
        if (X86.Pclmulqdq.IsSupported) flags |= 16;
        if (X86.Pclmulqdq.V256.IsSupported) flags |= 32;
        if (X86.Pclmulqdq.V512.IsSupported) flags |= 64;
        if (X86.Pclmulqdq.X64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X867(int x)
    {
        int flags = 0;
        if (X86.Popcnt.IsSupported) flags |= 1;
        if (X86.Popcnt.X64.IsSupported) flags |= 2;
        if (X86.Sse.IsSupported) flags |= 4;
        if (X86.Sse.X64.IsSupported) flags |= 8;
        if (X86.Sse2.IsSupported) flags |= 16;
        if (X86.Sse2.X64.IsSupported) flags |= 32;
        if (X86.Sse3.IsSupported) flags |= 64;
        if (X86.Sse3.X64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X868(int x)
    {
        int flags = 0;
        if (X86.Sse41.IsSupported) flags |= 1;
        if (X86.Sse41.X64.IsSupported) flags |= 2;
        if (X86.Sse42.IsSupported) flags |= 4;
        if (X86.Sse42.X64.IsSupported) flags |= 8;
        if (X86.Ssse3.IsSupported) flags |= 16;
        if (X86.Ssse3.X64.IsSupported) flags |= 32;
        if (X86.X86Base.IsSupported) flags |= 64;
        if (X86.X86Base.X64.IsSupported) flags |= 128;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int X869(int x)
    {
        int flags = 0;
        if (X86.X86Serialize.IsSupported) flags |= 1;
        if (X86.X86Serialize.X64.IsSupported) flags |= 2;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!X86.X86Base.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int Wasm0(int x)
    {
        int flags = 0;
        if (Wasm.PackedSimd.IsSupported) flags |= 1;
#if RAW_FLAGS
        return flags ^ x;
#else
        if (flags != 0 && (!Wasm.PackedSimd.IsSupported || Arm.ArmBase.IsSupported)) return ~x;
        return x;
#endif
    }

    public static int Vector64Shape(int x)
    {
        int sum = 0;
        if (Vector64<sbyte>.IsSupported) sum += Vector64<sbyte>.Count * sizeof(sbyte);
        if (Vector64<byte>.IsSupported) sum += Vector64<byte>.Count * sizeof(byte);
        if (Vector64<short>.IsSupported) sum += Vector64<short>.Count * sizeof(short);
        if (Vector64<ushort>.IsSupported) sum += Vector64<ushort>.Count * sizeof(ushort);
        if (Vector64<int>.IsSupported) sum += Vector64<int>.Count * sizeof(int);
        if (Vector64<uint>.IsSupported) sum += Vector64<uint>.Count * sizeof(uint);
        if (Vector64<long>.IsSupported) sum += Vector64<long>.Count * sizeof(long);
        if (Vector64<ulong>.IsSupported) sum += Vector64<ulong>.Count * sizeof(ulong);
        if (Vector64<float>.IsSupported) sum += Vector64<float>.Count * sizeof(float);
        if (Vector64<double>.IsSupported) sum += Vector64<double>.Count * sizeof(double);
        if (Vector64<nint>.IsSupported) sum += Vector64<nint>.Count * System.IntPtr.Size;
        if (Vector64<nuint>.IsSupported) sum += Vector64<nuint>.Count * System.IntPtr.Size;
        if (Vector64<bool>.IsSupported || Vector64<char>.IsSupported) return ~x;
#if RAW_FLAGS
        if (Vector64.IsHardwareAccelerated) return ~x;
#else
        if (Vector64.IsHardwareAccelerated && !Vector64<int>.IsSupported) return ~x;
#endif
        return x ^ sum;
    }

    public static int Vector128Shape(int x)
    {
        int sum = 0;
        if (Vector128<sbyte>.IsSupported) sum += Vector128<sbyte>.Count * sizeof(sbyte);
        if (Vector128<byte>.IsSupported) sum += Vector128<byte>.Count * sizeof(byte);
        if (Vector128<short>.IsSupported) sum += Vector128<short>.Count * sizeof(short);
        if (Vector128<ushort>.IsSupported) sum += Vector128<ushort>.Count * sizeof(ushort);
        if (Vector128<int>.IsSupported) sum += Vector128<int>.Count * sizeof(int);
        if (Vector128<uint>.IsSupported) sum += Vector128<uint>.Count * sizeof(uint);
        if (Vector128<long>.IsSupported) sum += Vector128<long>.Count * sizeof(long);
        if (Vector128<ulong>.IsSupported) sum += Vector128<ulong>.Count * sizeof(ulong);
        if (Vector128<float>.IsSupported) sum += Vector128<float>.Count * sizeof(float);
        if (Vector128<double>.IsSupported) sum += Vector128<double>.Count * sizeof(double);
        if (Vector128<nint>.IsSupported) sum += Vector128<nint>.Count * System.IntPtr.Size;
        if (Vector128<nuint>.IsSupported) sum += Vector128<nuint>.Count * System.IntPtr.Size;
        if (Vector128<bool>.IsSupported || Vector128<char>.IsSupported) return ~x;
#if RAW_FLAGS
        if (Vector128.IsHardwareAccelerated) return ~x;
#else
        if (Vector128.IsHardwareAccelerated && !Vector128<int>.IsSupported) return ~x;
#endif
        return x ^ sum;
    }

    public static int Vector256Shape(int x)
    {
        int sum = 0;
        if (Vector256<sbyte>.IsSupported) sum += Vector256<sbyte>.Count * sizeof(sbyte);
        if (Vector256<byte>.IsSupported) sum += Vector256<byte>.Count * sizeof(byte);
        if (Vector256<short>.IsSupported) sum += Vector256<short>.Count * sizeof(short);
        if (Vector256<ushort>.IsSupported) sum += Vector256<ushort>.Count * sizeof(ushort);
        if (Vector256<int>.IsSupported) sum += Vector256<int>.Count * sizeof(int);
        if (Vector256<uint>.IsSupported) sum += Vector256<uint>.Count * sizeof(uint);
        if (Vector256<long>.IsSupported) sum += Vector256<long>.Count * sizeof(long);
        if (Vector256<ulong>.IsSupported) sum += Vector256<ulong>.Count * sizeof(ulong);
        if (Vector256<float>.IsSupported) sum += Vector256<float>.Count * sizeof(float);
        if (Vector256<double>.IsSupported) sum += Vector256<double>.Count * sizeof(double);
        if (Vector256<nint>.IsSupported) sum += Vector256<nint>.Count * System.IntPtr.Size;
        if (Vector256<nuint>.IsSupported) sum += Vector256<nuint>.Count * System.IntPtr.Size;
        if (Vector256<bool>.IsSupported || Vector256<char>.IsSupported) return ~x;
#if RAW_FLAGS
        if (Vector256.IsHardwareAccelerated) return ~x;
#else
        if (Vector256.IsHardwareAccelerated && !Vector256<int>.IsSupported) return ~x;
#endif
        return x ^ sum;
    }

    public static int Vector512Shape(int x)
    {
        int sum = 0;
        if (Vector512<sbyte>.IsSupported) sum += Vector512<sbyte>.Count * sizeof(sbyte);
        if (Vector512<byte>.IsSupported) sum += Vector512<byte>.Count * sizeof(byte);
        if (Vector512<short>.IsSupported) sum += Vector512<short>.Count * sizeof(short);
        if (Vector512<ushort>.IsSupported) sum += Vector512<ushort>.Count * sizeof(ushort);
        if (Vector512<int>.IsSupported) sum += Vector512<int>.Count * sizeof(int);
        if (Vector512<uint>.IsSupported) sum += Vector512<uint>.Count * sizeof(uint);
        if (Vector512<long>.IsSupported) sum += Vector512<long>.Count * sizeof(long);
        if (Vector512<ulong>.IsSupported) sum += Vector512<ulong>.Count * sizeof(ulong);
        if (Vector512<float>.IsSupported) sum += Vector512<float>.Count * sizeof(float);
        if (Vector512<double>.IsSupported) sum += Vector512<double>.Count * sizeof(double);
        if (Vector512<nint>.IsSupported) sum += Vector512<nint>.Count * System.IntPtr.Size;
        if (Vector512<nuint>.IsSupported) sum += Vector512<nuint>.Count * System.IntPtr.Size;
        if (Vector512<bool>.IsSupported || Vector512<char>.IsSupported) return ~x;
#if RAW_FLAGS
        if (Vector512.IsHardwareAccelerated) return ~x;
#else
        if (Vector512.IsHardwareAccelerated && !Vector512<int>.IsSupported) return ~x;
#endif
        return x ^ sum;
    }

}
