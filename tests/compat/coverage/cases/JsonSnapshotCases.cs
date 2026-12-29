using System.Text.Json;

public static class JsonSnapshotCases
{
    public static int Constructor(int x)
    {
        JsonReaderOptions options = default;
        options.MaxDepth = 3 + (x & 15);
        options.AllowMultipleValues = x > 0;
        var prior = new JsonReaderState(options);
        options.MaxDepth += 7;
        var fresh = new JsonReaderState(options).Options;
        return prior.Options.MaxDepth + (fresh.MaxDepth << 10) + (fresh.AllowMultipleValues ? 512 : 0);
    }

    public static int Nested(int x)
    {
        var reader = new Utf8JsonReader("{\"a\":[1,"u8, false, default);
        for (int i = 0; i < 4; ++i) reader.Read();
        var checkpoint = reader.CurrentState;
        var a = new Utf8JsonReader(",2]}"u8, true, checkpoint);
        var b = new Utf8JsonReader(x > 0 ? ",3,4]}"u8 : ",true]}"u8, true, checkpoint);
        int n = 0;
        while (a.Read()) ++n;
        while (b.Read()) n += 10;
        return n + a.CurrentState.Options.MaxDepth + (b.CurrentState.Options.MaxDepth << 8);
    }

    public static int Escaped(int x)
    {
        JsonReaderOptions options = default;
        options.AllowTrailingCommas = x < 0;
        var reader = new Utf8JsonReader(x > 0 ? "[\"a\\tb\"]"u8 : "[\"abc\"]"u8, options);
        reader.Read();
        reader.Read();
        var frozen = reader.CurrentState;
        var copy = frozen.Options;
        copy.AllowTrailingCommas = !copy.AllowTrailingCommas;
        int n = reader.ValueIsEscaped ? 1 : 0;
        return n + (frozen.Options.AllowTrailingCommas ? 2 : 0) +
            (copy.AllowTrailingCommas ? 4 : 0) + (frozen.Options.MaxDepth << 4);
    }
}
