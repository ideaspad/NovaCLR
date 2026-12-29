using System;
using System.Text.Json;

public static class JsonGapCases
{
    public static int DefaultOptions(int x)
    {
        JsonReaderOptions settings = default;
        var reader = new Utf8JsonReader("[0]"u8, settings);
        var captured = reader.CurrentState.Options;
        return x ^ captured.MaxDepth ^ (settings.MaxDepth << 16);
    }

    public static int DefaultState(int x)
    {
        JsonReaderState state = default;
        var reader = new Utf8JsonReader("null"u8, x >= 0, state);
        return reader.CurrentState.Options.MaxDepth + state.Options.MaxDepth * 1024;
    }

    public static int ExplicitDepth(int x)
    {
        JsonReaderOptions options = default;
        options.MaxDepth = x < 0 ? 0 : 1 + (x & 127);
        options.AllowTrailingCommas = true;
        options.AllowMultipleValues = x > 0;
        var input = new JsonReaderState(options);
        var first = new Utf8JsonReader("[1,"u8, false, input);
        first.Read();
        first.Read();
        var next = new Utf8JsonReader(",2,]"u8, true, first.CurrentState);
        int count = 0;
        while (next.Read()) ++count;
        var after = next.CurrentState.Options;
        return after.MaxDepth + (input.Options.MaxDepth << 10) +
            (after.AllowTrailingCommas ? 256 : 0) + (after.AllowMultipleValues ? 512 : 0) + count;
    }

    public static int EmptyAndCopy(int x)
    {
        JsonReaderOptions options = default;
        options.MaxDepth = x > 0 ? 7 : 0;
        var reader = new Utf8JsonReader(ReadOnlySpan<byte>.Empty, options);
        var before = reader.CurrentState;
        var copy = before.Options;
        copy.MaxDepth = 2;
        return reader.CurrentState.Options.MaxDepth ^ (before.Options.MaxDepth << 8) ^
            (options.MaxDepth << 16) ^ (copy.MaxDepth << 24);
    }
}
