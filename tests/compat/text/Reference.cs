using System;
using System.Globalization;
using System.Text;

internal static class Reference
{
    private static string? Decode(string token)
    {
        if (token == "-")
            return null;
        if (token == ".")
            return string.Empty;
        var units = new char[token.Length / 4];
        for (int i = 0; i < units.Length; ++i)
            units[i] = (char)ushort.Parse(token.AsSpan(i * 4, 4), NumberStyles.HexNumber);
        return new string(units);
    }

    private static string Encode(string value)
    {
        var result = new StringBuilder();
        foreach (char unit in value)
            result.Append(((int)unit).ToString("X4"));
        return value.Length == 0 ? "." : result.ToString();
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        while (Console.ReadLine() is string line)
        {
            string[] parts = line.Split(' ');
            string? left = Decode(parts[1]);
            string? right = Decode(parts[2]);
            int start = int.Parse(parts[3]);
            int count = int.Parse(parts[4]);
            try
            {
                string result = parts[0] switch
                {
                    "length" => left!.Length.ToString(),
                    "at" => ((int)left![start]).ToString(),
                    "sub" => Encode(left!.Substring(start, count)),
                    "tail" => Encode(left!.Substring(start)),
                    "concat" => Encode(string.Concat(left, right)),
                    "compare" => string.CompareOrdinal(left, right).ToString(),
                    "equals" => string.Equals(left, right, StringComparison.Ordinal) ? "1" : "0",
                    "find" => left!.IndexOf(right!, start, count, StringComparison.Ordinal).ToString(),
                    "contains" => left!.Contains(right!, StringComparison.Ordinal) ? "1" : "0",
                    _ => throw new InvalidOperationException()
                };
                Console.WriteLine(result);
            }
            catch (Exception error) when (error is IndexOutOfRangeException or
                ArgumentOutOfRangeException or ArgumentNullException or NullReferenceException)
            {
                Console.WriteLine(error.GetType().FullName);
            }
        }
    }
}
