#nullable disable
using System;
using System.Text;
using System.Buffers.Text;

public static class Encoding23Cases
{
    private static byte[] Data(int x)
    {
        int count = x == 0 ? 0 : x == 1 ? 1 : x == -1 ? 2 : x < 0 ? 6 : 11;
        byte[] a = new byte[count];
        for (int i = 0; i < a.Length; ++i) a[i] = (byte)(x + i * 97 + 250);
        return a;
    }

    private static int Hash(byte[] data)
    {
        int h = data.Length;
        for (int i = 0; i < data.Length; ++i) h = h * 31 + data[i];
        return h;
    }

    private static int Hash(char[] data)
    {
        int h = data.Length;
        for (int i = 0; i < data.Length; ++i) h = h * 31 + data[i];
        return h;
    }

    private static int State(int status, int used, int written) => (status * 67 + used) * 67 + written;

    public static int Sizes(int x)
    {
        int n = x & 31;
        return State(Base64.GetMaxDecodedFromUtf8Length(n), Base64.GetMaxEncodedToUtf8Length(n),
            Base64Url.GetEncodedLength(n)) ^ (Base64Url.GetMaxDecodedLength(n) * 97);
    }

    public static int Overflow(int x)
    {
        int result = 0;
        try { result += Base64.GetMaxEncodedToUtf8Length(x); }
        catch (ArgumentOutOfRangeException) { result = 71; }
        try { result ^= Base64Url.GetEncodedLength(x); }
        catch (ArgumentOutOfRangeException) { result ^= 73; }
        try { result += Base64Url.GetMaxDecodedLength(x); }
        catch (ArgumentOutOfRangeException) { result += 79; }
        return result;
    }

    public static int ConvertStandard(int x)
    {
        byte[] data = Data(x);
        byte[] encoded = new byte[Base64.GetMaxEncodedToUtf8Length(data.Length)];
        int status = (int)Base64.EncodeToUtf8(data, encoded, out int used, out int written);
        int h = State(status, used, written) + Hash(encoded);
        byte[] decoded = new byte[data.Length];
        status = (int)Base64.DecodeFromUtf8(encoded, decoded, out used, out written);
        return h * 71 + State(status, used, written) + Hash(decoded);
    }

    public static int StandardInPlace(int x)
    {
        byte[] buffer = new byte[16];
        int size = 1 + (x & 7);
        for (int i = 0; i < size; ++i) buffer[i] = (byte)(x + i * 37);
        int status = (int)Base64.EncodeToUtf8InPlace(buffer, size, out int written);
        int h = Hash(buffer) + State(status, size, written);
        status = (int)Base64.DecodeFromUtf8InPlace(buffer.AsSpan(0, written), out int count);
        return h * 71 + Hash(buffer) + State(status, written, count);
    }

    public static int UrlInPlace(int x)
    {
        byte[] buffer = new byte[16];
        int size = 1 + (x & 7);
        for (int i = 0; i < size; ++i) buffer[i] = (byte)(x + i * 43);
        if (!Base64Url.TryEncodeToUtf8InPlace(buffer, size, out int written)) return -1;
        int h = Hash(buffer);
        int count = Base64Url.DecodeFromUtf8InPlace(buffer.AsSpan(0, written));
        return h * 71 + Hash(buffer) + written * 17 + count;
    }

    public static int UrlArrays(int x)
    {
        byte[] source = Data(x);
        byte[] utf8 = Base64Url.EncodeToUtf8(source);
        char[] chars = Base64Url.EncodeToChars(source);
        string s = Base64Url.EncodeToString(source);
        int h = Hash(utf8) * 31 + Hash(chars);
        h = h * 31 + Hash(Base64Url.DecodeFromUtf8(utf8));
        h = h * 31 + Hash(Base64Url.DecodeFromChars(s));
        return h;
    }

    public static int UrlDestinations(int x)
    {
        byte[] source = Data(x);
        byte[] utf8 = new byte[24];
        char[] chars = new char[24];
        byte[] target = new byte[20];
        int a = Base64Url.EncodeToUtf8(source, utf8.AsSpan(1));
        int b = Base64Url.EncodeToChars(source, chars.AsSpan(2));
        int h = Hash(utf8) + Hash(chars) * 97;
        int c = Base64Url.DecodeFromUtf8(utf8.AsSpan(1, a), target);
        int d = Base64Url.DecodeFromChars(chars.AsSpan(2, b), target.AsSpan(1));
        return h * 71 + Hash(target) + a + b * 7 + c * 11 + d * 13;
    }

    public static int UrlTry(int x)
    {
        byte[] source = Data(x);
        byte[] utf8 = new byte[24];
        char[] chars = new char[24];
        byte[] target = new byte[20];
        if (!Base64Url.TryEncodeToUtf8(source, utf8, out int a)) return -1;
        if (!Base64Url.TryEncodeToChars(source, chars, out int b)) return -2;
        if (!Base64Url.TryDecodeFromUtf8(utf8.AsSpan(0, a), target, out int c)) return -3;
        if (!Base64Url.TryDecodeFromChars(chars.AsSpan(0, b), target.AsSpan(1), out int d)) return -4;
        return Hash(target) * 11 + a + b * 7 + c * 11 + d * 13;
    }

    public static int UrlPartial(int x)
    {
        byte[] data = Data(x);
        byte[] utf8 = new byte[6];
        char[] chars = new char[6];
        byte[] target = new byte[4];
        int status = (int)Base64Url.EncodeToUtf8(data, utf8, out int i, out int w, false);
        int h = State(status, i, w);
        status = (int)Base64Url.DecodeFromUtf8(utf8.AsSpan(0, w), target, out i, out w, false);
        h = h * 73 + State(status, i, w);
        status = (int)Base64Url.EncodeToChars(data, chars, out i, out w, true);
        h = h * 73 + State(status, i, w);
        status = (int)Base64Url.DecodeFromChars(chars.AsSpan(0, w), target, out i, out w, true);
        return h * 73 + State(status, i, w) + Hash(target);
    }

    public static int Validate(int x)
    {
        string value = x == 0 ? "A Q==\r\n" : x == 1 ? "A_" : x == -1 ? "_w" : x < 0 ? "+/8=" : "AB==";
        byte[] bytes = Encoding.ASCII.GetBytes(value);
        int h = Base64.IsValid(value) ? 1 : 0;
        if (Base64.IsValid(bytes)) h |= 2;
        if (Base64Url.IsValid(value)) h |= 4;
        if (Base64Url.IsValid(bytes)) h |= 8;
        if (Base64.IsValid(value, out int a)) h |= 16;
        if (Base64.IsValid(bytes, out int b)) h |= 32;
        if (Base64Url.IsValid(value, out int c)) h |= 64;
        if (Base64Url.IsValid(bytes, out int d)) h |= 128;
        return h * 97 + a + b * 7 + c * 11 + d * 13;
    }

    public static int BadInput(int x)
    {
        string value = x == 0 ? "AA=A" : x == 1 ? "AB" : x == -1 ? "!" : x < 0 ? "AA\u0100A" : "AAAAX";
        int h = 0;
        try { h += Base64Url.DecodeFromChars(value).Length; }
        catch (FormatException) { h = 53; }
        try { h += Base64Url.TryDecodeFromChars(value, new byte[32], out int n) ? n : -99; }
        catch (FormatException) { h += 79; }
        return h ^ x;
    }

    public static int PendingCapacity(int x)
    {
        int n = 1 + (x & 1);
        byte[] input = new byte[n];
        byte[] dest = new byte[x & 3];
        int status = (int)Base64.EncodeToUtf8(input, dest, out int used, out int written, false);
        int h = State(status, used, written);
        status = (int)Base64Url.EncodeToUtf8(input, dest, out used, out written, false);
        h = h * 71 + State(status, used, written);
        byte[] encoded = Encoding.ASCII.GetBytes("AA==");
        status = (int)Base64.DecodeFromUtf8(encoded, dest, out used, out written, false);
        return h * 71 + State(status, used, written);
    }
}
