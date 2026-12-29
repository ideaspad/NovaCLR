#nullable disable
using System;
using System.Globalization;
using System.Runtime.CompilerServices;

public static class GuidCases
{
    private const string Text = "00112233-4455-6677-8899-aabbccddeeff";

    private static Guid Sample(int x) =>
        new Guid(x, 0x4455, 0x6677, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff);

    public static int Components(int x)
    {
        var a = Sample(x);
        var b = new Guid((uint)x, (ushort)0x4455, (ushort)0x6677, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff);
        var tail = new byte[8];
        for (int i = 0; i < 8; i++) tail[i] = (byte)(0x88 + 17 * i);
        var c = new Guid(x, 0x4455, 0x6677, tail);
        if (a != b || !b.Equals(c) || a.Variant != 8 || a.Version != 6) return 1;
        return a.GetHashCode();
    }

    public static int Endian(int x)
    {
        var value = Sample(x);
        byte[] little = value.ToByteArray();
        byte[] big = value.ToByteArray(true);
        if (new Guid(little) != value) return 1;
        ReadOnlySpan<byte> view = big;
        if (new Guid(view, true) != value) return 2;
        ReadOnlySpan<byte> le = little;
        if (new Guid(le) != value) return 3;
        if (little[0] != big[3] || little[5] != big[4] || little[6] != big[7] || little[9] != big[9]) return 4;
        return x ^ big[0] ^ (big[15] << 8) ^ little[6];
    }

    public static int ByteWrites(int x)
    {
        var value = Sample(x);
        var data = new byte[20];
        Span<byte> target = data;
        data[2] = 85;
        if (value.TryWriteBytes(target.Slice(2, 15), true, out int n) || n != 0 || data[2] != 85) return 1;
        if (!value.TryWriteBytes(target.Slice(2, 16), true, out n) || n != 16) return 2;
        ReadOnlySpan<byte> input = target.Slice(2, 16);
        if (new Guid(input, true) != value || data[1] != 0 || data[18] != 0) return 3;
        if (!value.TryWriteBytes(target.Slice(2, 16)) || new Guid(input) != value) return 4;
        return n ^ x;
    }

    public static int Strings(int x)
    {
        var value = new Guid(Text);
        var culture = CultureInfo.InvariantCulture;
        if (value.ToString() != Text || value.ToString("D", culture) != Text) return 1;
        if (Guid.Parse(Text) != Guid.Parse(Text, culture)) return 2;
        if (!Guid.TryParse(value.ToString("N"), out var a) || a != value) return 3;
        if (!Guid.TryParse(value.ToString("B"), null, out a) || a != value) return 4;
        if (Guid.ParseExact(value.ToString("P"), "P") != value) return 5;
        if (!Guid.TryParseExact(value.ToString("X"), "x", out a) || a != value) return 6;
        return value.GetHashCode() ^ x;
    }

    public static int CharacterViews(int x)
    {
        var value = Sample(x);
        Span<char> target = new char[73];
        if (!value.TryFormat(target.Slice(2, 68), out int n, "X") || n != 68) return 1;
        ReadOnlySpan<char> text = target.Slice(2, n);
        ReadOnlySpan<char> spec = "x";
        if (Guid.Parse(text) != value || Guid.Parse(text, null) != value || Guid.ParseExact(text, spec) != value) return 2;
        if (!Guid.TryParse(text, out var copy) || copy != value) return 3;
        if (!Guid.TryParse(text, null, out copy) || copy != value) return 4;
        if (!Guid.TryParseExact(text, spec, out copy) || copy != value) return 5;
        if (value.TryFormat(target.Slice(0, 31), out n, "N") || n != 0 || target[0] != 0) return 6;
        return copy.GetHashCode() ^ 71;
    }

    public static int Utf8(int x)
    {
        var value = Sample(x);
        byte[] data = new byte[42];
        Span<byte> target = data;
        if (!value.TryFormat(target.Slice(3, 38), out int count, "B") || count != 38) return 1;
        ReadOnlySpan<byte> text = target.Slice(3, count);
        if (Guid.Parse(text) != value || Guid.Parse(text, null) != value) return 2;
        if (!Guid.TryParse(text, out var copy) || copy != value) return 3;
        if (!Guid.TryParse(text, null, out copy) || copy != value) return 4;
        if (data[2] != 0 || data[41] != 0 || data[3] != 123 || data[40] != 125) return 5;
        data[12] = 255;
        if (Guid.TryParse(text, out copy) || copy != Guid.Empty) return 6;
        return count ^ x;
    }

    public static int Constants(int x)
    {
        var full = Guid.AllBitsSet;
        Guid none = default;
        if (none != Guid.Empty || Guid.Empty.Variant != 0 || full.Version != 15) return 1;
        if (full.ToString("n") != "ffffffffffffffffffffffffffffffff") return 2;
        if (Guid.Empty.GetHashCode() != 0 || full.Variant != 15) return 3;
        return x ^ full.GetHashCode();
    }

    public static int Order(int x)
    {
        var a = Sample(x);
        var b = Sample(1);
        int result = a.CompareTo(b);
        if (a < b) result += 8;
        if (a <= b) result += 16;
        if (a > b) result += 32;
        if (a >= b) result += 64;
        if (a == b) result += 128;
        if (a != b) result += 256;
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Box(int x) => Sample(x);

    public static int Boxed(int x)
    {
        var a = Sample(x);
        object first = Box(x);
        object second = Box(x);
        GC.Collect();
        if (!(first is Guid g) || g != a || !a.Equals(first) || a.CompareTo(second) != 0) return 1;
        if (object.ReferenceEquals(first, second) || !object.Equals(first, second)) return 2;
        if (a.Equals((object)x) || a.Equals(null) || a.CompareTo(null) != 1) return 3;
        try { _ = a.CompareTo("wrong"); return 4; } catch (ArgumentException) { }
        return ((Guid)second).GetHashCode() ^ 33;
    }

    public static int InvalidInput(int x)
    {
        int mask = 0;
        try { _ = Guid.Parse((string)null); } catch (ArgumentNullException e) { if (e.ParamName == "input") mask |= 1; }
        try { _ = new Guid((string)null); } catch (ArgumentNullException e) { if (e.ParamName == "g") mask |= 2; }
        try { _ = new Guid((byte[])null); } catch (ArgumentNullException e) { if (e.ParamName == "b") mask |= 4; }
        try { _ = new Guid(new byte[15]); } catch (ArgumentException e) { if (e.ParamName == "b") mask |= 8; }
        try { _ = new Guid(1, 2, 3, new byte[9]); } catch (ArgumentException e) { if (e.ParamName == "d") mask |= 16; }
        try { _ = Guid.ParseExact(Text, "N"); } catch (FormatException) { mask |= 32; }
        try { _ = Guid.Empty.ToString("dd"); } catch (FormatException) { mask |= 64; }
        if (!Guid.TryParseExact(null, "d", out var none) && none == Guid.Empty) mask |= 128;
        return x ^ mask;
    }

    public static int HexOverflow(int x)
    {
        const string big = "{0x100000000,0x0,0x0,{0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0}}";
        const string badByte = "{0x0,0x0,0x0,{0x100,0x0,0x0,0x0,0x0,0x0,0x0,0x0}}";
        int mask = 0;
        try { _ = new Guid(big); } catch (OverflowException) { mask |= 1; }
        try { _ = Guid.Parse(big); } catch (FormatException) { mask |= 2; }
        try { _ = new Guid(badByte); } catch (FormatException) { mask |= 4; }
        if (!Guid.TryParse(big, out var zero) && zero == Guid.Empty) mask |= 8;
        return mask ^ x;
    }

    public static int Generated(int x)
    {
        var a = Guid.NewGuid();
        var b = Guid.CreateVersion7();
        if (a.Version != 4 || b.Version != 7) return 1;
        if (a.Variant < 8 || a.Variant > 11 || b.Variant < 8 || b.Variant > 11) return 2;
        if (a == Guid.NewGuid() || b == Guid.CreateVersion7()) return 3;
        return x ^ a.Version ^ b.Version;
    }
}
