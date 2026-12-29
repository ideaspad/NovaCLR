using System;
using System.Text.Json;

public static class JsonReaderCtorCases
{
    public static int CheckedDepth(int x)
    {
        JsonReaderOptions options = default;
        options.MaxDepth = 13;
        try
        {
            options.MaxDepth = x;
            var reader = new Utf8JsonReader("true"u8, options);
            return reader.CurrentState.Options.MaxDepth ^ (options.MaxDepth << 8);
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName == "value" ? -options.MaxDepth : 0;
        }
    }

    public static int ResumeCopy(int x)
    {
        JsonReaderOptions options = default;
        options.MaxDepth = (x & 15) + 3;
        options.AllowTrailingCommas = true;
        var state = new JsonReaderState(options);
        var prefix = new Utf8JsonReader("[{\"a\":"u8, false, state);
        while (prefix.Read()) { }
        var saved = prefix.CurrentState;
        var a = new Utf8JsonReader("1},]"u8, true, saved);
        var b = new Utf8JsonReader("2},]"u8, true, saved);
        a.Read();
        b.Read();
        int result = a.GetInt32() * 10 + b.GetInt32();
        while (a.Read()) ++result;
        return result + ((int)b.TokenType << 5) + (saved.Options.MaxDepth << 10)
            + (b.CurrentState.Options.AllowTrailingCommas ? 512 : 0);
    }
}
