using System;
using System.Numerics;
using System.Runtime.Intrinsics;

public static class VectorMore32Cases
{
    public static int SingleArrayCells(int x)
    {
        var values = new float[6];
        values[0] = BitConverter.Int32BitsToSingle(x);
        values[5] = -0.0f;
        values[1] = x & 63;
        int hash = 0;
        for (int i = 0; i < values.Length; ++i)
            hash = unchecked(hash * 31 + BitConverter.SingleToInt32Bits(values[i]));
        try { values[(x & 1) == 0 ? -1 : 6] = 1; }
        catch (IndexOutOfRangeException) { hash += 23; }
        return hash;
    }

    public static int SingleSpanCells(int x)
    {
        var cells = new float[12];
        Span<float> output = cells;
        ReadOnlySpan<float> input = output.Slice(2);
        var section = new Span<float>(cells, 3, 4);
        input = input.Slice(1, 5);
        section[2] = x & 7;
        var tail = new ReadOnlySpan<float>(cells, 5, 2);
        int hash = (int)input[2] + (int)tail[0] + input.Length * section.Length;
        if (!section.IsEmpty && input.Slice(5).IsEmpty) hash += 23;
        try { hash += (int)input[-1]; }
        catch (IndexOutOfRangeException) { hash += 17; }
        try { section[4] = -1; }
        catch (IndexOutOfRangeException) { hash += 27; }
        return hash;
    }

    public static int SingleAsSpan(int x)
    {
        var data = new float[8];
        data.AsSpan(1)[1] = x & 31;
        return (int)data.AsSpan(2, 1)[0] + data.AsSpan().Length;
    }

    public static int Transfer2(int x)
    {
        var data = new float[16];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 15);
        data[2] = -0.0f;
        var source = Vector2.LoadUnsafe(ref data[1]);
        var other = Vector2.LoadUnsafe(ref data[1], 2);
        Vector.StoreUnsafe(source, ref data[5]);
        Vector.StoreUnsafe(other, ref data[7], 2);
        int hash = 0;
        for (int i = 0; i < data.Length; ++i)
            hash = unchecked(hash * 31 + BitConverter.SingleToInt32Bits(data[i]));
        return hash;
    }

    public static int Copy2(int x)
    {
        var data = new float[16];
        data[1] = (x & 63) - 8;
        data[2] = 2;
        data[3] = 5;
        data[4] = -4;
        ReadOnlySpan<float> input = data;
        var a = new Vector2(input.Slice(1));
        var b = Vector2.Create(input.Slice(2));
        a.CopyTo(data);
        b.CopyTo(data, 4);
        Span<float> output = data;
        (a - b).CopyTo(output.Slice(8, 2));
        int hash = (a + b).TryCopyTo(output.Slice(12)) ? 17 : 0;
        for (int i = 0; i < data.Length; ++i) hash = unchecked(hash * 31 + (int)data[i]);
        return hash;
    }

    public static int ShortCopy2(int x)
    {
        var data = new float[2];
        Span<float> output = data;
        ReadOnlySpan<float> input = data;
        var a = new Vector2(7);
        data[1] = x & 7;
        int hash = a.TryCopyTo(output.Slice(1)) ? -1 : 0;
        try { a.CopyTo(data, 1); }
        catch (ArgumentException e) { if (e.ParamName == "destination") hash += 1; }
        try { a.CopyTo(data, (x & 1) == 0 ? -1 : data.Length); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "startIndex") hash += 2; }
        try { a.CopyTo(output.Slice(1)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") hash += 4; }
        try { hash += (int)Vector2.Create(input.Slice(1)).X; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "values") hash += 8; }
        try { hash += (int)new Vector2(input.Slice(1)).X; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "values") hash += 16; }
        try { a.CopyTo((float[])null!); }
        catch (NullReferenceException) { hash += 32; }
        return hash * 31 + (int)data[1];
    }

    public static int Transfer3(int x)
    {
        var data = new float[16];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 15);
        data[2] = -0.0f;
        var source = Vector3.LoadUnsafe(ref data[1]);
        var other = Vector3.LoadUnsafe(ref data[1], 2);
        Vector.StoreUnsafe(source, ref data[5]);
        Vector.StoreUnsafe(other, ref data[7], 2);
        int hash = 0;
        for (int i = 0; i < data.Length; ++i)
            hash = unchecked(hash * 31 + BitConverter.SingleToInt32Bits(data[i]));
        return hash;
    }

    public static int Copy3(int x)
    {
        var data = new float[16];
        data[1] = (x & 63) - 8;
        data[2] = 2;
        data[3] = 5;
        data[4] = -4;
        ReadOnlySpan<float> input = data;
        var a = new Vector3(input.Slice(1));
        var b = Vector3.Create(input.Slice(2));
        a.CopyTo(data);
        b.CopyTo(data, 4);
        Span<float> output = data;
        (a - b).CopyTo(output.Slice(8, 3));
        int hash = (a + b).TryCopyTo(output.Slice(12)) ? 17 : 0;
        for (int i = 0; i < data.Length; ++i) hash = unchecked(hash * 31 + (int)data[i]);
        return hash;
    }

    public static int ShortCopy3(int x)
    {
        var data = new float[3];
        Span<float> output = data;
        ReadOnlySpan<float> input = data;
        var a = new Vector3(7);
        data[1] = x & 7;
        int hash = a.TryCopyTo(output.Slice(1)) ? -1 : 0;
        try { a.CopyTo(data, 1); }
        catch (ArgumentException e) { if (e.ParamName == "destination") hash += 1; }
        try { a.CopyTo(data, (x & 1) == 0 ? -1 : data.Length); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "startIndex") hash += 2; }
        try { a.CopyTo(output.Slice(1)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") hash += 4; }
        try { hash += (int)Vector3.Create(input.Slice(1)).X; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "values") hash += 8; }
        try { hash += (int)new Vector3(input.Slice(1)).X; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "values") hash += 16; }
        try { a.CopyTo((float[])null!); }
        catch (NullReferenceException) { hash += 32; }
        return hash * 31 + (int)data[1];
    }

    public static int Transfer4(int x)
    {
        var data = new float[16];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 15);
        data[2] = -0.0f;
        var source = Vector4.LoadUnsafe(ref data[1]);
        var other = Vector4.LoadUnsafe(ref data[1], 2);
        Vector.StoreUnsafe(source, ref data[5]);
        Vector.StoreUnsafe(other, ref data[7], 2);
        int hash = 0;
        for (int i = 0; i < data.Length; ++i)
            hash = unchecked(hash * 31 + BitConverter.SingleToInt32Bits(data[i]));
        return hash;
    }

    public static int Copy4(int x)
    {
        var data = new float[16];
        data[1] = (x & 63) - 8;
        data[2] = 2;
        data[3] = 5;
        data[4] = -4;
        ReadOnlySpan<float> input = data;
        var a = new Vector4(input.Slice(1));
        var b = Vector4.Create(input.Slice(2));
        a.CopyTo(data);
        b.CopyTo(data, 4);
        Span<float> output = data;
        (a - b).CopyTo(output.Slice(8, 4));
        int hash = (a + b).TryCopyTo(output.Slice(12)) ? 17 : 0;
        for (int i = 0; i < data.Length; ++i) hash = unchecked(hash * 31 + (int)data[i]);
        return hash;
    }

    public static int ShortCopy4(int x)
    {
        var data = new float[4];
        Span<float> output = data;
        ReadOnlySpan<float> input = data;
        var a = new Vector4(7);
        data[1] = x & 7;
        int hash = a.TryCopyTo(output.Slice(1)) ? -1 : 0;
        try { a.CopyTo(data, 1); }
        catch (ArgumentException e) { if (e.ParamName == "destination") hash += 1; }
        try { a.CopyTo(data, (x & 1) == 0 ? -1 : data.Length); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "startIndex") hash += 2; }
        try { a.CopyTo(output.Slice(1)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") hash += 4; }
        try { hash += (int)Vector4.Create(input.Slice(1)).X; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "values") hash += 8; }
        try { hash += (int)new Vector4(input.Slice(1)).X; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "values") hash += 16; }
        try { a.CopyTo((float[])null!); }
        catch (NullReferenceException) { hash += 32; }
        return hash * 31 + (int)data[1];
    }

    public static int SingleVector64(int x)
    {
        var data = new float[48];
        var result = new float[48];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 7);
        data[2] = -0.0f;
        data[3] = BitConverter.Int32BitsToSingle(x);
        ReadOnlySpan<float> source = data;
        Span<float> target = result;
        var a = Vector64.LoadUnsafe(in source[1], 1);
        var b = Vector64.LoadUnsafe(ref data[1]);
        Vector64.StoreUnsafe(a, ref target[1]);
        Vector64.StoreUnsafe(b, ref result[20], 1);
        int hash = BitConverter.SingleToInt32Bits(target[1]) ^ BitConverter.SingleToInt32Bits(target[2]);
        hash += BitConverter.SingleToInt32Bits(target[22]);
        hash += (int)target[21];
        var c = Vector64.Create<float>(source.Slice(4));
        var d = Vector64.Create(data, 5);
        var e = Vector64.Create(data);
        c.CopyTo(result);
        d.CopyTo(result, 20);
        hash += (int)result[0] * 13 + (int)result[20] * 37;
        e.CopyTo(target.Slice(2));
        if (a.TryCopyTo(target.Slice(47))) hash += 99;
        if (e.TryCopyTo(target.Slice(22))) hash += (int)target[22] * 5;
        return hash + (int)result[2] * 31;
    }

    public static int SingleVector128(int x)
    {
        var data = new float[48];
        var result = new float[48];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 7);
        data[2] = -0.0f;
        data[3] = BitConverter.Int32BitsToSingle(x);
        ReadOnlySpan<float> source = data;
        Span<float> target = result;
        var a = Vector128.LoadUnsafe(in source[1], 1);
        var b = Vector128.LoadUnsafe(ref data[1]);
        Vector128.StoreUnsafe(a, ref target[1]);
        Vector128.StoreUnsafe(b, ref result[20], 1);
        int hash = BitConverter.SingleToInt32Bits(target[1]) ^ BitConverter.SingleToInt32Bits(target[2]);
        hash += BitConverter.SingleToInt32Bits(target[22]);
        hash += (int)target[21];
        var c = Vector128.Create<float>(source.Slice(4));
        var d = Vector128.Create(data, 5);
        var e = Vector128.Create(data);
        c.CopyTo(result);
        d.CopyTo(result, 20);
        hash += (int)result[0] * 13 + (int)result[20] * 37;
        e.CopyTo(target.Slice(2));
        if (a.TryCopyTo(target.Slice(47))) hash += 99;
        if (e.TryCopyTo(target.Slice(22))) hash += (int)target[22] * 5;
        return hash + (int)result[2] * 31;
    }

    public static int SingleVector256(int x)
    {
        var data = new float[48];
        var result = new float[48];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 7);
        data[2] = -0.0f;
        data[3] = BitConverter.Int32BitsToSingle(x);
        ReadOnlySpan<float> source = data;
        Span<float> target = result;
        var a = Vector256.LoadUnsafe(in source[1], 1);
        var b = Vector256.LoadUnsafe(ref data[1]);
        Vector256.StoreUnsafe(a, ref target[1]);
        Vector256.StoreUnsafe(b, ref result[20], 1);
        int hash = BitConverter.SingleToInt32Bits(target[1]) ^ BitConverter.SingleToInt32Bits(target[2]);
        hash += BitConverter.SingleToInt32Bits(target[22]);
        hash += (int)target[21];
        var c = Vector256.Create<float>(source.Slice(4));
        var d = Vector256.Create(data, 5);
        var e = Vector256.Create(data);
        c.CopyTo(result);
        d.CopyTo(result, 20);
        hash += (int)result[0] * 13 + (int)result[20] * 37;
        e.CopyTo(target.Slice(2));
        if (a.TryCopyTo(target.Slice(47))) hash += 99;
        if (e.TryCopyTo(target.Slice(22))) hash += (int)target[22] * 5;
        return hash + (int)result[2] * 31;
    }

    public static int SingleVector512(int x)
    {
        var data = new float[48];
        var result = new float[48];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 7);
        data[2] = -0.0f;
        data[3] = BitConverter.Int32BitsToSingle(x);
        ReadOnlySpan<float> source = data;
        Span<float> target = result;
        var a = Vector512.LoadUnsafe(in source[1], 1);
        var b = Vector512.LoadUnsafe(ref data[1]);
        Vector512.StoreUnsafe(a, ref target[1]);
        Vector512.StoreUnsafe(b, ref result[20], 1);
        int hash = BitConverter.SingleToInt32Bits(target[1]) ^ BitConverter.SingleToInt32Bits(target[2]);
        hash += BitConverter.SingleToInt32Bits(target[22]);
        hash += (int)target[21];
        var c = Vector512.Create<float>(source.Slice(4));
        var d = Vector512.Create(data, 5);
        var e = Vector512.Create(data);
        c.CopyTo(result);
        d.CopyTo(result, 20);
        hash += (int)result[0] * 13 + (int)result[20] * 37;
        e.CopyTo(target.Slice(2));
        if (a.TryCopyTo(target.Slice(47))) hash += 99;
        if (e.TryCopyTo(target.Slice(22))) hash += (int)target[22] * 5;
        return hash + (int)result[2] * 31;
    }

    public static int SingleVectorPortable(int x)
    {
        var data = new float[48];
        var result = new float[48];
        for (int i = 0; i < data.Length; ++i) data[i] = i + (x & 7);
        data[2] = -0.0f;
        data[3] = BitConverter.Int32BitsToSingle(x);
        ReadOnlySpan<float> source = data;
        Span<float> target = result;
        var a = Vector.LoadUnsafe(in source[1], 1);
        var b = Vector.LoadUnsafe(ref data[1]);
        Vector.StoreUnsafe(a, ref target[1]);
        Vector.StoreUnsafe(b, ref result[20], 1);
        int hash = BitConverter.SingleToInt32Bits(target[1]) ^ BitConverter.SingleToInt32Bits(target[2]);
        hash += BitConverter.SingleToInt32Bits(target[22]);
        hash += (int)target[21];
        var c = new Vector<float>(source.Slice(4));
        var d = new Vector<float>(data, 5);
        var e = new Vector<float>(data);
        c.CopyTo(result);
        d.CopyTo(result, 20);
        hash += (int)result[0] * 13 + (int)result[20] * 37;
        e.CopyTo(target.Slice(2));
        if (a.TryCopyTo(target.Slice(47))) hash += 99;
        if (e.TryCopyTo(target.Slice(22))) hash += (int)target[22] * 5;
        return hash + (int)result[2] * 31;
    }

    public static int SingleFormatting(int x)
    {
        var provider = System.Globalization.CultureInfo.InvariantCulture;
        var a = new Vector2(1.25f, -2.5f);
        var b = new Vector3(3.5f, 4, -0.0f);
        var c = new Vector4(-1, 2, 0, x & 7);
        int mask = a.ToString("F2") == "<1.25, -2.50>" ? 1 : 0;
        if (a.ToString("F1", provider) == "<1.2, -2.5>") mask |= 2;
        if (b.ToString("G") == "<3.5, 4, -0>") mask |= 4;
        if (b.ToString("F3", provider) == "<3.500, 4.000, -0.000>") mask |= 8;
        if (c.ToString("F1") == c.ToString("F1", provider)) mask |= 16;
        return mask;
    }

    public static int SinglePair2(int x)
    {
        float a = ((x & 7) - 4) * 0.125f;
        var pair = Vector2.SinCos(new Vector2(-0.0f, a));
        var sine = pair.Sin;
        var cosine = pair.Cos;
        int signs = BitConverter.SingleToInt32Bits(sine.X) + (int)cosine.X;
        int hash = ((int)(sine.Y * 1000) * 31) + (int)(cosine.Y * 1000);
        return signs ^ hash;
    }

    public static int SinglePair3(int x)
    {
        float a = ((x & 7) - 4) * 0.125f;
        var pair = Vector3.SinCos(new Vector3(-0.0f, a, float.PositiveInfinity));
        var sine = pair.Sin;
        var cosine = pair.Cos;
        int signs = BitConverter.SingleToInt32Bits(sine.X) + (int)cosine.X;
        int hash = ((int)(sine.Y * 1000) * 31) + (int)(cosine.Y * 1000);
        if (float.IsNaN(sine.Z) && float.IsNaN(cosine.Z)) hash += 12;
        return signs ^ hash;
    }

    public static int SinglePair4(int x)
    {
        float a = ((x & 7) - 4) * 0.125f;
        var pair = Vector4.SinCos(new Vector4(-0.0f, a, float.PositiveInfinity, float.NaN));
        var sine = pair.Sin;
        var cosine = pair.Cos;
        int signs = BitConverter.SingleToInt32Bits(sine.X) + (int)cosine.X;
        int hash = ((int)(sine.Y * 1000) * 31) + (int)(cosine.Y * 1000);
        if (float.IsNaN(sine.Z) && float.IsNaN(cosine.Z)) hash += 12;
        if (float.IsNaN(sine.W) && float.IsNaN(cosine.W)) hash += 24;
        return signs ^ hash;
    }

    public static int SingleInitializer(int x)
    {
        float[] source = { -0.0f, 1.25f, -2.5f, float.PositiveInfinity, 4, 5 };
        var bytes = new byte[Buffer.ByteLength(source)];
        Buffer.BlockCopy(source, 0, bytes, 0, bytes.Length);
        var target = new float[source.Length];
        Buffer.BlockCopy(bytes, 0, target, 0, bytes.Length);
        var v = Vector4.LoadUnsafe(ref target[0], 1);
        return BitConverter.SingleToInt32Bits(target[x & 3]) ^ (int)(v.Y * 100) ^ Buffer.GetByte(target, 3);
    }

    public static int SingleEmpty(int x)
    {
        Span<float> span = Span<float>.Empty;
        ReadOnlySpan<float> view = ReadOnlySpan<float>.Empty;
        int mask = span.IsEmpty && view.IsEmpty ? 1 : 0;
        if (span.ToArray() == Array.Empty<float>()) mask += 2;
        if (view.ToArray() == Array.Empty<float>()) mask += 4;
        if (view.TryCopyTo(span)) mask += 8;
        span.Fill(x);
        span.Clear();
        return mask;
    }

    public static int SingleOverlap(int x)
    {
        var data = new float[10];
        Span<float> span = data;
        span.Fill(-0.0f);
        for (int i = 0; i < 6; ++i) span[i] = (x & 15) + i;
        var first = span.Slice(0, 6);
        ReadOnlySpan<float> second = span.Slice(2, 6);
        first.CopyTo(span.Slice(2));
        var snapshot = second.ToArray();
        if (!second.TryCopyTo(first)) return -1;
        second.CopyTo(first);
        var copy = first.ToArray();
        if (first.TryCopyTo(span.Slice(5))) return -2;
        first.Clear();
        int hash = BitConverter.SingleToInt32Bits(span[8]);
        for (int i = 0; i < 6; ++i)
            hash = unchecked(hash * 31 + (int)snapshot[i] - (int)copy[i] * 7 + (int)first[i]);
        return hash;
    }

    public static int Resize(int x)
    {
        var v2 = new Vector2(x, -0.0f);
        var v3 = new Vector3(1, x, 3);
        var v4 = new Vector4(x, 2, 3, 4);
        int hash = (int)Vector.AsVector2(v3).X;
        hash = hash * 31 + (int)Vector.AsVector2(v4).Y;
        hash = hash * 31 + BitConverter.SingleToInt32Bits(Vector.AsVector3(v2).Y);
        hash = hash * 31 + (int)Vector.AsVector3(v2).Z;
        hash = hash * 31 + (int)Vector.AsVector3(v4).Z;
        hash = hash * 31 + (int)Vector.AsVector3Unsafe(v2).X;
        hash = hash * 31 + (int)Vector.AsVector4(v2).W;
        hash = hash * 31 + (int)Vector.AsVector4(v3).Z;
        hash = hash * 31 + (int)Vector.AsVector4Unsafe(v2).X;
        return hash * 31 + (int)Vector.AsVector4Unsafe(v3).Y;
    }

    public static int Shapes(int x)
    {
        var original = new Vector4(x, 2, -0.0f, 4);
        Plane p = Vector.AsPlane(original);
        Quaternion q = Vector.AsQuaternion(original);
        var pv = Vector.AsVector4(p);
        var qv = Vector.AsVector4(q);
        p.D = x;
        q.X = 3;
        int hash = (int)pv.X + (int)qv.W * 31;
        hash = hash * 31 + BitConverter.SingleToInt32Bits(qv.Z);
        return hash * 31 + (int)p.D + (int)q.X + (int)original.W;
    }

    public static int Fixed(int x)
    {
        var a = new Vector2(x, 2);
        var b = new Vector3(4, x, 6);
        var c = new Vector4(7, 8, 9, x);
        var two = Vector128.AsVector128(a);
        var three = Vector128.AsVector128(b);
        var four = Vector128.AsVector128(c);
        int hash = (int)two.GetElement(2) + (int)three.GetElement(3);
        hash = hash * 31 + (int)Vector128.AsVector2(four).Y;
        hash = hash * 31 + (int)Vector128.AsVector3(three).Y;
        hash = hash * 31 + (int)Vector128.AsVector4(four).W;
        hash = hash * 31 + (int)Vector128.AsVector128Unsafe(a).GetElement(0);
        return hash * 31 + (int)Vector128.AsVector128Unsafe(b).GetElement(2);
    }

    public static int FixedShapes(int x)
    {
        var raw = Vector128.Create((float)x, -0.0f, 3f, 4f);
        var plane = Vector128.AsPlane(raw);
        var quaternion = Vector128.AsQuaternion(raw);
        var a = Vector128.AsVector128(plane);
        var b = Vector128.AsVector128(quaternion);
        int hash = BitConverter.SingleToInt32Bits(a.GetElement(1));
        hash = hash * 31 + (int)b.GetElement(0);
        return hash * 31 + (int)plane.D + (int)quaternion.Z;
    }

    public static int MatrixRoundTrip(int x)
    {
        var row = new Vector4(x & 3, 2, 3, 4);
        var m = Matrix4x4.Create(row, Vector4.UnitY, Vector4.UnitZ, Vector4.UnitW);
        var packed = Vector128.AsVector128(m.GetRow(0));
        var changed = Vector128.WithElement(packed, 2, -17f);
        var n = m.WithRow(3, Vector128.AsVector4(changed));
        return (int)m.M13 * 31 + (int)n.M33 + 13 * (int)n.M43 + (int)n.M41;
    }

    public static int Components2(int x)
    {
        var data = new Vector2(-0.0f, x);
        int index = (x & 1) + 0;
        var changed = Vector.WithElement(data, index, 7.5f);
        int hash = (int)Vector.ExtractMostSignificantBits(data);
        hash = hash * 31 + (int)Vector.ExtractMostSignificantBits(changed);
        hash = hash * 31 + (int)(Vector.GetElement(changed, index) * 2);
        hash = hash * 31 + BitConverter.SingleToInt32Bits(Vector.ToScalar(data));
        return hash * 31 + (int)Vector.ToScalar(Vector2.CreateScalarUnsafe(x));
    }

    public static int Bounds2(int x)
    {
        int index = (x & 1) == 0 ? -1 : 2;
        int hash = 0;
        try { hash += (int)Vector.GetElement(new Vector2(1), index); }
        catch (ArgumentOutOfRangeException e) { hash += e.ParamName == "index" ? 1 : 8; }
        try { hash += (int)Vector.WithElement(new Vector2(2), index, 1).X; }
        catch (ArgumentOutOfRangeException e) { hash += e.ParamName == "index" ? 2 : 16; }
        return hash;
    }

    public static int Components3(int x)
    {
        var data = new Vector3(-0.0f, x, -3f);
        int index = (x & 1) + 1;
        var changed = Vector.WithElement(data, index, 7.5f);
        int hash = (int)Vector.ExtractMostSignificantBits(data);
        hash = hash * 31 + (int)Vector.ExtractMostSignificantBits(changed);
        hash = hash * 31 + (int)(Vector.GetElement(changed, index) * 2);
        hash = hash * 31 + BitConverter.SingleToInt32Bits(Vector.ToScalar(data));
        return hash * 31 + (int)Vector.ToScalar(Vector3.CreateScalarUnsafe(x));
    }

    public static int Bounds3(int x)
    {
        int index = (x & 1) == 0 ? -1 : 3;
        int hash = 0;
        try { hash += (int)Vector.GetElement(new Vector3(1), index); }
        catch (ArgumentOutOfRangeException e) { hash += e.ParamName == "index" ? 1 : 8; }
        try { hash += (int)Vector.WithElement(new Vector3(2), index, 1).X; }
        catch (ArgumentOutOfRangeException e) { hash += e.ParamName == "index" ? 2 : 16; }
        return hash;
    }

    public static int Components4(int x)
    {
        var data = new Vector4(-0.0f, x, -3f, float.NegativeInfinity);
        int index = (x & 1) + 2;
        var changed = Vector.WithElement(data, index, 7.5f);
        int hash = (int)Vector.ExtractMostSignificantBits(data);
        hash = hash * 31 + (int)Vector.ExtractMostSignificantBits(changed);
        hash = hash * 31 + (int)(Vector.GetElement(changed, index) * 2);
        hash = hash * 31 + BitConverter.SingleToInt32Bits(Vector.ToScalar(data));
        return hash * 31 + (int)Vector.ToScalar(Vector4.CreateScalarUnsafe(x));
    }

    public static int Bounds4(int x)
    {
        int index = (x & 1) == 0 ? -1 : 4;
        int hash = 0;
        try { hash += (int)Vector.GetElement(new Vector4(1), index); }
        catch (ArgumentOutOfRangeException e) { hash += e.ParamName == "index" ? 1 : 8; }
        try { hash += (int)Vector.WithElement(new Vector4(2), index, 1).X; }
        catch (ArgumentOutOfRangeException e) { hash += e.ParamName == "index" ? 2 : 16; }
        return hash;
    }
}
