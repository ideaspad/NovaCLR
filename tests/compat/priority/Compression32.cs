using System;
using System.IO;
using System.IO.Compression;

public static class Compression32Cases
{
    private static int ReadPayload(Stream input, int x)
    {
        if (!input.CanRead || input.CanSeek || input.CanWrite) return -1;
        if (input.ReadByte() != 91) return -2;
        var block = new byte[5];
        input.ReadExactly(block.AsSpan(1, 3));
        int score = (int)block[1] + block[2] * 11 + block[3] * 256;
        if (input.ReadByte() != 99 || input.ReadByte() != -1) return -3;
        return score ^ x;
    }

    private static void WritePayload(Stream output, int x)
    {
        var data = new byte[4];
        data[1] = 33;
        data[2] = (byte)x;
        data[3] = 17;
        output.WriteByte(91);
        output.Write(data, 1, 2);
        output.Flush();
        ReadOnlySpan<byte> tail = data.AsSpan(3, 1);
        output.Write(tail);
        output.WriteByte(99);
    }

    public static int DeflateRoundtrip(int x)
    {
        var stream = new MemoryStream();
        var output = new DeflateStream(stream, CompressionLevel.Fastest, true);
        if (output.CanRead || output.CanSeek || !output.CanWrite || output.BaseStream != stream) return -10;
        WritePayload(output, x);
        output.Close();
        if (output.CanWrite || output.BaseStream != null || !stream.CanRead) return -11;
        stream.Position = 0;
        using var input = new DeflateStream(stream, CompressionMode.Decompress);
        return ReadPayload(input, x);
    }

    public static int DeflateOwnership(int x)
    {
        var stream = new MemoryStream();
        using (var writer = new DeflateStream(stream, CompressionLevel.NoCompression))
        {
            writer.WriteByte((byte)x);
        }
        if (stream.CanRead) return -1;
        var buffer = stream.ToArray();
        var source = new MemoryStream(buffer);
        var reader = new DeflateStream(source, CompressionMode.Decompress, true);
        int value = reader.ReadByte();
        reader.Dispose();
        if (!source.CanRead) return -2;
        return value + buffer.Length * 256;
    }

    public static int DeflateOptions(int x)
    {
        var stream = new MemoryStream();
        var opts = new ZLibCompressionOptions
        {
            CompressionLevel = (x & 1) == 0 ? 0 : 8,
            CompressionStrategy = (ZLibCompressionStrategy)(x & 3)
        };
        using (var writer = new DeflateStream(stream, opts, true))
        {
            var orig = new byte[48];
            for (int i = 0; i < orig.Length; ++i) orig[i] = (byte)(x + i % 4);
            new MemoryStream(orig).CopyTo(writer, 7);
        }
        stream.Position = 0;
        using var reader = new DeflateStream(stream, CompressionMode.Decompress, true);
        var result = new MemoryStream();
        reader.CopyTo(result, 9);
        byte[] b = result.ToArray();
        return b.Length == 48 ? b[1] + b[47] * 256 : -1;
    }

    public static int DeflateDefault(int x)
    {
        var m = new MemoryStream();
        using (var output = new DeflateStream(m, CompressionMode.Compress))
        {
            output.WriteByte((byte)x);
            output.WriteByte(66);
        }
        byte[] bytes = m.ToArray();
        var source = new MemoryStream(bytes);
        var codec = new DeflateStream(source, CompressionMode.Decompress, false);
        var b = new byte[4];
        int count = codec.Read(b, 1, 3);
        codec.Close();
        return count + b[1] * 256 + b[2] + (source.CanRead ? 100000 : 0);
    }

    public static int GZipRoundtrip(int x)
    {
        var stream = new MemoryStream();
        var output = new GZipStream(stream, CompressionLevel.Fastest, true);
        if (output.CanRead || output.CanSeek || !output.CanWrite || output.BaseStream != stream) return -10;
        WritePayload(output, x);
        output.Close();
        if (output.CanWrite || output.BaseStream != null || !stream.CanRead) return -11;
        stream.Position = 0;
        using var input = new GZipStream(stream, CompressionMode.Decompress);
        return ReadPayload(input, x);
    }

    public static int GZipOwnership(int x)
    {
        var stream = new MemoryStream();
        using (var writer = new GZipStream(stream, CompressionLevel.NoCompression))
        {
            writer.WriteByte((byte)x);
        }
        if (stream.CanRead) return -1;
        var buffer = stream.ToArray();
        var source = new MemoryStream(buffer);
        var reader = new GZipStream(source, CompressionMode.Decompress, true);
        int value = reader.ReadByte();
        reader.Dispose();
        if (!source.CanRead) return -2;
        return value + buffer.Length * 256;
    }

    public static int GZipOptions(int x)
    {
        var stream = new MemoryStream();
        var opts = new ZLibCompressionOptions
        {
            CompressionLevel = (x & 1) == 0 ? 0 : 8,
            CompressionStrategy = (ZLibCompressionStrategy)(x & 3)
        };
        using (var writer = new GZipStream(stream, opts, true))
        {
            var orig = new byte[48];
            for (int i = 0; i < orig.Length; ++i) orig[i] = (byte)(x + i % 4);
            new MemoryStream(orig).CopyTo(writer, 7);
        }
        stream.Position = 0;
        using var reader = new GZipStream(stream, CompressionMode.Decompress, true);
        var result = new MemoryStream();
        reader.CopyTo(result, 9);
        byte[] b = result.ToArray();
        return b.Length == 48 ? b[1] + b[47] * 256 : -1;
    }

    public static int GZipDefault(int x)
    {
        var m = new MemoryStream();
        using (var output = new GZipStream(m, CompressionMode.Compress))
        {
            output.WriteByte((byte)x);
            output.WriteByte(66);
        }
        byte[] bytes = m.ToArray();
        var source = new MemoryStream(bytes);
        var codec = new GZipStream(source, CompressionMode.Decompress, false);
        var b = new byte[4];
        int count = codec.Read(b, 1, 3);
        codec.Close();
        return count + b[1] * 256 + b[2] + (source.CanRead ? 100000 : 0);
    }

    public static int ZLibRoundtrip(int x)
    {
        var stream = new MemoryStream();
        var output = new ZLibStream(stream, CompressionLevel.Fastest, true);
        if (output.CanRead || output.CanSeek || !output.CanWrite || output.BaseStream != stream) return -10;
        WritePayload(output, x);
        output.Close();
        if (output.CanWrite || output.BaseStream != null || !stream.CanRead) return -11;
        stream.Position = 0;
        using var input = new ZLibStream(stream, CompressionMode.Decompress);
        return ReadPayload(input, x);
    }

    public static int ZLibOwnership(int x)
    {
        var stream = new MemoryStream();
        using (var writer = new ZLibStream(stream, CompressionLevel.NoCompression))
        {
            writer.WriteByte((byte)x);
        }
        if (stream.CanRead) return -1;
        var buffer = stream.ToArray();
        var source = new MemoryStream(buffer);
        var reader = new ZLibStream(source, CompressionMode.Decompress, true);
        int value = reader.ReadByte();
        reader.Dispose();
        if (!source.CanRead) return -2;
        return value + buffer.Length * 256;
    }

    public static int ZLibOptions(int x)
    {
        var stream = new MemoryStream();
        var opts = new ZLibCompressionOptions
        {
            CompressionLevel = (x & 1) == 0 ? 0 : 8,
            CompressionStrategy = (ZLibCompressionStrategy)(x & 3)
        };
        using (var writer = new ZLibStream(stream, opts, true))
        {
            var orig = new byte[48];
            for (int i = 0; i < orig.Length; ++i) orig[i] = (byte)(x + i % 4);
            new MemoryStream(orig).CopyTo(writer, 7);
        }
        stream.Position = 0;
        using var reader = new ZLibStream(stream, CompressionMode.Decompress, true);
        var result = new MemoryStream();
        reader.CopyTo(result, 9);
        byte[] b = result.ToArray();
        return b.Length == 48 ? b[1] + b[47] * 256 : -1;
    }

    public static int ZLibDefault(int x)
    {
        var m = new MemoryStream();
        using (var output = new ZLibStream(m, CompressionMode.Compress))
        {
            output.WriteByte((byte)x);
            output.WriteByte(66);
        }
        byte[] bytes = m.ToArray();
        var source = new MemoryStream(bytes);
        var codec = new ZLibStream(source, CompressionMode.Decompress, false);
        var b = new byte[4];
        int count = codec.Read(b, 1, 3);
        codec.Close();
        return count + b[1] * 256 + b[2] + (source.CanRead ? 100000 : 0);
    }

    public static int DeflateBytes(int x)
    {
        var m = new MemoryStream();
        using (var output = new DeflateStream(m, CompressionLevel.Optimal, true))
        {
            output.WriteByte((byte)x);
            output.WriteByte(76);
        }
        int hash = 0;
        var b = m.ToArray();
        for (int j = 0; j < b.Length; ++j) hash = unchecked(257 * hash + b[j]);
        return hash;
    }

    public static int Dynamic(int x)
    {
        // zlib.compress(b"Bounded memory streams decode symbol tables and overlapping distances. " * 48, 6)
        var packed = Convert.FromBase64String(
            "eJztzAENwCAMBEArr2AicFJos5AAJZQtwf2E7E/AJX+GmqJb93UQe5n0gFpxNcTp2Ru25GYBGQp/bTWZs44bWmPLKBYXEhs2bNiwYcOGDRs2bNjIz5oPzkcCDA==");
        using var input = new ZLibStream(new MemoryStream(packed), CompressionMode.Decompress);
        var all = new byte[3408];
        input.ReadExactly(all, 0, all.Length);
        if (input.ReadByte() != -1) return -1;
        int hash = x;
        for (int i = 0; i < all.Length; ++i) hash = unchecked(hash * 29 + all[i]);
        return hash;
    }

    public static int Members(int x)
    {
        var m = new MemoryStream();
        using (var g = new GZipStream(m, CompressionMode.Compress, true)) g.WriteByte(25);
        using (var g = new GZipStream(m, CompressionLevel.Optimal, true)) g.WriteByte((byte)x);
        m.Position = 0;
        using var reader = new GZipStream(m, CompressionMode.Decompress);
        var b = new byte[2];
        reader.ReadExactly(b.AsSpan());
        return b[0] + b[1] * 256 + reader.ReadByte();
    }

    public static int Invalid(int x)
    {
        int flags = 0;
        var buf = new byte[16];
        buf[0] = 255;
        try { new DeflateStream(new MemoryStream(buf), CompressionMode.Decompress).ReadByte(); }
        catch (InvalidDataException) { flags++; }
        try { new GZipStream(new MemoryStream(buf), CompressionMode.Decompress).ReadByte(); }
        catch (InvalidDataException) { flags += 2; }
        var stream = new MemoryStream();
        using (var w = new ZLibStream(stream, CompressionLevel.SmallestSize, true)) w.WriteByte((byte)x);
        var damaged = stream.ToArray();
        damaged[damaged.Length - 1] ^= 127;
        var reader = new ZLibStream(new MemoryStream(damaged), CompressionMode.Decompress);
        try { reader.Read(buf.AsSpan()); }
        catch (InvalidDataException) { flags += 4; }
        return flags ^ x;
    }

    public static int Errors(int x)
    {
        var stream = new MemoryStream();
        int flags = 0;
        try { new ZLibStream(null, CompressionMode.Decompress); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream") flags++; }
        try { new DeflateStream(stream, (CompressionMode)9); }
        catch (ArgumentException e) { if (e.ParamName == "mode") flags += 2; }
        try { new GZipStream(stream, (CompressionLevel)9); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "compressionLevel") flags += 4; }
        try { new ZLibStream(new MemoryStream(new byte[2], false), CompressionMode.Compress); }
        catch (ArgumentException e) { if (e.ParamName == "stream") flags += 8; }
        var bad = new GZipStream(stream, CompressionMode.Compress, true);
        try { bad.ReadByte(); } catch (InvalidOperationException) { flags += 16; }
        try { return (int)bad.Seek(0, SeekOrigin.Begin); } catch (NotSupportedException) { flags += 32; }
        try { bad.SetLength(0); } catch (NotSupportedException) { flags += 64; }
        bad.Close();
        try { bad.WriteByte(12); } catch (ObjectDisposedException) { flags += 128; }
        try { new ZLibStream(stream, (ZLibCompressionOptions)null, true); }
        catch (ArgumentNullException e) { if (e.ParamName == "compressionOptions") flags += 256; }
        return flags ^ x;
    }

    public static int ArchiveReader(int x)
    {
        // Python zipfile, DOS date 1980-01-01, DEFLATED and STORED.
        var zip = Convert.FromBase64String(
            "UEsDBBQAAAAIAAAAIQC6HDuIDQAAADAAAAAIAAAAYWIvYy50eHSryixQSMvMSa0ikgYAUEsDBBQAAAAA" +
            "AAAAIQAkcKTdBQAAAAUAAAACAAAAeHkwMTIzNFBLAQIUABQAAAAIAAAAIQC6HDuIDQAAADAAAAAIAAAA" +
            "BAAAAAAAfAAAAAAAAABhYi9jLnR4dHRleHRQSwECFAAUAAAAAAAAACEAJHCk3QUAAAAFAAAAAgAAAAQA" +
            "AAAAAHwAAAAzAAAAeHl0ZXh0UEsFBgAAAAACAAIAbgAAAFgAAAADAHppcA==");
        using var z = new ZipArchive(new MemoryStream(zip));
        if (z.Mode != ZipArchiveMode.Read || z.Comment != "zip" || z.GetEntry("AB/c.txt") != null) return -1;
        var first = z.GetEntry("ab/c.txt");
        if (first == null || first.Archive != z || first.Name != "c.txt" || first.FullName != "ab/c.txt" ||
            first.ToString() != first.FullName || first.ExternalAttributes != 124 || first.IsEncrypted ||
            first.Comment != "text" || first.Length != 48 || first.CompressedLength != 13) return -2;
        using var input = first.Open();
        if (input.CanWrite || input.CanSeek || !input.CanRead) return -3;
        int sum = (int)first.Crc32 ^ x;
        for (int i = 0; i < 48; i++) sum = unchecked(sum * 73 + input.ReadByte());
        if (input.ReadByte() != -1) return -4;
        using var other = z.GetEntry("xy").Open();
        var text = new byte[5];
        other.ReadExactly(text, 0, 5);
        return sum + text[0] + text[4];
    }

    public static int ArchiveWriter(int x)
    {
        var m = new MemoryStream();
        var z = new ZipArchive(m, ZipArchiveMode.Create, true, System.Text.Encoding.UTF8);
        z.Comment = "aΩ";
        z.CreateEntry("dir/");
        var e = z.CreateEntry("dir/café", CompressionLevel.NoCompression);
        e.ExternalAttributes = x;
        e.Comment = "abc";
        var writer = e.Open();
        if (writer.CanRead || writer.CanSeek || !writer.CanWrite) return -1;
        writer.WriteByte(65);
        writer.WriteByte((byte)x);
        if (writer.Position != 2) return -2;
        writer.Close();
        uint crc = e.Crc32;
        z.Dispose();
        m.Position = 0;
        using var input = new ZipArchive(m, ZipArchiveMode.Read, true);
        if (input.Comment != "aΩ" || input.GetEntry("dir/").Length != 0) return -3;
        var f = input.GetEntry("dir/café");
        if (crc != f.Crc32 || f.Name != "café" || f.Archive != input || f.ExternalAttributes != x || f.Comment != "abc" ||
            f.CompressedLength != 2 || f.Length != 2) return -4;
        using var b = f.Open();
        return (int)f.Crc32 ^ b.ReadByte() ^ (b.ReadByte() * 257);
    }

    public static int ArchiveUpdate(int x)
    {
        var m = new MemoryStream();
        using (var output = new ZipArchive(m, ZipArchiveMode.Create, true))
        {
            output.CreateEntry("drop");
            using var file = output.CreateEntry("keep").Open();
            file.WriteByte(91);
            file.WriteByte(92);
        }
        using (var archive = new ZipArchive(m, ZipArchiveMode.Update, true))
        {
            var drop = archive.GetEntry("drop");
            drop.Delete();
            if (drop.Archive != null || archive.GetEntry("drop") != null) return -1;
            var keep = archive.GetEntry("keep");
            keep.Comment = "saved";
            using var update = keep.Open();
            if (!update.CanWrite || !update.CanRead || !update.CanSeek) return -2;
            update.Position = 1;
            update.WriteByte((byte)x);
            archive.CreateEntry("added");
        }
        m.Position = 0;
        using var check = new ZipArchive(m);
        if (check.GetEntry("drop") != null || check.GetEntry("added") == null ||
            check.GetEntry("keep").Comment != "saved") return -3;
        using var read = check.GetEntry("keep").Open();
        return read.ReadByte() + read.ReadByte() * 256;
    }

    public static int ArchiveErrors(int x)
    {
        int flags = 0;
        try { new ZipArchive(new MemoryStream()); } catch (InvalidDataException) { flags++; }
        try { new ZipArchive(null); } catch (ArgumentNullException e) { if (e.ParamName == "stream") flags += 2; }
        try { new ZipArchive(new MemoryStream(), (ZipArchiveMode)3); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "mode") flags += 4; }
        var m = new MemoryStream();
        var z = new ZipArchive(m, ZipArchiveMode.Create);
        try { z.CreateEntry(""); } catch (ArgumentException e) { if (e.ParamName == "entryName") flags += 8; }
        try { z.GetEntry("foo"); } catch (NotSupportedException) { flags += 16; }
        var e1 = z.CreateEntry("foo");
        try { e1.Delete(); } catch (NotSupportedException) { flags += 32; }
        var file = e1.Open();
        try { e1.Open(); } catch (IOException) { flags += 64; }
        try { z.CreateEntry("next"); } catch (IOException) { flags += 128; }
        file.Dispose();
        try { return (int)e1.Length; } catch (InvalidOperationException) { flags += 256; }
        z.Dispose();
        try { e1.Open(); } catch (ObjectDisposedException) { flags += 512; }
        return x ^ flags ^ (m.CanRead ? 1024 : 0);
    }

    public static int CompressionTransfer(int x)
    {
        var wire = Convert.FromBase64String("eJzzSM3JyVcEAAeiAhY=");
        var source = new ZLibStream(new MemoryStream(wire), CompressionMode.Decompress);
        var destination = new MemoryStream();
        var codec = new GZipStream(destination, CompressionLevel.Optimal, true);
        var sync = Stream.Synchronized(codec);
        if (sync.CanSeek || !sync.CanWrite) return -1;
        source.CopyTo(sync);
        sync.Close();
        destination.Position = 0;
        using var reader = new GZipStream(destination, CompressionMode.Decompress);
        var buffer = new byte[9];
        int n = reader.ReadAtLeast(buffer.AsSpan(), 7, false);
        int sum = x;
        for (int i = 0; i < n; ++i) sum = unchecked(sum * 31 + buffer[i]);
        return sum;
    }
}
