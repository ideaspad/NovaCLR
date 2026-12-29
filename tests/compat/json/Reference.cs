using System;
using System.Globalization;
using System.Text;
using System.Text.Json;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.Error.WriteLine($".NET {Environment.Version} {typeof(Utf8JsonReader).Assembly.FullName}");
if (Environment.Version.Major != 10) throw new InvalidOperationException(".NET 10 required");
while (Console.ReadLine() is string line)
{
    int space = line.IndexOf(' ');
    int depth = int.Parse(line.AsSpan(0, space));
    byte[] input = Convert.FromHexString(line.AsSpan(space + 1));
    var reader = new Utf8JsonReader(input, new JsonReaderOptions { MaxDepth = depth });
    var output = new StringBuilder();
    try
    {
        while (reader.Read())
        {
            output.Append($"{reader.TokenType},{reader.CurrentDepth},{reader.TokenStartIndex},");
            output.Append($"{reader.BytesConsumed},{(reader.ValueIsEscaped ? 1 : 0)},");
            output.Append(Convert.ToHexString(reader.ValueSpan));
            if (reader.TokenType is JsonTokenType.PropertyName or JsonTokenType.String)
            {
                output.Append(',');
                try { output.Append(Convert.ToHexString(Encoding.UTF8.GetBytes(reader.GetString()))); }
                catch (InvalidOperationException) { output.Append("invalid"); }
            }
            if (reader.TokenType == JsonTokenType.Number)
            {
                output.Append(',').Append(reader.TryGetInt64(out long i) ? i.ToString() : "-");
                output.Append(',').Append(reader.TryGetUInt64(out ulong u) ? u.ToString() : "-");
            }
            output.Append('|');
        }
        output.Append($"end,{reader.BytesConsumed}");
    }
    catch (JsonException error)
    {
        output.Append($"error,{error.LineNumber},{error.BytePositionInLine}");
    }
    Console.WriteLine(output);
}
