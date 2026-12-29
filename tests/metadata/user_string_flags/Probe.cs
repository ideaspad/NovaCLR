// Metadata oracle only. Run with a CoreLib image and a new output TSV path.
// Every row comes from a decoded ldstr operand in an actual MethodDef body.
// The raw #US walk is a cross-check, never a source of reachable tokens.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

static class Probe
{
    static readonly Dictionary<ushort, OpCode> Ops = typeof(OpCodes)
        .GetFields(BindingFlags.Public | BindingFlags.Static)
        .Where(f => f.FieldType == typeof(OpCode))
        .Select(f => (OpCode)f.GetValue(null)).ToDictionary(o => (ushort)o.Value);

    // ECMA-335 II.24.2.4 plus the accepted Roslyn Latin-1 variation.
    static bool Cli(string text, byte flag)
    {
        bool required = text.Any(c => c > 255 || c is >= (char)1 and <= (char)8
            or >= (char)14 and <= (char)31 or (char)39 or (char)45 or (char)127);
        return flag == 0 ? !required : flag == 1 && (required || text.Any(c => c >= 128));
    }

    // Observed marking in the implementation image. Test the rule on all
    // ldstr sites and independently on every nonempty encoded heap entry.
    static bool Mark(string text) => text.Any(c => c is >= (char)1 and <= (char)8
        or >= (char)14 and <= (char)31 or >= (char)127);

    static IEnumerable<(int offset, int token)> Strings(byte[] il)
    {
        int i = 0;
        while (i < il.Length)
        {
            int start = i;
            int opcode = il[i++];
            if (opcode == 0xfe) opcode = (opcode << 8) | il[i++];
            OperandType tag = Ops[(ushort)opcode].OperandType;
            int size = tag switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineI or OperandType.ShortInlineBrTarget or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => checked(4 * (BitConverter.ToInt32(il, i) + 1)),
                _ => 4
            };
            if (size < 0 || size > il.Length - i) throw new BadImageFormatException();
            if (tag == OperandType.InlineString)
            {
                if (opcode != 0x72) throw new BadImageFormatException();
                yield return (start, BitConverter.ToInt32(il, i));
            }
            i += size;
        }
    }

    static int Main(string[] args)
    {
        byte[] data = File.ReadAllBytes(args[0]);
        Console.WriteLine("Image " + Convert.ToHexString(SHA256.HashData(data)));
        using var pe = new PEReader(new MemoryStream(data));
        var md = pe.GetMetadataReader();
        int start = pe.PEHeaders.MetadataStartOffset + md.GetHeapMetadataOffset(HeapIndex.UserString);
        int length = md.GetHeapSize(HeapIndex.UserString);
        var entries = new Dictionary<int, (byte flag, bool cli, bool observed, int punctuation)>();
        int index = 1;
        while (index < length)
        {
            int at = index;
            int size = data[start + index++];
            if (size >= 0x80)
            {
                if (size >= 0xe0) throw new BadImageFormatException();
                if (size >= 0xc0)
                {
                    size = ((size & 31) << 8) | data[start + index++];
                    size = (size << 8) | data[start + index++];
                }
                else size &= 63;
                size = (size << 8) | data[start + index++];
            }
            if (size == 0) continue;
            if ((size & 1) == 0 || size > length - index) throw new BadImageFormatException();
            string raw = new string(MemoryMarshal.Cast<byte, char>(data.AsSpan(start + index, size - 1)));
            if (raw != md.GetUserString(MetadataTokens.UserStringHandle(at))) throw new BadImageFormatException();
            byte flag = data[start + index + size - 1];
            int bits = (raw.Contains('-') ? 1 : 0) | (raw.Contains('\'') ? 2 : 0);
            entries.Add(0x70000000 | at, (flag, Cli(raw, flag), flag == (Mark(raw) ? 1 : 0), bits));
            index += size;
        }
        using var output = new StreamWriter(new FileStream(args[1], FileMode.CreateNew, FileAccess.Write));
        output.WriteLine("method\toffset\ttoken\tterminal\tcli\tobserved\tpunctuation");
        int bodies = 0, sites = 0, mismatches = 0;
        var used = new HashSet<int>();
        foreach (var h in md.MethodDefinitions)
        {
            var method = md.GetMethodDefinition(h);
            if (method.RelativeVirtualAddress == 0 ||
                (method.ImplAttributes & MethodImplAttributes.CodeTypeMask) != MethodImplAttributes.IL) continue;
            int id = MetadataTokens.GetToken(h);
            bodies++;
            foreach (var (offset, token) in Strings(pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes()))
            {
                var info = entries[token];
                used.Add(token);
                sites++;
                if (!info.cli) mismatches++;
                output.WriteLine($"{id:X8}\tIL_{offset:X4}\t{token:X8}\t{info.flag}\t{info.cli}\t{info.observed}\t{info.punctuation}");
            }
        }
        var referenced = used.Select(token => entries[token]).ToArray();
        Console.WriteLine($"Heap {entries.Count} CLI differences {entries.Values.Count(x => !x.cli)} observed differences {entries.Values.Count(x => !x.observed)}");
        Console.WriteLine($"Bodies {bodies} sites {sites} distinct tokens {used.Count} different sites {mismatches}");
        Console.WriteLine($"Referenced CLI differences {referenced.Count(x => !x.cli)} observed differences {referenced.Count(x => !x.observed)}");
        Console.WriteLine("Punctuation among referenced CLI differences " +
            string.Join(", ", referenced.Where(x => !x.cli).GroupBy(x => x.punctuation).Select(g => $"{g.Key}={g.Count()}")));
        return referenced.Any(x => !x.observed) ? 1 : 0;
    }
}
