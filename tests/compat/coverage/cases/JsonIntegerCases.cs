using System;
using System.Text.Json;

public static class JsonIntegerCases
{
    public static int IntegerValue(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "0"u8 : x == 1 ? " 162 "u8 :
            x == -1 ? "-3789"u8 : x < 0 ? "-2147483648"u8 : "2147483647"u8);
        reader.Read();
        return reader.GetInt32();
    }

    public static int TryInteger(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "-0"u8 : x == 1 ? "16"u8 :
            x == -1 ? "-1729"u8 : x < 0 ? "-2147483648"u8 : "2147483647"u8);
        reader.Read();
        int value = 981;
        return reader.TryGetInt32(out value) ? value : 7;
    }

    public static int TryPartial(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "12.5"u8 : x == 1 ? "34e1"u8 :
            x == -1 ? "-90.0"u8 : x < 0 ? "-2147483649"u8 : "2147483648"u8);
        reader.Read();
        int value = 257;
        bool ok = reader.TryGetInt32(out value);
        return (ok ? 65536 : 0) + value * 100 + (int)reader.BytesConsumed;
    }

    public static int IntegerFormat(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "12.5"u8 : x == 1 ? "34e1"u8 :
            x == -1 ? "-90.0"u8 : x < 0 ? "-2147483649"u8 : "2147483648"u8);
        reader.Read();
        try
        {
            return reader.GetInt32();
        }
        catch (FormatException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 1 : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; i++) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int WrongInteger(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "null"u8 : x == 1 ? "false"u8 :
            x == -1 ? "\"10\""u8 : x < 0 ? "[1]"u8 : "{}"u8);
        reader.Read();
        int value = 813;
        try
        {
            if (x < 0) return reader.GetInt32();
            return reader.TryGetInt32(out value) ? value : -1;
        }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? value : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; i++) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }
}
