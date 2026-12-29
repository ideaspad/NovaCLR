using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

public static class JsonExtra32Cases
{
    public static int Text(int x)
    {
        string value = JsonSerializer.Serialize(x);
        return JsonSerializer.Deserialize<int>(value) + 3 * value.Length;
    }

    public static int Escapes(int x)
    {
        string value = JsonSerializer.Serialize("λ+A\n&");
        return value == "\"\\u03BB\\u002BA\\n\\u0026\"" && JsonSerializer.Deserialize<string>(value) == "λ+A\n&" ? x : 37;
    }

    public static int Flags(int x)
    {
        var options = new JsonSerializerOptions
        {
            NumberHandling = JsonNumberHandling.WriteAsString | JsonNumberHandling.AllowReadingFromString
        };
        string payload = JsonSerializer.Serialize(x, options);
        return JsonSerializer.Deserialize<int>(payload, options) + payload.Length + (options.IsReadOnly ? 72 : 0);
    }

    public static int Scalar(int x)
    {
        string s = JsonSerializer.Serialize(x < 0);
        var numbers = JsonSerializer.Serialize(3.25);
        return (JsonSerializer.Deserialize<bool>(s) ? 10 : 21) + (int)(JsonSerializer.Deserialize<double>(numbers) * 4);
    }

    public static int Bytes(int x)
    {
        byte[] data = JsonSerializer.SerializeToUtf8Bytes(x);
        return JsonSerializer.Deserialize<int>(data) + data.Length;
    }

    public static int CharacterSpan(int x) => JsonSerializer.Deserialize<int>("+3020!".AsSpan(1, 4)) + x;

    public static int Stream(int x)
    {
        var stream = new MemoryStream();
        JsonSerializer.Serialize(stream, x);
        stream.Position = 0;
        return JsonSerializer.Deserialize<int>(stream) + (int)stream.Position;
    }

    public static int Trees(int x)
    {
        var doc = JsonSerializer.SerializeToDocument(x);
        var element = JsonSerializer.SerializeToElement(x + 1);
        var node = JsonSerializer.SerializeToNode(x + 2);
        return JsonSerializer.Deserialize<int>(doc) + JsonSerializer.Deserialize<int>(element) + JsonSerializer.Deserialize<int>(node);
    }

    public static int ReadToken(int x)
    {
        var data = JsonSerializer.SerializeToUtf8Bytes(x);
        var reader = new Utf8JsonReader(data);
        return JsonSerializer.Deserialize<int>(ref reader) + (int)reader.BytesConsumed + (int)reader.TokenType;
    }

    public static int Null(int x) => JsonSerializer.Serialize<string>(null) == "null"
        && JsonSerializer.Deserialize<string>("null") == null && JsonSerializer.SerializeToNode<string>(null) == null ? x : 12;

    public static int BadNumber(int x)
    {
        try { return JsonSerializer.Deserialize<int>("\"3\""); }
        catch (JsonException) { return x + 8; }
    }

    public static int Comments(int x)
    {
        var options = new JsonSerializerOptions { ReadCommentHandling = JsonCommentHandling.Skip };
        return JsonSerializer.Deserialize<int>("/*hello*/-190", options) + x;
    }

    public static int Camel(int x)
    {
        var camel = JsonNamingPolicy.CamelCase;
        return camel.ConvertName("JSONValue") == "jsonValue" && camel.ConvertName("ID Name") == "id Name" ? x : 127;
    }

    public static int Names(int x)
    {
        return JsonNamingPolicy.SnakeCaseLower.ConvertName("ABCValue") == "abc_value"
            && JsonNamingPolicy.SnakeCaseUpper.ConvertName("userID2Name") == "USER_ID2_NAME"
            && JsonNamingPolicy.KebabCaseLower.ConvertName("HTTP ServerAPI") == "http-server-api"
            && JsonNamingPolicy.KebabCaseUpper.ConvertName("_user_Name") == "_USER_NAME" ? x : 49;
    }

    public static int Policies(int x)
    {
        var config = new JsonSerializerOptions(JsonSerializerOptions.Web);
        config.DictionaryKeyPolicy = config.PropertyNamingPolicy;
        config.PropertyNamingPolicy = JsonNamingPolicy.KebabCaseUpper;
        return config.DictionaryKeyPolicy.ConvertName("XMLData") == "xmlData"
            && config.PropertyNamingPolicy.ConvertName("XMLData") == "XML-DATA" ? x : -701;
    }

    public static int Lock(int x)
    {
        var config = new JsonSerializerOptions();
        string s = JsonSerializer.Serialize(x, config);
        try { config.DictionaryKeyPolicy = JsonNamingPolicy.SnakeCaseUpper; }
        catch (InvalidOperationException) { return s.Length + x; }
        return 0;
    }

    public static int BoxText(int x)
    {
        var t = typeof(int);
        string payload = JsonSerializer.Serialize(x, t);
        return (int)JsonSerializer.Deserialize(payload, t) + (int)JsonSerializer.Deserialize(payload.AsSpan(), t);
    }

    public static int BoxBytes(int x)
    {
        byte[] data = JsonSerializer.SerializeToUtf8Bytes(x, typeof(int));
        var reader = new Utf8JsonReader(data);
        return (int)JsonSerializer.Deserialize(data, typeof(int)) + (int)JsonSerializer.Deserialize(ref reader, typeof(int));
    }

    public static int BoxStream(int x)
    {
        var stream = new MemoryStream();
        JsonSerializer.Serialize(stream, x, typeof(int));
        stream.Position = 0;
        return (int)JsonSerializer.Deserialize(stream, typeof(int)) + (int)stream.Length;
    }

    public static int BoxTrees(int x)
    {
        var t = typeof(int);
        var doc = JsonSerializer.SerializeToDocument(x, t);
        var element = JsonSerializer.SerializeToElement(x + 1, t);
        var node = JsonSerializer.SerializeToNode(x + 2, t);
        return (int)JsonSerializer.Deserialize(doc, t) + (int)JsonSerializer.Deserialize(element, t) + (int)JsonSerializer.Deserialize(node, t);
    }

    public static int ScalarKinds(int x)
    {
        char c = JsonSerializer.Deserialize<char>(JsonSerializer.Serialize('Ω'));
        byte b = JsonSerializer.Deserialize<byte>("254");
        short s = JsonSerializer.Deserialize<short>("-219");
        long n = JsonSerializer.Deserialize<long>(JsonSerializer.Serialize((long)x + 4000000000L));
        return (int)n + b + c + s;
    }

    public static int Overflow(int x)
    {
        try { return JsonSerializer.Deserialize<int>("2147483648"); }
        catch (JsonException) { return x - 5; }
    }

    public static int BoxedPolicies(int x)
    {
        string value = JsonSerializer.Serialize(x < 0, typeof(bool));
        return (bool)JsonSerializer.Deserialize(value, typeof(bool)) ? x - 4 : x + 9;
    }

    public static int BoxedStrings(int x)
    {
        var payload = JsonSerializer.Serialize("💫", typeof(string));
        return (string)JsonSerializer.Deserialize(payload, typeof(string)) == "💫" ? x + 3 : 0;
    }

    public static int NamedNumbers(int x)
    {
        var options = new JsonSerializerOptions { NumberHandling = JsonNumberHandling.AllowNamedFloatingPointLiterals };
        var payload = JsonSerializer.Serialize(double.PositiveInfinity, options);
        return payload == "\"Infinity\"" && JsonSerializer.Deserialize<double>(payload, options) == double.PositiveInfinity ? x + 1 : 0;
    }

    public static int NullPolicy(int x)
    {
        try { JsonNamingPolicy.SnakeCaseLower.ConvertName(null); }
        catch (ArgumentNullException e) { return e.ParamName == "name" ? x : 999; }
        return 0;
    }

    public static int NodeOptions(int x)
    {
        var array = new JsonArray { JsonNode.Parse("2"), JsonValue.Create(2), double.PositiveInfinity };
        var options = new JsonSerializerOptions
        {
            NumberHandling = JsonNumberHandling.WriteAsString,
            WriteIndented = true,
            IndentCharacter = '\t',
            IndentSize = 1,
            NewLine = "\n"
        };
        var text = array.ToJsonString(options);
        return text == "[\n\t2,\n\t\"2\",\n\t\"Infinity\"\n]" && !options.IsReadOnly ? x + 2 : 0;
    }

    public static int InvalidText(int x)
    {
        try { return JsonSerializer.Deserialize<int>("\"+-5\"", JsonSerializerOptions.Web); }
        catch (JsonException) { return x + 6; }
    }

    public static int ReferenceNodes(int x)
    {
        var array = new JsonArray();
        var first = new JsonObject { ["A"] = 3 };
        var next = new JsonObject { ["A"] = x };
        array.Add(first);
        first.ReplaceWith(next);
        return first.Parent == null && next.Parent == array ? array[0]["A"].GetValue<int>() + 2 : -75;
    }
}
