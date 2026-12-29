using System;
using System.IO;
using System.IO.Pipelines;

public static class PipeData32Cases
{
    public static int PipeSettings(int x)
    {
        var config = new PipeOptions(null, PipeScheduler.Inline, PipeScheduler.ThreadPool, 256, 96, 64, false);
        int n = config.MinimumSegmentSize + (int)config.PauseWriterThreshold + (int)config.ResumeWriterThreshold;
        n += (config.UseSynchronizationContext ? 1 : 2) + (config.ReaderScheduler == PipeScheduler.Inline ? 4 : 8);
        n += config.WriterScheduler == PipeScheduler.ThreadPool ? 16 : 32;
        return n + PipeOptions.Default.MinimumSegmentSize + (config.Pool == PipeOptions.Default.Pool ? 64 : 128) +
               (x & 1);
    }

    public static int StreamOptions(int x)
    {
        var reader = new StreamPipeReaderOptions(null, 64, 12, true);
        var other = new StreamPipeReaderOptions(null, 73, 15, false, true);
        var writer = new StreamPipeWriterOptions(null, 512, true);
        return reader.BufferSize + reader.MinimumReadSize + writer.MinimumBufferSize + (reader.LeaveOpen ? 1 : 0) +
               (writer.LeaveOpen ? 2 : 0) + (other.UseZeroByteReads ? 4 : 0) + (reader.Pool == writer.Pool ? 8 : 0) +
               (other.BufferSize == 73 ? 16 : 0) + (x & 1);
    }

    public static int PipeRanges(int x)
    {
        int n = 0;
        try { new PipeOptions(pauseWriterThreshold: 128); }
        catch (ArgumentOutOfRangeException) { n++; }
        try { new PipeOptions(pauseWriterThreshold: -2); }
        catch (ArgumentOutOfRangeException) { n += 2; }
        try { new StreamPipeReaderOptions(bufferSize: 0); }
        catch (ArgumentOutOfRangeException) { n += 4; }
        try { new StreamPipeWriterOptions(minimumBufferSize: 0); }
        catch (ArgumentOutOfRangeException) { n += 8; }
        return n + (int)new PipeOptions(resumeWriterThreshold: 0).ResumeWriterThreshold + (x & 3);
    }

    public static int PairedPipe(int x)
    {
        var pipe = new Pipe();
        var other = new Pipe(new PipeOptions());
        int n = 0;
        try { pipe.Reset(); }
        catch (InvalidOperationException) { n++; }
        var w = pipe.Writer;
        var r = pipe.Reader;
        w.GetSpan(4)[1] = (byte)x;
        w.Advance(4);
        n += (w.CanGetUnflushedBytes ? 2 : 0) + (int)w.UnflushedBytes;
        w.Complete();
        try { pipe.Reset(); }
        catch (InvalidOperationException) { n += 8; }
        r.Complete();
        pipe.Reset();
        return n + (w == pipe.Writer ? 16 : 0) + (r == pipe.Reader ? 32 : 0) +
               (other.Reader == pipe.Reader ? 0 : 64) + (int)w.UnflushedBytes;
    }

    public static int StreamPipe(int x)
    {
        var stream = new MemoryStream();
        var writer = PipeWriter.Create(stream, new StreamPipeWriterOptions(leaveOpen: true));
        var data = writer.GetMemory(2);
        data.Span[0] = 67;
        data.Span[1] = (byte)x;
        writer.Advance(2);
        int n = (int)writer.UnflushedBytes;
        writer.Complete();
        stream.Position = 0;
        n += stream.ReadByte() + stream.ReadByte();
        var reader = PipeReader.Create(stream);
        reader.Complete();
        return n + (stream.CanRead ? 1 : 4);
    }


    public static int WriterBounds(int x)
    {
        var pair = new Pipe();
        var writer = pair.Writer;
        int n = 0;
        try { writer.Advance(1); }
        catch (ArgumentOutOfRangeException) { n++; }
        try { writer.GetSpan(-1); }
        catch (ArgumentOutOfRangeException) { n += 2; }
        writer.GetSpan(2)[0] = 0x76;
        writer.Advance(1);
        n += (int)writer.UnflushedBytes;
        writer.Complete();
        try { writer.GetMemory(2); }
        catch (InvalidOperationException) { n += 8; }
        return n + (int)writer.UnflushedBytes + (x & 3);
    }

    public static int StreamSegments(int x)
    {
        var stream = new MemoryStream();
        var config = new StreamPipeWriterOptions(minimumBufferSize: 16, leaveOpen: true);
        var writer = PipeWriter.Create(stream, config);
        var first = writer.GetSpan(1);
        first[0] = 65;
        writer.Advance(1);
        var second = writer.GetSpan(1024);
        second[0] = (byte)x;
        writer.Advance(1);
        int n = (int)writer.UnflushedBytes + (int)stream.Length;
        writer.Complete();
        stream.Position = 0;
        n += stream.ReadByte() + stream.ReadByte();
        var reader = PipeReader.Create(stream, new StreamPipeReaderOptions(leaveOpen: true));
        reader.Complete();
        return n + (stream.CanRead ? 7 : 0);
    }

}
