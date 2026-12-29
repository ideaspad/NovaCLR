using System;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;

public static class Symbols32Cases
{
    private static int Mix(int a, int b) => unchecked((a * 31) ^ b);

    private static int Bytes(int value, byte[] data)
    {
        for (int i = 0; i < data.Length; i++) value = Mix(value, data[i]);
        return Mix(value, data.Length);
    }

    public static int BuilderNumbers(int x)
    {
        var w = new BlobBuilder(8);
        w.WriteBoolean(x < 0);
        w.WriteByte((byte)x);
        w.WriteSByte((sbyte)(x + 1));
        w.WriteInt16((short)(x + 2));
        w.WriteUInt16((ushort)x);
        w.WriteInt16BE((short)(x + 4));
        w.WriteUInt16BE((ushort)x);
        w.WriteInt32(x + 0x123456);
        w.WriteUInt32((uint)x);
        w.WriteInt32BE(x ^ 0x123456);
        w.WriteUInt32BE((uint)x);
        w.WriteInt64((long)x << 31);
        w.WriteUInt64((ulong)x);
        w.WriteSingle((float)x);
        w.WriteDouble((double)x);
        w.WriteReference(x, true);
        w.WriteReference(x, false);
        return Bytes(w.Count, w.ToArray());
    }

    public static int BuilderValues(int x)
    {
        var w = new BlobBuilder(0);
        w.WriteGuid(new Guid("11223344-5566-7788-9900-aabbccddeeff"));
        w.WriteDateTime(new DateTime((long)(x & 255), DateTimeKind.Utc));
        w.WriteDecimal(x < 0 ? -12345.670m : 345.125m);
        return Bytes(x, w.ToArray());
    }

    public static int BuilderStrings(int x)
    {
        var w = new BlobBuilder(12);
        w.WriteUTF16("汉\0字");
        w.WriteUTF16(new char[] { 'n', (char)x, 'v' });
        w.WriteUTF8("abc\u00ff\u4e00\ud83d\udc1f\ud800", false);
        w.WriteUTF8("A\udc00", true);
        w.WriteSerializedString("é\ud800");
        w.WriteSerializedString(null);
        w.WriteUserString(x < 0 ? "a'b" : "123\t\n");
        w.WriteUserString("中文");
        return Bytes(x, w.ToArray());
    }

    public static int BuilderCompressed(int x)
    {
        var w = new BlobBuilder(32);
        w.WriteCompressedInteger(127);
        w.WriteCompressedInteger(128);
        w.WriteCompressedInteger(16384);
        w.WriteCompressedInteger(0x1fffffff);
        w.WriteCompressedSignedInteger(-64);
        w.WriteCompressedSignedInteger(-65);
        w.WriteCompressedSignedInteger(-8192);
        w.WriteCompressedSignedInteger(-8193);
        w.WriteCompressedSignedInteger(-0x10000000);
        w.WriteCompressedSignedInteger(0xfffffff);
        int n = x;
        try { w.WriteCompressedInteger(x); }
        catch (ArgumentOutOfRangeException) { n ^= 11; }
        try { w.WriteCompressedSignedInteger(x); }
        catch (ArgumentOutOfRangeException) { n ^= 17; }
        return Bytes(n, w.ToArray());
    }

    public static int BuilderSlices(int x)
    {
        var w = new BlobBuilder(8);
        var data = new byte[] { 2, 3, (byte)x, 5, 7 };
        w.WriteBytes(data);
        w.WriteBytes(data, 1, 3);
        w.WriteBytes(33, 13);
        w.Align(8);
        w.PadTo(30);
        int n = Bytes(x, w.ToArray(2, 11));
        n = Bytes(n, w.ToArray());
        w.Clear();
        w.WriteBytes((byte)x, 4);
        return Bytes(n, w.ToArray());
    }

    public static int WriterNumbers(int x)
    {
        var w = new BlobWriter(96);
        w.WriteBoolean(x < 0);
        w.WriteByte((byte)x);
        w.WriteSByte((sbyte)(x + 1));
        w.WriteInt16((short)(x + 2));
        w.WriteUInt16((ushort)x);
        w.WriteInt16BE((short)(x + 4));
        w.WriteUInt16BE((ushort)x);
        w.WriteInt32(x + 0x123456);
        w.WriteUInt32((uint)x);
        w.WriteInt32BE(x ^ 0x123456);
        w.WriteUInt32BE((uint)x);
        w.WriteInt64((long)x << 31);
        w.WriteUInt64((ulong)x);
        w.WriteSingle((float)x);
        w.WriteDouble((double)x);
        w.WriteReference(x, true);
        w.WriteReference(x, false);
        return Bytes(w.Offset, w.ToArray());
    }

    public static int WriterValues(int x)
    {
        var w = new BlobWriter(64);
        w.WriteGuid(new Guid("11223344-5566-7788-9900-aabbccddeeff"));
        w.WriteDateTime(new DateTime((long)(x & 255), DateTimeKind.Utc));
        w.WriteDecimal(x < 0 ? -12345.670m : 345.125m);
        return Bytes(x, w.ToArray());
    }

    public static int WriterStrings(int x)
    {
        var w = new BlobWriter(192);
        w.WriteUTF16("汉\0字");
        w.WriteUTF16(new char[] { 'n', (char)x, 'v' });
        w.WriteUTF8("abc\u00ff\u4e00\ud83d\udc1f\ud800", false);
        w.WriteUTF8("A\udc00", true);
        w.WriteSerializedString("é\ud800");
        w.WriteSerializedString(null);
        w.WriteUserString(x < 0 ? "a'b" : "123\t\n");
        w.WriteUserString("中文");
        return Bytes(x, w.ToArray());
    }

    public static int WriterCompressed(int x)
    {
        var w = new BlobWriter(96);
        w.WriteCompressedInteger(127);
        w.WriteCompressedInteger(128);
        w.WriteCompressedInteger(16384);
        w.WriteCompressedInteger(0x1fffffff);
        w.WriteCompressedSignedInteger(-64);
        w.WriteCompressedSignedInteger(-65);
        w.WriteCompressedSignedInteger(-8192);
        w.WriteCompressedSignedInteger(-8193);
        w.WriteCompressedSignedInteger(-0x10000000);
        w.WriteCompressedSignedInteger(0xfffffff);
        int n = x;
        try { w.WriteCompressedInteger(x); }
        catch (ArgumentOutOfRangeException) { n ^= 11; }
        try { w.WriteCompressedSignedInteger(x); }
        catch (ArgumentOutOfRangeException) { n ^= 17; }
        return Bytes(n, w.ToArray());
    }

    public static int WriterSlices(int x)
    {
        var w = new BlobWriter(64);
        var data = new byte[] { 2, 3, (byte)x, 5, 7 };
        w.WriteBytes(data);
        w.WriteBytes(data, 1, 3);
        w.WriteBytes(33, 13);
        w.Align(8);
        w.PadTo(30);
        int n = Bytes(x, w.ToArray(2, 11));
        n = Bytes(n, w.ToArray());
        w.Clear();
        w.WriteBytes((byte)x, 4);
        return Bytes(n, w.ToArray());
    }

    public static int WriterViews(int x)
    {
        var original = new byte[] { 1, 2, 3, 4, 5 };
        var w = new BlobWriter(original, 1, 3);
        var copy = w;
        w.WriteByte((byte)x);
        copy.Offset = 2;
        copy.WriteByte(23);
        var same = new BlobWriter(new byte[] { (byte)x, 3, 23 });
        int n = w.ContentEquals(same) ? 1 : 0;
        n = Mix(n, w.Offset);
        n = Mix(n, copy.Offset);
        n = Mix(n, w.Length);
        n = Mix(n, w.RemainingBytes);
        n = Mix(n, copy.Blob.Length);
        n = Bytes(n, w.ToArray(0, 3));
        n = Bytes(n, original);
        return Bytes(n, copy.ToArray());
    }

    public static int WriterBounds(int x)
    {
        var w = new BlobWriter(2);
        w.WriteByte(99);
        int n = 0;
        try { w.WriteInt32(x); }
        catch (BadImageFormatException) { n |= 1; }
        try { w.Offset = 3; }
        catch (ArgumentOutOfRangeException) { n |= 2; }
        try { w.PadTo(0); }
        catch (ArgumentOutOfRangeException) { n |= 4; }
        try { w.WriteBytes(2, -1); }
        catch (ArgumentOutOfRangeException) { n |= 8; }
        return Bytes(Mix(n, w.Offset), w.ToArray());
    }

    public static int Reserved(int x)
    {
        var b = new BlobBuilder(2);
        b.WriteByte(1);
        var block = b.ReserveBytes(4);
        b.WriteBytes(0xaa, 31);
        var w = new BlobWriter(block);
        w.WriteInt32(x);
        var other = new BlobBuilder();
        b.WriteContentTo(other);
        var prefix = new BlobBuilder();
        prefix.WriteInt16(777);
        var suffix = new BlobBuilder();
        suffix.WriteByte(0x55);
        int h = (b.ContentEquals(other) ? 1 : 0) | (block.IsDefault ? 2 : 0);
        b.LinkPrefix(prefix);
        b.LinkSuffix(suffix);
        var destination = new BlobWriter(48);
        destination.WriteBytes(b);
        return Bytes(Bytes(h, b.ToArray()), destination.ToArray());
    }

    public static int BlobBytes(int x)
    {
        Blob empty = default;
        var b = new BlobBuilder();
        b.WriteByte(2);
        var block = b.ReserveBytes(2);
        var segment = block.GetBytes();
        segment[1] = (byte)x;
        return Bytes(Mix(empty.IsDefault ? 1 : 0, segment.Count), b.ToArray());
    }

    public static int Linked(int x)
    {
        var b = new BlobBuilder(4);
        var part = new BlobBuilder();
        part.WriteInt32(x);
        b.LinkSuffix(part);
        int n = part.Count;
        try { part.WriteByte(11); }
        catch (InvalidOperationException) { n ^= 17; }
        try { part.Clear(); }
        catch (InvalidOperationException) { n ^= 19; }
        return Bytes(n, b.ToArray());
    }

    public static int Signatures(int x)
    {
        var b = new BlobBuilder();
        var root = new BlobEncoder(b);
        root.Field().Type(true).Int32();
        root.FieldSignature().SZArray().String();
        root.Field().TypedReference();
        var local = root.LocalVariableSignature(3);
        local.AddVariable().Type(true, true).Boolean();
        local.AddVariable().Type().Pointer().Byte();
        local.AddVariable().TypedReference();
        var spec = root.MethodSpecificationSignature(2);
        spec.AddArgument().GenericMethodTypeParameter(x & 0xffff);
        spec.AddArgument().GenericTypeParameter(0);
        root.TypeSpecificationSignature().PrimitiveType(PrimitiveTypeCode.IntPtr);
        var m = root.MethodSignature(SignatureCallingConvention.VarArgs, 1, true);
        var p = root.PropertySignature(true);
        var n = (m.HasVarArgs ? 1 : 0) | (p.HasVarArgs ? 2 : 0);
        return Bytes(n, b.ToArray());
    }

    public static int Primitives(int x)
    {
        var b = new BlobBuilder();
        var item = new SignatureTypeEncoder(b);
        item.Boolean(); item.Char(); item.SByte(); item.Byte();
        item.Int16(); item.UInt16(); item.Int32(); item.UInt32();
        item.Int64(); item.UInt64(); item.Single(); item.Double();
        item.String(); item.IntPtr(); item.UIntPtr(); item.Object();
        item.TypedReference(); item.VoidPointer();
        int n = x;
        try { item.GenericTypeParameter(x); }
        catch (ArgumentOutOfRangeException) { n ^= 37; }
        try { item.PrimitiveType((PrimitiveTypeCode)(byte)x); }
        catch (ArgumentOutOfRangeException) { n ^= 47; }
        return Bytes(n, b.ToArray());
    }

    public static int EncoderViews(int x)
    {
        var b = new BlobBuilder(0);
        var r = new ReturnTypeEncoder(b);
        r.Type(true).UInt16();
        r.TypedReference();
        r.Void();
        var p = new ParametersEncoder(b, true);
        p.AddParameter().Type().Int64();
        p.AddParameter().TypedReference();
        var v = p.StartVarArgs();
        v.AddParameter().Type(true).Object();
        var f = new FieldTypeEncoder(b);
        f.CustomModifiers().Builder.WriteByte((byte)x);
        var m = new MethodSignatureEncoder(b, false);
        var g = new GenericTypeArgumentsEncoder(b);
        var l = new LocalVariablesEncoder(b);
        var lv = new LocalVariableTypeEncoder(b);
        var pt = new ParameterTypeEncoder(b);
        var cm = new CustomModifiersEncoder(b);
        var root = new BlobEncoder(b);
        var st = new SignatureTypeEncoder(b);
        int n = (p.HasVarArgs ? 1 : 0) | (v.HasVarArgs ? 2 : 0);
        n = Mix(n, p.Builder.Count + r.Builder.Count + m.Builder.Count + g.Builder.Count);
        n = Mix(n, l.Builder.Count + lv.Builder.Count + pt.Builder.Count + cm.Builder.Count);
        n = Mix(n, root.Builder.Count + st.Builder.Count + f.Builder.Count);
        n = Mix(n, lv.CustomModifiers().Builder.Count + pt.CustomModifiers().Builder.Count);
        n = Mix(n, r.CustomModifiers().Builder.Count + st.CustomModifiers().Builder.Count);
        return Bytes(n, b.ToArray());
    }

    public static int WriterRef(int x)
    {
        var b = new BlobBuilder();
        b.WriteInt32(x);
        var w = new BlobWriter(8);
        w.WriteByte(42);
        b.WriteContentTo(ref w);
        int n = w.Offset;
        try { b.WriteContentTo(ref w); }
        catch (BadImageFormatException) { n ^= 37; }
        return Bytes(Mix(n, w.Offset), w.ToArray());
    }

    public static int Parameters(int x)
    {
        var b = new BlobBuilder();
        var root = new BlobEncoder(b);
        var method = root.MethodSignature(SignatureCallingConvention.VarArgs, 1, true);
        method.Parameters(2, out var result, out var parameters);
        result.Type().String();
        parameters.AddParameter().Type().Byte();
        var tail = parameters.StartVarArgs();
        tail.AddParameter().Type(true).Object();
        int n = (parameters.HasVarArgs ? 1 : 0) | (tail.HasVarArgs ? 2 : 0);
        try { method.Parameters(x, out result, out parameters); }
        catch (ArgumentOutOfRangeException) { n ^= 29; }
        return Bytes(n, b.ToArray());
    }

    public static int ConstantBoxes(int x)
    {
        var b = new BlobBuilder();
        b.WriteConstant(null);
        b.WriteConstant(x);
        b.WriteConstant((byte)x);
        b.WriteConstant(x == 0);
        b.WriteConstant("one");
        var w = new BlobWriter(48);
        w.WriteConstant(2.5);
        w.WriteConstant((long)x << 32);
        w.WriteConstant('Z');
        w.WriteConstant("two");
        int n = x;
        try { w.WriteConstant(new object()); }
        catch (ArgumentException) { n ^= 31; }
        return Bytes(Bytes(n, w.ToArray()), b.ToArray());
    }

    public static int PartialWrites(int x)
    {
        var w = new BlobWriter(x < 0 ? 5 : 2);
        int n = x;
        try { w.WriteUserString("AB"); }
        catch (BadImageFormatException) { n ^= 13; }
        n = Bytes(Mix(n, w.Offset), w.ToArray());
        w.Clear();
        try { w.WriteSerializedString("ABCD"); }
        catch (BadImageFormatException) { n ^= 17; }
        return Bytes(Mix(n, w.Offset), w.ToArray());
    }

    public static int DataBounds(int x)
    {
        var b = new BlobBuilder();
        var data = new byte[3];
        int n = x;
        try { b.WriteBytes(data, x, 2); }
        catch (ArgumentOutOfRangeException) { n ^= 7; }
        try { b.WriteBytes((byte[])null!); }
        catch (ArgumentNullException) { n ^= 13; }
        try { b.ReserveBytes(-1); }
        catch (ArgumentOutOfRangeException) { n ^= 17; }
        try { b.ToArray(0, 9); }
        catch (ArgumentOutOfRangeException) { n ^= 23; }
        try { new BlobEncoder(null!); }
        catch (ArgumentNullException) { n ^= 31; }
        return Bytes(n, b.ToArray());
    }
}
