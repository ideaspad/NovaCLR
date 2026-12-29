using System.IO.Compression;
using System;
using System.IO;
using System.Text;
using System.Threading;

public static class DataStream32Cases
{
    public static int CompositeText(int x)
    {
        var target = new StringWriter();
        TextWriter writer = target;
        writer.NewLine = "\n";
        writer.Write((object)x);
        writer.Write("{0,4}", (object)12);
        writer.Write("{0}:{1}", "ok", 3);
        writer.Write("{0}{1}{2}", 1, "hi", false);
        writer.WriteLine((object)true);
        writer.WriteLine("{0}", (object)23);
        writer.WriteLine("{0}|{1}", "a", "b");
        writer.WriteLine("{0}-{1}-{2}", 7, 9, 11);
        return target.ToString().Length;
    }

    public static int ArrayPatterns(int x)
    {
        var target = new StringWriter();
        TextWriter writer = target;
        writer.NewLine = "|";
        object[] values = new object[] { "left", x, 7 };
        writer.Write("{0} ({1})", values);
        writer.WriteLine("{2}", values);
        ReadOnlySpan<object> slice = new ReadOnlySpan<object>(values);
        writer.Write("{1} {2}", slice);
        writer.WriteLine("{0}", slice);
        int n = target.ToString().Length;
        try { writer.Write("{6}", values); }
        catch (FormatException) { n += 11; }
        return n;
    }

    public static int StringTasks(int x)
    {
        var writer = new StringWriter();
        writer.NewLine = "\n";
        var chars = "abcdef".ToCharArray();
        var builder = new StringBuilder("bb");
        writer.WriteAsync('a').Wait();
        writer.WriteAsync("str").Wait();
        writer.WriteAsync(chars, 2, 3).Wait();
        writer.WriteAsync(builder).Wait();
        writer.WriteAsync(new ReadOnlyMemory<char>(chars, 3, 2)).Wait();
        writer.WriteLineAsync("s").Wait();
        writer.WriteLineAsync('z').Wait();
        writer.WriteLineAsync(chars, 0, 2).Wait();
        writer.WriteLineAsync(builder).Wait();
        writer.WriteLineAsync(new ReadOnlyMemory<char>(chars, 1, 3)).Wait();
        writer.FlushAsync().Wait();
        return writer.ToString().Length + (x & 3);
    }

    public static int WriterTasks(int x)
    {
        var target = new StringWriter();
        TextWriter writer = target;
        writer.NewLine = "!";
        var chars = "abc".ToCharArray();
        var builder = new StringBuilder("xyz");
        writer.WriteAsync('a').Wait();
        writer.WriteAsync("bc").Wait();
        writer.WriteAsync(chars).Wait();
        writer.WriteAsync(chars, 1, 2).Wait();
        writer.WriteAsync(builder).Wait();
        writer.WriteAsync(new ReadOnlyMemory<char>(chars)).Wait();
        writer.WriteLineAsync().Wait();
        writer.WriteLineAsync('z').Wait();
        writer.WriteLineAsync("hello").Wait();
        writer.WriteLineAsync(chars).Wait();
        writer.WriteLineAsync(chars, 1, 1).Wait();
        writer.WriteLineAsync(builder).Wait();
        writer.WriteLineAsync(new ReadOnlyMemory<char>(chars)).Wait();
        writer.FlushAsync().Wait();
        writer.FlushAsync(CancellationToken.None).Wait();
        int n = target.ToString().Length;
        writer.DisposeAsync().GetAwaiter().GetResult();
        return n + (x & 3);
    }

    public static int ReaderTasks(int x)
    {
        TextReader reader = new StringReader("0123456789");
        var chars = new char[10];
        int n = reader.ReadAsync(chars, 0, 2).Result;
        n += reader.ReadBlockAsync(chars, 2, 3).Result;
        n += reader.ReadAsync(new Memory<char>(chars, 5, 2)).Result;
        n += reader.ReadBlockAsync(new Memory<char>(chars, 7, 3)).Result;
        return n + chars[1] + chars[4] + chars[6] + chars[9] + (x & 1);
    }

    public static int ByteTasks(int x)
    {
        Stream source = new MemoryStream();
        var data = new byte[4];
        data[0] = (byte)x;
        data[1] = 11;
        data[2] = 12;
        data[3] = 13;
        source.WriteAsync(data, 0, 2).Wait();
        source.WriteAsync(data, 1, 2, CancellationToken.None).Wait();
        source.WriteAsync(new ReadOnlyMemory<byte>(data, 2, 2)).GetAwaiter().GetResult();
        source.FlushAsync().Wait();
        source.FlushAsync(CancellationToken.None).Wait();
        source.Position = 0;
        int n = source.ReadAsync(data, 0, 1).Result;
        n += source.ReadAsync(data, 1, 1, CancellationToken.None).Result;
        n += source.ReadAsync(new Memory<byte>(data, 2, 2)).Result;
        n += source.ReadAtLeastAsync(new Memory<byte>(data, 2, 2), 1, true).Result;
        n += data[0] + data[1] + data[2] + data[3];
        source.DisposeAsync().GetAwaiter().GetResult();
        return n;
    }

    public static int MemoryTasks(int x)
    {
        var source = new MemoryStream();
        var data = new byte[5];
        data[0] = (byte)x;
        data[4] = 23;
        source.WriteAsync(data, 0, 2, CancellationToken.None).Wait();
        source.WriteAsync(new ReadOnlyMemory<byte>(data, 2, 3)).GetAwaiter().GetResult();
        source.FlushAsync(CancellationToken.None).Wait();
        source.Position = 0;
        int n = source.ReadAsync(data, 0, 1, CancellationToken.None).Result;
        n += source.ReadAsync(new Memory<byte>(data, 1, 3)).Result;
        var destination = new MemoryStream();
        source.CopyToAsync(destination, 16, CancellationToken.None).Wait();
        return n + data[0] + destination.ToArray()[0];
    }

    public static int Copies(int x)
    {
        Stream source = new MemoryStream(Encoding.ASCII.GetBytes("abcd"));
        var dest = new MemoryStream();
        source.CopyToAsync(dest).Wait();
        source.Position = 1;
        source.CopyToAsync(dest, 7).Wait();
        source.Position = 2;
        source.CopyToAsync(dest, CancellationToken.None).Wait();
        source.Position = 3;
        source.CopyToAsync(dest, 4, CancellationToken.None).Wait();
        return (int)dest.Length + dest.ToArray()[7] + (x & 3);
    }

    public static int ExactInput(int x)
    {
        Stream stream = new MemoryStream(Encoding.ASCII.GetBytes("xyz"));
        var data = new byte[4];
        stream.ReadExactlyAsync(data, 0, 1).GetAwaiter().GetResult();
        stream.ReadExactlyAsync(new Memory<byte>(data, 1, 2)).GetAwaiter().GetResult();
        int n = data[0] + data[1] + data[2];
        try { stream.ReadExactlyAsync(data, 0, 4).GetAwaiter().GetResult(); }
        catch (EndOfStreamException) { n += 10; }
        return n + (x & 1);
    }

    public static int CancelledInput(int x)
    {
        var source = new MemoryStream(new byte[6]);
        var stop = new CancellationToken(true);
        var buffer = new byte[8];
        int n = source.ReadAsync(buffer, 0, 2, stop).IsCanceled ? 1 : 0;
        n += source.WriteAsync(new ReadOnlyMemory<byte>(buffer), stop).IsCanceled ? 2 : 0;
        n += source.ReadAsync(new Memory<byte>(buffer), stop).IsCanceled ? 4 : 0;
        return n + (int)source.Position + (x & 1);
    }

    public static int ReaderMemory(int x)
    {
        var reader = new StringReader("abcdefghijk");
        var data = new char[11];
        int n = reader.ReadAsync(data, 0, 3).Result;
        n += reader.ReadAsync(new Memory<char>(data, 3, 2)).Result;
        n += reader.ReadBlockAsync(data, 5, 4).Result;
        n += reader.ReadBlockAsync(new Memory<char>(data, 9, 2)).Result;
        return n + data[0] + data[3] + data[5] + data[10] + (x & 3);
    }

    public static int ReaderStream(int x)
    {
        var stream = new MemoryStream(Encoding.UTF8.GetBytes("abcédefg12345"));
        var reader = new StreamReader(stream, Encoding.UTF8, false, 128, true);
        var data = new char[12];
        int n = reader.ReadAsync(data, 0, 3).Result;
        n += reader.ReadAsync(new Memory<char>(data, 3, 2)).Result;
        n += reader.ReadBlockAsync(data, 5, 4).Result;
        n += reader.ReadBlockAsync(new Memory<char>(data, 9, 3)).Result;
        return n + data[0] + data[3] + data[5] + data[10] + (x & 3);
    }

    public static int WriterStream(int x)
    {
        var stream = new MemoryStream();
        var writer = new StreamWriter(stream, Encoding.ASCII, 128, true);
        writer.NewLine = "!";
        var chars = "abc".ToCharArray();
        writer.WriteAsync('x').Wait();
        writer.WriteAsync("abc").Wait();
        writer.WriteAsync(chars, 0, 2).Wait();
        writer.WriteAsync(new ReadOnlyMemory<char>(chars, 0, 3)).Wait();
        writer.WriteLineAsync().Wait();
        writer.WriteLineAsync('q').Wait();
        writer.WriteLineAsync("xyz").Wait();
        writer.WriteLineAsync(chars, 0, 2).Wait();
        writer.WriteLineAsync(new ReadOnlyMemory<char>(chars, 1, 2)).Wait();
        writer.FlushAsync().Wait();
        writer.FlushAsync(CancellationToken.None).Wait();
        writer.DisposeAsync().GetAwaiter().GetResult();
        return (int)stream.Length + stream.ToArray()[2] + (x & 1);
    }

    public static int Buffered(int x)
    {
        var dest = new MemoryStream();
        var buffer = new BufferedStream(dest, 4);
        byte[] data = Encoding.ASCII.GetBytes("012345");
        buffer.WriteAsync(data, 0, 2, CancellationToken.None).Wait();
        buffer.WriteAsync(new ReadOnlyMemory<byte>(data, 2, 3)).GetAwaiter().GetResult();
        buffer.FlushAsync(CancellationToken.None).Wait();
        buffer.Position = 0;
        int n = buffer.ReadAsync(data, 0, 2, CancellationToken.None).Result;
        n += buffer.ReadAsync(new Memory<byte>(data, 2, 2)).Result;
        var output = new MemoryStream();
        buffer.CopyToAsync(output, 100, CancellationToken.None).Wait();
        buffer.DisposeAsync().GetAwaiter().GetResult();
        return n + data[1] + data[3] + output.ToArray()[0] + (x & 3);
    }

    public static int BinaryRelease(int x)
    {
        var source = new MemoryStream();
        var writer = new BinaryWriter(source, Encoding.UTF8, true);
        writer.Write(x);
        writer.DisposeAsync().GetAwaiter().GetResult();
        source.Position = 0;
        return new BinaryReader(source).ReadInt32();
    }

    public static int ArchiveRelease(int x)
    {
        var source = new MemoryStream();
        var archive = new ZipArchive(source, ZipArchiveMode.Create, true);
        var entry = archive.CreateEntry("file.txt", CompressionLevel.NoCompression);
        var data = entry.Open();
        data.WriteByte((byte)x);
        data.Dispose();
        archive.DisposeAsync().GetAwaiter().GetResult();
        source.Position = 0;
        var check = new ZipArchive(source, ZipArchiveMode.Read);
        return check.GetEntry("file.txt")!.Open().ReadByte();
    }


    public static int GzipTasks(int x)
    {
        var store = new MemoryStream();
        var write = new GZipStream(store, CompressionMode.Compress, true);
        var data = Encoding.ASCII.GetBytes("abcdef");
        write.WriteAsync(data, 0, 3, CancellationToken.None).Wait();
        write.WriteAsync(new ReadOnlyMemory<byte>(data, 3, 3)).GetAwaiter().GetResult();
        write.FlushAsync(CancellationToken.None).Wait();
        write.DisposeAsync().GetAwaiter().GetResult();
        store.Position = 0;
        var read = new GZipStream(store, CompressionMode.Decompress);
        var dst = new byte[6];
        int n = read.ReadAsync(dst, 0, 2, CancellationToken.None).Result;
        n += read.ReadAsync(new Memory<byte>(dst, 2, 2)).Result;
        var tail = new MemoryStream();
        read.CopyToAsync(tail, 128, CancellationToken.None).Wait();
        return n + dst[0] + dst[3] + (int)tail.Length + (x & 1);
    }

    public static int DeflateTasks(int x)
    {
        var store = new MemoryStream();
        var write = new DeflateStream(store, CompressionMode.Compress, true);
        var data = Encoding.ASCII.GetBytes("abcdef");
        write.WriteAsync(data, 0, 3, CancellationToken.None).Wait();
        write.WriteAsync(new ReadOnlyMemory<byte>(data, 3, 3)).GetAwaiter().GetResult();
        write.FlushAsync(CancellationToken.None).Wait();
        write.DisposeAsync().GetAwaiter().GetResult();
        store.Position = 0;
        var read = new DeflateStream(store, CompressionMode.Decompress);
        var dst = new byte[6];
        int n = read.ReadAsync(dst, 0, 2, CancellationToken.None).Result;
        n += read.ReadAsync(new Memory<byte>(dst, 2, 2)).Result;
        var tail = new MemoryStream();
        read.CopyToAsync(tail, 128, CancellationToken.None).Wait();
        return n + dst[1] + dst[2] + (int)tail.Length + (x & 3);
    }

    public static int ZlibTasks(int x)
    {
        var store = new MemoryStream();
        var write = new ZLibStream(store, CompressionMode.Compress, true);
        var data = Encoding.ASCII.GetBytes("abcdef");
        write.WriteAsync(data, 0, 3, CancellationToken.None).Wait();
        write.WriteAsync(new ReadOnlyMemory<byte>(data, 3, 3)).GetAwaiter().GetResult();
        write.FlushAsync(CancellationToken.None).Wait();
        write.DisposeAsync().GetAwaiter().GetResult();
        store.Position = 0;
        var read = new ZLibStream(store, CompressionMode.Decompress);
        var dst = new byte[6];
        int n = read.ReadAsync(dst, 0, 2, CancellationToken.None).Result;
        n += read.ReadAsync(new Memory<byte>(dst, 2, 2)).Result;
        var tail = new MemoryStream();
        read.CopyToAsync(tail, 128, CancellationToken.None).Wait();
        return n + dst[1] + dst[3] + (int)tail.Length + (x & 1);
    }

    public static int WriterDispatch(int x)
    {
        TextWriter sink = TextWriter.Null;
        var stop = new CancellationToken(true);
        int n = sink.ToString()!.Length;
        if (sink.WriteAsync(new StringBuilder("discard"), stop).IsCompletedSuccessfully) n += 2;
        if (sink.FlushAsync(stop).IsCompletedSuccessfully) n += 4;
        TextWriter encoded = new StreamWriter(new MemoryStream());
        var synchronized = TextWriter.Synchronized(encoded);
        var output = new StringWriter();
        TextWriter writer = output;
        writer.Write("{0}", (object)x);
        n += encoded.ToString()!.Length + synchronized.ToString()!.Length + writer.ToString()!.Length;
        var sync = TextWriter.Synchronized(writer);
        return n + sync.ToString()!.Length + StreamWriter.Null.ToString()!.Length;
    }

    public static int Failures(int x)
    {
        var stream = new MemoryStream();
        stream.Dispose();
        var failed = stream.ReadAsync(new byte[1], 0, 1, CancellationToken.None);
        int n = failed.IsFaulted ? 1 : 0;
        try { failed.GetAwaiter().GetResult(); }
        catch (ObjectDisposedException) { n += 2; }
        var writer = new StringWriter();
        writer.Dispose();
        try { writer.WriteAsync("x").Wait(); }
        catch (ObjectDisposedException) { n += 4; }
        var sw = new StreamWriter(new MemoryStream());
        sw.Dispose();
        try { sw.WriteAsync("x").Wait(); }
        catch (ObjectDisposedException) { n += 8; }
        return n + (x & 1);
    }

}
