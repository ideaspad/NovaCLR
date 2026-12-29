using System;
using System.IO;

internal static class StreamExtensions
{
    extension(MemoryStream stream)
    {
        public int ReadAndClose
        {
            get
            {
                using (stream)
                {
                    return stream.ReadByte();
                }
            }
        }
    }
}

public static class StreamLanguageCases
{
    public static int DisposeByExtension(int x)
    {
        using var reader = new StringReader("a");
        var stream = new MemoryStream(new byte[] { (byte)x, 8 });
        int head = stream.ReadAndClose;
        return stream.CanRead ? -1 : head + reader.Read();
    }

    public static int DisposeOnException(int x)
    {
        var stream = new MemoryStream();
        Stream alias = stream;
        try
        {
            using (alias)
            {
                alias.WriteByte((byte)x);
                if (x < 0) throw new InvalidOperationException();
            }
        }
        catch (InvalidOperationException)
        {
            x ^= 99;
        }
        try
        {
            return alias.ReadByte();
        }
        catch (ObjectDisposedException)
        {
            return x ^ stream.ToArray()[0];
        }
    }

    public static int DisposeOnReturn(int x)
    {
        var memory = new MemoryStream();
        using (memory)
        {
            memory.WriteByte((byte)x);
            if (x < 0) return (int)memory.Position;
        }
        memory.Dispose();
        return memory.CanWrite ? -2 : memory.ToArray()[0];
    }

    public static int ConditionalAssignment(int x)
    {
        using var s = new MemoryStream();
        Stream alias = x < 0 ? null : s;
        alias?.Position = x & 127;
        return (int)s.Position;
    }
}

