using System;
using System.IO;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static class StreamCopyExtensions
{
    extension(Stream stream)
    {
        public int FirstWord
        {
            get
            {
                var bytes = new byte[4];
                stream.ReadExactly(bytes.AsSpan(1, 2));
                return bytes[1] | (bytes[2] << 8);
            }
        }
    }
}

public static class CrossLanguageCases
{
    public static int WrappedPosition(int x)
    {
        using var source = new MemoryStream(new byte[] { 9, (byte)x, 7 });
        using var wrapper = Stream.Synchronized(source);
        Stream selected = x < 0 ? null : wrapper;
        selected?.Position = 1;
        var word = wrapper.FirstWord;
        return word ^ (int)source.Position;
    }

    public static int PartialReadOnExit(int x)
    {
        var source = new MemoryStream(new byte[] { (byte)x });
        try
        {
            using (source)
            {
                return source.FirstWord;
            }
        }
        catch (EndOfStreamException)
        {
            return source.CanRead ? -1 : source.ToArray()[0];
        }
    }

    public static int CopyAcrossCollection(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(CrossLanguageCases), 2);
        using var stream = new MemoryStream();
        byte[] data = { 4, (byte)x, (byte)~x, 7 };
        stream.Write(data.AsSpan(1, 2));
        Marshal.Copy(stream.ToArray(), 0, p, 2);
        GC.Collect();
        Marshal.Copy(p, data, 2, 2);
        return (data[2] << 8) | data[3];
    }
}
