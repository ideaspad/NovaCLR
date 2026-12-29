using System.IO.Compression;
using System.Runtime.CompilerServices;

public static partial class Retention
{
    private const int Raw = 0, GZip = 1, ZLib = 2, Buffered = 3;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream CreateStream(int format, bool leaveOpen)
    {
        if (format == Raw)
            return new DeflateStream(Open("Raw.bin"), CompressionMode.Decompress, leaveOpen);
        if (format == GZip)
            return new GZipStream(Open("GZip.bin"), CompressionMode.Decompress, leaveOpen);
        if (format == ZLib)
            return new ZLibStream(Open("ZLib.bin"), CompressionMode.Decompress, leaveOpen);
        return new BufferedStream(Open("Neutral.bin"));
    }

    // Only the outermost wrapper reaches the collection site.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Stream Wrap(int format, bool synchronized, bool leaveOpen)
    {
        var stream = CreateStream(format, leaveOpen);
        return synchronized ? Stream.Synchronized(stream) : stream;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveWrapper(int before, int format, bool synchronized, bool leaveOpen)
    {
        var stream = Wrap(format, synchronized, leaveOpen);
        int flags = Collect() == before + 1 ? 1 : 0;
        if (stream.ReadByte() == 'O' && (format == Buffered || stream.ReadByte() == 'x')) flags |= 2;
        stream.Close();
        if (Collect() == before && !stream.CanRead) flags |= 4;
        return flags;
    }

    private static int Wrapper(int input, int format, bool synchronized, bool leaveOpen)
    {
        int before = Collect();
        return Finish(input, before, ObserveWrapper(before, format, synchronized, leaveOpen));
    }

    public static int Deflate(int input) => Wrapper(input, Raw, false, false);
    public static int DeflateSync(int input) => Wrapper(input, Raw, true, true);
    public static int GZipStreamOnly(int input) => Wrapper(input, GZip, false, true);
    public static int GZipSync(int input) => Wrapper(input, GZip, true, false);
    public static int ZLibStreamOnly(int input) => Wrapper(input, ZLib, false, false);
    public static int ZLibSync(int input) => Wrapper(input, ZLib, true, true);
    public static int BufferedSync(int input) => Wrapper(input, Buffered, true, false);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveAlias(int before)
    {
        var stream = CreateStream(Raw, true);
        var alias = Stream.Synchronized(stream);
        int flags = Collect() == before + 1 ? 1 : 0;
        stream.Close();
        if (Collect() == before && !alias.CanRead) flags |= 2;
        alias.Close();
        if (!stream.CanRead) flags |= 4;
        return flags;
    }

    public static int ClosedAlias(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveAlias(before));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveBaseStream(int before)
    {
        var source = Stream.Synchronized(Open("GZip.bin"));
        var stream = new GZipStream(source, CompressionMode.Decompress, leaveOpen: true);
        stream.Close();
        int flags = Collect() == before + 1 ? 1 : 0;
        if (!stream.CanRead && source.CanRead) flags |= 2;
        if (source.ReadByte() == 0x1f && source.ReadByte() == 0x8b) flags |= 4;
        source.Close();
        return flags;
    }

    public static int LeaveOpen(int input)
    {
        int before = Collect();
        return Finish(input, before, ObserveBaseStream(before));
    }
}
