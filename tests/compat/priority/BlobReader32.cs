using System;
using System.Reflection.Metadata;

public static unsafe class BlobReader32Cases
{
    private static int Mix(int a, int b) => unchecked((a * 31) ^ b);

    public static int Numbers(int x)
    {
        byte* p = stackalloc byte[64];
        for (int i = 0; i < 64; i++) p[i] = (byte)(x + 71 * i);
        var r = new BlobReader(p, 64);
        int h = Mix(r.Length, r.ReadBoolean() ? 1 : 0);
        h = Mix(h, r.ReadSByte());
        h = Mix(h, r.ReadByte());
        h = Mix(h, r.ReadChar());
        h = Mix(h, r.ReadInt16());
        h = Mix(h, r.ReadUInt16());
        h = Mix(h, r.ReadInt32());
        h = Mix(h, (int)r.ReadUInt32());
        h = Mix(h, (int)(r.ReadInt64() >> 13));
        h = Mix(h, (int)(r.ReadUInt64() >> 27));
        h = Mix(h, BitConverter.SingleToInt32Bits(r.ReadSingle()));
        h = Mix(h, (int)BitConverter.DoubleToInt64Bits(r.ReadDouble()));
        return Mix(Mix(h, r.Offset), r.RemainingBytes);
    }

    public static int Views(int x)
    {
        byte* p = stackalloc byte[18];
        for (int i = 0; i < 18; i++) p[i] = (byte)i;
        var a = new BlobReader(p + 1, 15);
        a.ReadByte();
        var b = a;
        a.Align(4);
        p[5] = (byte)x;
        int n = Mix(a.IndexOf(9), b.IndexOf(4));
        n = Mix(n, a.ReadByte());
        n = Mix(n, b.ReadByte());
        b.Offset = 10;
        n = Mix(n, b.IndexOf(3));
        b.Reset();
        return Mix(Mix(Mix(n, a.Offset), b.Offset), b.ReadByte());
    }

    public static int Bytes(int x)
    {
        byte* p = stackalloc byte[12];
        for (int i = 0; i < 12; i++) p[i] = (byte)(x ^ i);
        var r = new BlobReader(p, 12);
        byte[] first = r.ReadBytes(5);
        var second = new byte[9];
        r.ReadBytes(7, second, 1);
        int h = r.RemainingBytes;
        for (int i = 0; i < first.Length; i++) h = Mix(h, first[i]);
        for (int i = 0; i < second.Length; i++) h = Mix(h, second[i]);
        return h;
    }

    public static int Compressed(int x)
    {
        byte* p = stackalloc byte[4];
        p[1] = (byte)x; p[2] = 32; p[3] = 91;
        int h = x;
        for (int i = 0; i < 256; i++)
        {
            p[0] = (byte)i;
            var r = new BlobReader(p, 4);
            var s = r;
            bool ok = r.TryReadCompressedInteger(out int u);
            bool sign = s.TryReadCompressedSignedInteger(out int v);
            h = Mix(Mix(h, u), v);
            h = Mix(h, r.Offset + s.Offset);
            if (ok && sign)
            {
                r.Reset();
                s.Reset();
                h = Mix(Mix(h, r.ReadCompressedInteger()), s.ReadCompressedSignedInteger());
            }
            r.Reset();
            s.Reset();
            h = Mix(h, (int)r.ReadSignatureTypeCode());
            h = Mix(h, (int)s.ReadSerializationTypeCode());
        }
        return h;
    }

    public static int Bounds(int x)
    {
        byte* p = stackalloc byte[4];
        p[0] = 0xc0;
        var r = new BlobReader(p, 1);
        int n = x;
        if (!r.TryReadCompressedInteger(out var value)) n = Mix(n, value);
        try { r.ReadCompressedInteger(); }
        catch (BadImageFormatException) { n ^= 11; }
        try { r.Offset = 2; }
        catch (BadImageFormatException) { n ^= 13; }
        try { r.ReadBytes(-1); }
        catch (BadImageFormatException) { n ^= 17; }
        try { r.ReadUInt64(); }
        catch (BadImageFormatException) { n ^= 23; }
        try { r.ReadBytes(1, new byte[0], 0); }
        catch (ArgumentOutOfRangeException) { n ^= 31; }
        return Mix(n, r.Offset);
    }

    public static int Text(int x)
    {
        byte* p = stackalloc byte[16];
        p[0] = 4; p[1] = 0xf0; p[2] = 0x9f; p[3] = 0x90; p[4] = 0x9f; p[5] = 0xff;
        p[6] = 0xed; p[7] = 0xa0; p[8] = 0x80; p[9] = (byte)x; p[10] = 0x22; p[11] = 0;
        var r = new BlobReader(p, 12);
        var name = r.ReadSerializedString();
        int h = Mix(name![0], name[1]);
        if (r.ReadSerializedString() == null) h ^= 11;
        var bad = r.ReadUTF8(3);
        h = Mix(Mix(h, bad.Length), bad[0]);
        var wide = r.ReadUTF16(3);
        return Mix(Mix(h, wide[0]), r.Offset);
    }

    public static int Values(int x)
    {
        byte* p = stackalloc byte[40];
        for (int i = 0; i < 40; i++) p[i] = (byte)(i < 16 ? i : 0);
        p[16] = 0x82;
        p[17] = 15;
        p[29] = (byte)x;
        var r = new BlobReader(p, 37);
        var g = r.ReadGuid();
        int n = g == new Guid("03020100-0504-0706-0809-0a0b0c0d0e0f") ? 1 : 0;
        if (r.ReadDecimal() == -0.15m) n ^= 3;
        return Mix(n, (int)r.ReadDateTime().Ticks);
    }

    public static int Constants(int x)
    {
        byte* p = stackalloc byte[16];
        for (int i = 0; i < 16; i++) p[i] = (byte)(x + i);
        var r = new BlobReader(p, 16);
        int n = (int)r.ReadConstant(ConstantTypeCode.Int32)!;
        n = Mix(n, (int)(long)r.ReadConstant(ConstantTypeCode.Int64)!);
        n = Mix(n, (short)r.ReadConstant(ConstantTypeCode.Int16)!);
        try { r.ReadConstant((ConstantTypeCode)255); }
        catch (ArgumentOutOfRangeException) { n ^= 31; }
        return Mix(n, r.Offset);
    }

    public static int Empty(int x)
    {
        BlobReader r = default;
        int n = Mix(x, r.Length);
        if (!r.TryReadCompressedSignedInteger(out int signed)) n = Mix(n, signed);
        try { r.ReadByte(); }
        catch (BadImageFormatException) { n ^= 7; }
        try { r.ReadSerializedString(); }
        catch (BadImageFormatException) { n ^= 11; }
        try { r.ReadUTF8(0); }
        catch (ArgumentNullException) { n ^= 17; }
        n = Mix(n, r.ReadUTF16(0).Length);
        n = Mix(n, r.ReadBytes(0).Length);
        return Mix(n, r.IndexOf(3));
    }

    public static int Truncated(int x)
    {
        byte* p = stackalloc byte[16];
        for (int i = 0; i < 16; i++) p[i] = 255;
        var r = new BlobReader(p, 16);
        int n = x;
        try { r.ReadDecimal(); }
        catch (BadImageFormatException) { n = Mix(n, r.Offset); }
        r.Reset();
        try { r.ReadDateTime(); }
        catch (ArgumentOutOfRangeException) { n = Mix(n, r.Offset); }
        r.Reset();
        p[0] = 32;
        try { r.ReadSerializedString(); }
        catch (BadImageFormatException) { n = Mix(n, r.Offset); }
        try { r.ReadGuid(); }
        catch (BadImageFormatException) { n = Mix(n, r.Offset); }
        r.Reset();
        p[0] = 0xe0;
        try { r.ReadSerializedString(); }
        catch (BadImageFormatException) { n = Mix(n, r.Offset); }
        return n;
    }
}
