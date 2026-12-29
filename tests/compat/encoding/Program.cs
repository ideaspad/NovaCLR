using System;
using System.IO;
using System.Linq;
using System.Text;

static class Program
{
    static string Hex(byte[] bytes) => bytes.Length == 0 ? "-" : Convert.ToHexString(bytes);
    static string Hex(char[] chars) => chars.Length == 0 ? "-" :
        string.Concat(chars.Select(ch => ((int)ch).ToString("X4")));

    static void Decode(TextWriter log, bool strict, byte[] bytes, int split, int capacity,
                       bool flush, bool? bigEndian = null)
    {
        var decoder = bigEndian.HasValue ?
            new UnicodeEncoding(bigEndian.Value, true, strict).GetDecoder() :
            new UTF8Encoding(false, strict).GetDecoder();
        bool first = true;
        bool completed = false;
        int Step(byte[] source, int size, bool final)
        {
            var dst = Enumerable.Repeat((char)0x5555, size).ToArray();
            string result;
            int used = -1;
            try
            {
                decoder.Convert(source, dst, final, out used, out int written, out bool done);
                completed = done;
                result = $"ok {used} {written} {(done ? 1 : 0)} 0 -";
            }
            catch (DecoderFallbackException e)
            {
                result = $"invalid 0 0 0 {e.Index} {Hex(e.BytesUnknown!)}";
                used = int.MinValue;
            }
            catch (ArgumentException) { result = "space 0 0 0 0 -"; used = int.MinValue; }
            log.WriteLine($"D {(first ? 1 : 0)} {(strict ? 1 : 0)} {(final ? 1 : 0)} {size} {Hex(source)} {result} {Hex(dst)}");
            first = false;
            return used;
        }
        if (split > 0 && Step(bytes[..split], 16, false) < 0) return;
        int used = Step(bytes[split..], capacity, flush);
        // UTF-16 can rewind one byte into the first block. Replay that byte
        // on success, but never continue an exceptional conversion.
        if (used != int.MinValue && (!flush || used + split != bytes.Length || !completed))
            Step(bytes[(split + used)..], 16, true);
    }

    static void Encode(TextWriter log, bool strict, char[] chars, int split, int capacity,
                       bool flush, bool? bigEndian = null)
    {
        var encoder = bigEndian.HasValue ?
            new UnicodeEncoding(bigEndian.Value, true, strict).GetEncoder() :
            new UTF8Encoding(false, strict).GetEncoder();
        bool first = true;
        bool completed = false;
        int Step(char[] source, int size, bool final)
        {
            var dst = Enumerable.Repeat((byte)0x55, size).ToArray();
            string result;
            int used = -1;
            try
            {
                encoder.Convert(source, dst, final, out used, out int written, out bool done);
                completed = done;
                result = $"ok {used} {written} {(done ? 1 : 0)} 0 -";
            }
            catch (EncoderFallbackException e)
            {
                result = $"invalid 0 0 0 {e.Index} {Hex(new[] { e.CharUnknown })}";
                used = -1;
            }
            catch (ArgumentException) { result = "space 0 0 0 0 -"; used = -1; }
            log.WriteLine($"E {(first ? 1 : 0)} {(strict ? 1 : 0)} {(final ? 1 : 0)} {size} {Hex(source)} {result} {Hex(dst)}");
            first = false;
            return used;
        }
        if (split > 0 && Step(chars[..split], 32, false) < 0) return;
        int used = Step(chars[split..], capacity, flush);
        if (used >= 0 && (!flush || !completed)) Step(chars[(split + used)..], 32, true);
    }

    static void Utf16(TextWriter log, bool big, string[] cases)
    {
        foreach (bool strict in new[] { false, true })
        {
            foreach (bool flush in new[] { false, true })
            foreach (string s in cases.Append("\ufeffA\ufffe").Append("\ud800A\udc00\udbff"))
            {
                var bytes = s.SelectMany(ch => big ?
                    new byte[] { (byte)(ch >> 8), (byte)ch } :
                    new byte[] { (byte)ch, (byte)(ch >> 8) }).ToArray();
                foreach (var input in new[] { bytes, bytes.Append((byte)0xd8).ToArray() })
                for (int split = 0; split <= input.Length; ++split)
                for (int size = 0; size <= 5; ++size)
                    Decode(log, strict, input, split, size, flush, big);
                for (int split = 0; split <= s.Length; ++split)
                for (int size = 0; size <= 9; ++size)
                    Encode(log, strict, s.ToCharArray(), split, size, flush, big);
            }
            var random = new Random(0x1641);
            char[] pool = ['\0', 'A', '\u1234', '\ud800', '\udbff', '\udc00', '\udfff', '\ufeff'];
            for (int row = 0; row < 2048; ++row)
            {
                var chars = Enumerable.Range(0, random.Next(1, 11))
                    .Select(_ => pool[random.Next(pool.Length)]).ToArray();
                var bytes = new byte[random.Next(1, 20)];
                random.NextBytes(bytes);
                bool final = random.Next(2) != 0;
                Decode(log, strict, bytes, random.Next(bytes.Length + 1), random.Next(9), final, big);
                Encode(log, strict, chars, random.Next(chars.Length + 1), random.Next(14), final, big);
            }
        }
    }

    static void Main(string[] args)
    {
        if (Environment.Version.Major != 10) throw new InvalidOperationException("Requires .NET 10");
        Console.WriteLine($"runtime={Environment.Version}");
        using var log = new StreamWriter(args[0], false, new UTF8Encoding(false));
        string[] octets = ["", "00", "417F00", "C280", "DFBF", "E0A080", "ED9FBF", "EE8080", "EFBFBF",
            "F0908080", "F48FBFBF", "EFBBBF", "E4B8AD00F09F9880", "80", "C0AF", "C180", "C241", "E0",
            "E0A0", "E08080", "EDA080", "E18041", "E1C280", "F0", "F09F", "F09F98", "F0808080",
            "F4908080", "F5808080", "FFFE", "F09F4180", "41E4B8", "41F09F9880", "418041",
            "4142FF", "C2A2FF", "F09F9880FF", "FF41F0908080", "E180E18080", "F1808041", "E1C241"];
        string[] text = ["", "\0", "\x7f\x80\u07ff\u0800", "\ud7ff\ue000\uffff", "\ud800\udc00",
            "\udbff\udfff", "\ufeff", "中\0😀", "\ud800", "\udfff", "\ud800A", "\ud800\ud800",
            "\ud800\ud800\udc00", "\udc00\ud800", "\udc00\udfff", "A\ud800", "A\udc00B",
            "A😀B", "😀\udfff", "中\ud800\udc00", "A\ud800A\udc00", "\ud800\udc00\ud800"];
        foreach (bool strict in new[] { false, true })
        {
            foreach (bool flush in new[] { false, true })
            {
                foreach (string hex in octets)
                {
                    byte[] input = Convert.FromHexString(hex);
                    for (int split = 0; split <= input.Length; ++split)
                    for (int size = 0; size <= 5; ++size) Decode(log, strict, input, split, size, flush);
                }
                foreach (string s in text)
                {
                    for (int split = 0; split <= s.Length; ++split)
                    for (int size = 0; size <= 8; ++size) Encode(log, strict, s.ToCharArray(), split, size, flush);
                }
            }
            for (int lead = 0; lead < 256; ++lead)
            {
                Decode(log, strict, [(byte)lead], 0, 4, true);
                foreach (byte next in new byte[] { 0, 0x7f, 0x80, 0x8f, 0x90, 0x9f, 0xa0, 0xbf, 0xc0, 0xff })
                    Decode(log, strict, [(byte)lead, next, 0x80, 0x80], 1, 8, true);
            }
            // Identical mixed inputs in each mode, including consecutive
            // broken sequences and retries after an output-limited prefix.
            var random = new Random(0x741);
            char[] pool = ['\0', 'A', '\u0080', '\u0800', '\ud800', '\udbff', '\udc00', '\udfff', '\uffff'];
            for (int row = 0; row < 2048; ++row)
            {
                int count = random.Next(1, 10);
                byte[] bytes = new byte[count];
                char[] chars = new char[count];
                random.NextBytes(bytes);
                for (int k = 0; k < count; ++k) chars[k] = pool[random.Next(pool.Length)];
                int cut = random.Next(count + 1);
                bool final = random.Next(2) != 0;
                Decode(log, strict, bytes, cut, random.Next(8), final);
                Encode(log, strict, chars, cut, random.Next(12), final);
            }
        }
        var all = new StringBuilder();
        for (int cp = 0; cp <= 0x10ffff; ++cp)
            if (Rune.IsValid(cp)) all.Append(char.ConvertFromUtf32(cp));
        File.WriteAllBytes(args[1], new UTF8Encoding(false, true).GetBytes(all.ToString()));
        using var bom = new StreamWriter(args[2], false, new UTF8Encoding(false));
        foreach (bool emit in new[] { false, true })
        {
            bom.WriteLine(Hex(new UTF8Encoding(emit).GetPreamble()));
            foreach (bool big in new[] { false, true })
                bom.WriteLine(Hex(new UnicodeEncoding(big, emit).GetPreamble()));
        }
        foreach (bool big in new[] { false, true })
        {
            int index = big ? 5 : 3;
            using var rows = new StreamWriter(args[index], false, new UTF8Encoding(false));
            Utf16(rows, big, text);
            File.WriteAllBytes(args[index + 1], new UnicodeEncoding(big, true, true).GetBytes(all.ToString()));
        }
    }
}
