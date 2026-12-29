using System.Globalization;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10)
    throw new InvalidOperationException("Expected Microsoft .NET 10");
Console.Error.WriteLine($"System.Guid oracle .NET {Environment.Version}, CoreLib MVID {typeof(Guid).Module.ModuleVersionId}");

// Preserve all UTF-16 code units, including isolated surrogates, without a transcoder.
static string Units(string? value) => value switch
{
    null => "null",
    "" => "-",
    _ => string.Concat(value.Select(c => ((ushort)c).ToString("X4")))
};

static string Hex(Guid value) => Convert.ToHexString(value.ToByteArray(true));

static void ParseCase(string? text, bool exact = false, string? format = null)
{
    string status;
    Guid parsed = Guid.Empty;
    try
    {
        parsed = exact ? Guid.ParseExact(text!, format!) : Guid.Parse(text!);
        status = "OK";
    }
    catch (Exception e) when (e is ArgumentNullException or FormatException)
    {
        status = e.GetType().Name;
    }
    bool success = exact ? Guid.TryParseExact(text, format, out var value) : Guid.TryParse(text, out value);
    if (success != (status == "OK") || value != parsed)
        throw new InvalidOperationException("Parse and TryParse disagree");
    Console.WriteLine($"{(exact ? "E" : "P")} {Units(text)} {Units(format)} {status} {Hex(value)}");
}

static void CheckValue(Guid value, Guid other, Guid ordered)
{
    foreach (bool bigEndian in new[] { false, true })
    {
        byte[] bytes = value.ToByteArray(bigEndian);
        byte[] dest = Enumerable.Repeat((byte)0xcc, 17).ToArray();
        if (new Guid(bytes, bigEndian) != value ||
            !bigEndian && !bytes.SequenceEqual(value.ToByteArray()) ||
            value.TryWriteBytes(dest.AsSpan(0, 15), bigEndian, out int length) || length != 0 ||
            dest.Any(b => b != 0xcc) ||
            !value.TryWriteBytes(dest.AsSpan(0, 16), bigEndian, out length) || length != 16 ||
            !bytes.AsSpan().SequenceEqual(dest.AsSpan(0, 16)) || dest[16] != 0xcc)
            throw new InvalidOperationException("Guid byte contract changed");
    }
    Console.WriteLine($"V {Hex(value)} {Convert.ToHexString(value.ToByteArray())} " +
                      $"{Hex(other)} {value.CompareTo(other)} {value.Equals(other)} {Hex(ordered)}");
    foreach (string format in new[] { "", "d", "D", "N", "n", "B", "b", "P", "p", "X", "x", "G", "Dd", " " })
    {
        string expected;
        try
        {
            expected = value.ToString(format);
        }
        catch (FormatException)
        {
            expected = "FormatException";
        }
        Console.WriteLine($"F {Hex(value)} {Units(format)} {expected}");
        if (expected != "FormatException")
        {
            char[] dest = new string('?', expected.Length + 1).ToCharArray();
            if (value.TryFormat(dest.AsSpan(0, expected.Length - 1), out int length, format) ||
                length != 0 || dest.Any(c => c != '?') ||
                !value.TryFormat(dest.AsSpan(0, expected.Length), out length, format) ||
                length != expected.Length || new string(dest, 0, length) != expected || dest[length] != '?')
                throw new InvalidOperationException("Guid format contract changed");
            ParseCase(expected);
            ParseCase(" \t" + expected.ToUpperInvariant() + "\u3000", true, format);
        }
    }
}

var samples = new List<Guid> { Guid.Empty, Guid.AllBitsSet, Guid.Parse("00112233-4455-6677-8899-aabbccddeeff") };
for (int i = 0; i < 16; ++i)
{
    foreach (byte part in new byte[] { 1, 0x7f, 0x80, 0xff })
    {
        byte[] bytes = new byte[16];
        bytes[i] = part;
        samples.Add(new Guid(bytes, true));
    }
}
var random = new Random(37);
for (int i = 0; i < 96; ++i)
{
    byte[] bytes = new byte[16];
    random.NextBytes(bytes);
    samples.Add(new Guid(bytes));
}
Guid previous = Guid.Empty;
Guid[] ordered = samples.Order().ToArray();
for (int index = 0; index < samples.Count; ++index)
{
    Guid value = samples[index];
    CheckValue(value, previous, ordered[index]);
    previous = value;
}

foreach (string? format in new string?[] { null, "", "D", "D ", "z", "X", "N", "P", "B" })
{
    ParseCase(null, true, format);
    foreach (char specifier in "DNBPX")
        ParseCase(samples[2].ToString(specifier.ToString()), true, format);
}
foreach (string? text in new string?[] { null, "", " ", "-", "garbage", new string('f', 4096) })
    ParseCase(text);
foreach (char specifier in "DNBPX")
{
    string valid = samples[2].ToString(specifier.ToString());
    for (int i = 0; i <= valid.Length; ++i)
    {
        ParseCase(valid[..i]);
        if (i < valid.Length)
        {
            ParseCase(valid.Remove(i, 1));
            foreach (char c in "0+gX- \0\u00a0\u2028\u200b\ud800\uff11")
                ParseCase(valid[..i] + c + valid[(i + 1)..]);
        }
    }
}
const string d = "00112233-4455-6677-8899-aabbccddeeff";
foreach (string token in new[] { "0x", "0X", "+0", "-0", " 0", "++", "0+", "0g", "+0x", "00x", "0x+" })
{
    foreach (int start in new[] { 0, 9, 14, 19, 24, 28 })
        ParseCase(d[..start] + token + d[(start + token.Length)..]);
}
const string x = "{0x1,0x2,0x3,{0x4,0x5,0x6,0x7,0x8,0x9,0xa,0xb}}";
ParseCase(string.Join(" \u2003", x.ToCharArray()));
foreach (string token in new[] { "", "+", "+f", "-1", "0x", "0xf", "+0xff", "0x+f", "0100", "1ffff",
                                  "ffffffff", "100000000", "000000000001", "Ｆ", "fg", "f\0", "f f" })
{
    foreach (string part in new[] { "1", "2", "3", "4", "b" })
        ParseCase(x.Replace("0x" + part, "0x" + token));
}
for (int i = 0; i <= 18; ++i)
{
    var bytes = new byte[i];
    string status = "OK";
    try
    {
        _ = new Guid(bytes);
    }
    catch (ArgumentException)
    {
        status = "ArgumentException";
    }
    Console.WriteLine($"L {i} {status}");
}
