using System;
using System.Buffers;
using System.IO;
using System.Text;

if (Environment.Version.ToString() != "10.0.14")
    throw new InvalidOperationException("Expected Microsoft.NETCore.App 10.0.14");

using var output = new BinaryWriter(File.Open("reference.bin", FileMode.CreateNew));
output.Write("NRU1"u8);
var random = new Random(743);
Span<byte> buffer = stackalloc byte[9];
for (int i = 0; i < 200_000; ++i)
{
    if (i < 65_536)
    {
        buffer[0] = (byte)i;
        buffer[1] = (byte)(i >> 8);
    }
    int length = i < 65_536 ? 2 : random.Next(10);
    if (i >= 65_536) random.NextBytes(buffer);
    ReadOnlySpan<byte> source = buffer[..length];
    output.Write((byte)length);
    output.Write(source);
    var front = Rune.DecodeFromUtf8(source, out Rune first, out int used);
    var back = Rune.DecodeLastFromUtf8(source, out Rune last, out int tail);
    WriteDecode(output, front, first, used);
    WriteDecode(output, back, last, tail);
}

int count = 0;
for (int i = 0; i <= 0x10ffff; ++i)
{
    if (!Rune.IsValid(i)) continue;
    Rune scalar = new Rune(i);
    int length = scalar.EncodeToUtf8(buffer);
    output.Write((byte)length);
    output.Write(buffer[..length]);
    if (scalar.TryEncodeToUtf8(buffer[..(length - 1)], out int written) || written != 0)
        throw new InvalidDataException($"Unexpected short write at U+{i:X}");
    ++count;
}
Console.WriteLine($"Microsoft.NETCore.App {Environment.Version} sequences=200000 scalars={count}");

static void WriteDecode(BinaryWriter target, OperationStatus status, Rune value, int consumed)
{
    target.Write((byte)status);
    target.Write(value.Value);
    target.Write((byte)consumed);
}
