using System;
using System.Text.Json;

public static class JsonMutableCases
{
    public static int String(int x)
    {
        byte[] bytes = new byte[5];
        bytes[0] = 34;
        bytes[1] = 97;
        bytes[2] = 98;
        bytes[3] = 99;
        bytes[4] = 34;
        var reader = new Utf8JsonReader(bytes);
        if (!reader.Read()) return -1;
        bytes[2] = x < 0 ? (byte)120 : (byte)121;
        return reader.GetString()[1];
    }

    public static int Copy(int x)
    {
        byte[] bytes = new byte[5];
        bytes[0] = 34;
        bytes[1] = 97;
        bytes[2] = 98;
        bytes[3] = 99;
        bytes[4] = 34;
        var reader = new Utf8JsonReader(bytes);
        if (!reader.Read()) return -1;
        bytes[2] = x < 0 ? (byte)120 : (byte)121;
        char[] chars = new char[3];
        return reader.CopyString(chars) * 1000 + chars[1];
    }

    public static int Comment(int x)
    {
        byte[] bytes = new byte[6];
        bytes[0] = 47;
        bytes[1] = 42;
        bytes[2] = 97;
        bytes[3] = 42;
        bytes[4] = 47;
        bytes[5] = 48;
        var options = new JsonReaderOptions { CommentHandling = JsonCommentHandling.Allow };
        var reader = new Utf8JsonReader(bytes, options);
        if (!reader.Read()) return -1;
        bytes[2] = x < 0 ? (byte)120 : (byte)121;
        return reader.GetComment()[0];
    }

    public static int InvalidUtf8(int x)
    {
        byte[] bytes = new byte[3];
        bytes[0] = 34;
        bytes[1] = 97;
        bytes[2] = 34;
        var reader = new Utf8JsonReader(bytes);
        if (!reader.Read()) return -1;
        bytes[1] = x < 0 ? (byte)255 : (byte)128;
        try { return reader.GetString()[0]; }
        catch (InvalidOperationException) { return -100 - (int)reader.BytesConsumed; }
    }

    public static int CopyInvalidUtf8(int x)
    {
        byte[] bytes = new byte[6];
        bytes[0] = 34;
        bytes[1] = 97;
        bytes[2] = 98;
        bytes[3] = 99;
        bytes[4] = 100;
        bytes[5] = 34;
        var reader = new Utf8JsonReader(bytes);
        if (!reader.Read()) return -1;
        char[] chars = new char[4];
        chars[0] = '?';
        chars[1] = '1';
        chars[2] = '2';
        chars[3] = '!';
        if (x == 0)
        {
            bytes[2] = 0xFF;
            try { return reader.CopyString(chars); }
            catch (InvalidOperationException) { return chars[0] * 1000 + chars[1] * 10 + chars[2]; }
        }
        if (x > 0)
        {
            bytes[4] = 0xFF;
            try { return reader.CopyString(chars.AsSpan(1, 2)); }
            catch (ArgumentException e)
            {
                return (e.ParamName == "chars" ? 100000 : 0) + chars[0] + chars[1] * 100 + chars[2] + chars[3];
            }
        }
        bytes[1] = 0xFF;
        try { return reader.CopyString(chars.AsSpan(1, 2)); }
        catch (InvalidOperationException)
        {
            return -chars[0] - chars[1] * 100 - chars[2] - chars[3];
        }
    }

    public static int Escaped(int x)
    {
        byte[] bytes = new byte[4];
        bytes[0] = 34;
        bytes[1] = 92;
        bytes[2] = 116;
        bytes[3] = 34;
        var reader = new Utf8JsonReader(bytes);
        if (!reader.Read()) return -1;
        bytes[2] = x < 0 ? (byte)110 : (byte)114;
        return reader.GetString()[0];
    }

    public static int EscapedCopy(int x)
    {
        byte[] bytes = new byte[4];
        bytes[0] = 34;
        bytes[1] = 92;
        bytes[2] = 116;
        bytes[3] = 34;
        var reader = new Utf8JsonReader(bytes);
        if (!reader.Read()) return -1;
        bytes[2] = x < 0 ? (byte)110 : (byte)114;
        char[] chars = new char[2];
        return reader.CopyString(chars) * 1000 + chars[0];
    }
}
