using System;
using System.Text.Json;

public static class JsonCommentCases
{
    public static int Block(int x)
    {
        var options = new JsonReaderOptions { CommentHandling = JsonCommentHandling.Allow };
        var reader = new Utf8JsonReader(x < 0 ? "/*雪🦉*/true"u8 : "/*a\\n*/null"u8, options);
        if (!reader.Read()) return -1;
        var text = reader.GetComment();
        return unchecked(text.Length * 31 + text[0] * 313 + text[1] * 317 + text[2]);
    }

    public static int Line(int x)
    {
        var options = new JsonReaderOptions { CommentHandling = JsonCommentHandling.Allow };
        var reader = new Utf8JsonReader(x < 0 ? "//雪\r\n0"u8 : "//x\n1"u8, options);
        if (!reader.Read()) return -1;
        var text = reader.GetComment();
        if (!reader.Read()) return -2;
        return text.Length * 100000 + text[0] + (int)reader.BytesConsumed;
    }

    public static int Empty(int x)
    {
        var options = new JsonReaderOptions { CommentHandling = JsonCommentHandling.Allow };
        var reader = new Utf8JsonReader(x < 0 ? "/**/true"u8 : "//\nnull"u8, options);
        reader.Read();
        return reader.GetComment().Length;
    }

    public static int WrongToken(int x)
    {
        var reader = new Utf8JsonReader(x == 0 ? "[]"u8 : x == 1 ? "null"u8 :
            x == -1 ? "{}"u8 : x < 0 ? "18"u8 : "\"ok\""u8);
        reader.Read();
        try { return reader.GetComment().Length; }
        catch (InvalidOperationException e)
        {
            int hash = e.Source == "System.Text.Json.Rethrowable" ? 42 : 0;
            string message = e.Message;
            for (int i = 0; i < message.Length; ++i) hash = unchecked(hash * 31 + message[i]);
            return hash;
        }
    }

    public static int ResumeBeforeRead(int x)
    {
        var options = new JsonReaderOptions { CommentHandling = JsonCommentHandling.Allow };
        var first = new Utf8JsonReader(x < 0 ? "/*雪*/"u8 : "/*abc*/"u8, false, new JsonReaderState(options));
        if (!first.Read()) return -1;
        var next = new Utf8JsonReader("null"u8, true, first.CurrentState);
        return next.GetComment().Length;
    }

    public static int Recovery(int x)
    {
        var options = new JsonReaderOptions { CommentHandling = JsonCommentHandling.Allow };
        var reader = new Utf8JsonReader(x < 0 ? "[/*雪*/1]"u8 : "[//ok\n2]"u8, options);
        if (!reader.Read()) return -1;
        int acc = 0;
        try { return reader.GetComment().Length; }
        catch (InvalidOperationException e)
        {
            acc = (e.Source == "System.Text.Json.Rethrowable" ? 1000 : 0) +
                (int)reader.TokenType * 100 + (int)reader.TokenStartIndex * 10 + (int)reader.BytesConsumed;
        }
        if (!reader.Read()) return -2;
        var comment = reader.GetComment();
        if (!reader.Read() || reader.TokenType != JsonTokenType.Number) return -3;
        return unchecked(acc * 1000 + comment.Length * 100 + comment[0] + (int)reader.BytesConsumed);
    }
}
