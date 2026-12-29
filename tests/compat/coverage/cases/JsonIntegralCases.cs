using System;
using System.Text.Json;

public static class JsonIntegralCases
{
    public static int ReadUInt32(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "0"u8 : x == 1 ? " 129 "u8 : x == -1 ? "2147483647"u8 :
            x < 0 ? "2147483648"u8 : "4294967295"u8);
        reader.Read();
        uint value = reader.GetUInt32();
        return unchecked((int)value);
    }

    public static int TryUInt32(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "10.0"u8 : x == 1 ? "4294967295"u8 :
            x == -1 ? "-1"u8 : x < 0 ? "2147483648"u8 : "4294967296"u8);
        reader.Read();
        uint value = 817;
        bool ok = reader.TryGetUInt32(out value);
        return unchecked((ok ? 999 : 171) + (int)value);
    }

    public static int FormatUInt32(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "3e1"u8 : x == 1 ? "17.5"u8 :
            x == -1 ? "-1"u8 : x < 0 ? "0.0"u8 : "4294967296"u8);
        reader.Read();
        try
        {
            return unchecked((int)reader.GetUInt32());
        }
        catch (FormatException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 73 : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int TokenUInt32(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "true"u8 : x == 1 ? "null"u8 :
            x == -1 ? "\"7\""u8 : x < 0 ? "[]"u8 : "{}"u8);
        reader.Read();
        uint value = 719;
        try
        {
            if (x < 0) return unchecked((int)reader.GetUInt32());
            return reader.TryGetUInt32(out value) ? -2 : -3;
        }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? (int)value : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int ReadInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "0"u8 : x == 1 ? " 129 "u8 : x == -1 ? "2147483647"u8 :
            x < 0 ? "-9223372036854775808"u8 : "9223372036854775807"u8);
        reader.Read();
        long value = reader.GetInt64();
        return unchecked((int)value * 137 + (int)(value >> 32));
    }

    public static int TryInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "10.0"u8 : x == 1 ? "9223372036854775807"u8 :
            x == -1 ? "-9223372036854775809"u8 : x < 0 ? "-9223372036854775808"u8 : "9223372036854775808"u8);
        reader.Read();
        long value = 817;
        bool ok = reader.TryGetInt64(out value);
        return unchecked((ok ? 999 : 171) + (int)value * 137 + (int)(value >> 32));
    }

    public static int FormatInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "3e1"u8 : x == 1 ? "17.5"u8 :
            x == -1 ? "-9223372036854775809"u8 : x < 0 ? "0.0"u8 : "9223372036854775808"u8);
        reader.Read();
        try
        {
            return unchecked((int)reader.GetInt64());
        }
        catch (FormatException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 73 : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int TokenInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "true"u8 : x == 1 ? "null"u8 :
            x == -1 ? "\"7\""u8 : x < 0 ? "[]"u8 : "{}"u8);
        reader.Read();
        long value = 719;
        try
        {
            if (x < 0) return unchecked((int)reader.GetInt64());
            return reader.TryGetInt64(out value) ? -2 : -3;
        }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? (int)value : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int ReadUInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "0"u8 : x == 1 ? " 129 "u8 : x == -1 ? "2147483647"u8 :
            x < 0 ? "9223372036854775808"u8 : "18446744073709551615"u8);
        reader.Read();
        ulong value = reader.GetUInt64();
        return unchecked((int)value * 137 + (int)(value >> 32));
    }

    public static int TryUInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "10.0"u8 : x == 1 ? "18446744073709551615"u8 :
            x == -1 ? "-1"u8 : x < 0 ? "9223372036854775808"u8 : "18446744073709551616"u8);
        reader.Read();
        ulong value = 817;
        bool ok = reader.TryGetUInt64(out value);
        return unchecked((ok ? 999 : 171) + (int)value * 137 + (int)(value >> 32));
    }

    public static int FormatUInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "3e1"u8 : x == 1 ? "17.5"u8 :
            x == -1 ? "-1"u8 : x < 0 ? "0.0"u8 : "18446744073709551616"u8);
        reader.Read();
        try
        {
            return unchecked((int)reader.GetUInt64());
        }
        catch (FormatException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 73 : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int TokenUInt64(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "true"u8 : x == 1 ? "null"u8 :
            x == -1 ? "\"7\""u8 : x < 0 ? "[]"u8 : "{}"u8);
        reader.Read();
        ulong value = 719;
        try
        {
            if (x < 0) return unchecked((int)reader.GetUInt64());
            return reader.TryGetUInt64(out value) ? -2 : -3;
        }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? (int)value : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }
}
