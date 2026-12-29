using System;
using System.IO;
using System.Formats.Tar;

public static class Gzip32Cases
{
    public static int TarMetadata(int x)
    {
        var e = new UstarTarEntry(TarEntryType.RegularFile, "doc");
        e.Uid = x;
        e.Gid = x >> 2;
        e.Mode = (UnixFileMode)(x & 4095);
        e.Name = "a/b";
        e.GroupName = "team";
        e.UserName = "owner";
        e.ModificationTime = DateTimeOffset.FromUnixTimeSeconds(x & 12345);
        return e.Uid ^ e.Gid ^ (int)e.Mode ^ e.Name.Length ^ e.ToString().Length ^
            e.GroupName.Length ^ e.UserName.Length ^ (int)e.ModificationTime.ToUnixTimeSeconds() ^
            (int)e.DataOffset ^ e.Checksum ^ (int)e.Format ^ (int)e.EntryType;
    }

    public static int TarDevice(int x)
    {
        var e = new GnuTarEntry(TarEntryType.CharacterDevice, "dev");
        e.DeviceMajor = x & 255;
        e.DeviceMinor = (x >> 1) & 127;
        e.AccessTime = DateTimeOffset.FromUnixTimeSeconds(x & 4096);
        e.ChangeTime = DateTimeOffset.FromUnixTimeSeconds(x & 512);
        return e.DeviceMajor * 19 + e.DeviceMinor + (int)e.AccessTime.ToUnixTimeSeconds() +
            (int)e.ChangeTime.ToUnixTimeSeconds() + (int)e.Mode;
    }

    public static int TarLink(int x)
    {
        var v = new V7TarEntry(TarEntryType.SymbolicLink, "link");
        v.LinkName = x > 0 ? "abc" : "d";
        var u = new UstarTarEntry(v);
        var p = new PaxTarEntry(u);
        var g = new GnuTarEntry(p);
        var other = new V7TarEntry(g);
        return other.LinkName.Length + (int)other.EntryType * 31 + (int)p.Format * 37 + (int)other.Mode;
    }

    public static int TarEntryConversion(int x)
    {
        var v = new V7TarEntry(TarEntryType.V7RegularFile, "v");
        var m = new MemoryStream();
        m.WriteByte((byte)x);
        m.Position = 0;
        v.DataStream = m;
        var p = new PaxTarEntry(v);
        var g = new GnuTarEntry(p);
        var other = new V7TarEntry(g);
        return (int)p.EntryType * 11 + (int)other.EntryType + (int)g.Length + other.DataStream.ReadByte();
    }

    public static int TarUstarBytes(int x)
    {
        var e = new UstarTarEntry(TarEntryType.RegularFile, "doc");
        e.Uid = 10;
        e.Gid = 15;
        e.UserName = "user";
        e.GroupName = "team";
        e.ModificationTime = DateTimeOffset.FromUnixTimeSeconds(123456789);
        e.DataStream = new MemoryStream(new byte[] {21, (byte)x, 23});
        var m = new MemoryStream();
        var w = new TarWriter(m, TarEntryFormat.Ustar, true);
        w.WriteEntry(e);
        w.Dispose();
        var bytes = m.ToArray();
        int hash = 17;
        for (int i = 0; i < bytes.Length; ++i) hash = unchecked(hash * 31 + bytes[i]);
        return hash ^ e.Checksum ^ (int)e.DataOffset ^ (int)e.DataStream.Position;
    }

    public static int TarRead(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m, true);
        var file = new V7TarEntry(TarEntryType.V7RegularFile, "file");
        file.DataStream = new MemoryStream(new byte[] { (byte)x, 7 });
        w.WriteEntry(file);
        w.WriteEntry(new V7TarEntry(TarEntryType.Directory, "dir"));
        w.Dispose();
        m.Position = 0;
        var r = new TarReader(m, true);
        var a = r.GetNextEntry(true);
        var b = r.GetNextEntry(true);
        int result = a.DataStream.ReadByte() + (int)a.Length * 7 + (int)a.Format * 11 +
            (int)b.Mode * 13 + (int)b.DataOffset + (r.GetNextEntry() == null ? 101 : 0);
        r.Dispose();
        return result + (int)m.Position + (int)w.Format;
    }

    public static int TarClose(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m);
        w.DisposeAsync().GetAwaiter().GetResult();
        var data = new MemoryStream();
        var r = new TarReader(data, false);
        r.DisposeAsync().GetAwaiter().GetResult();
        return (m.CanRead ? 1 : 5) + (data.CanRead ? 2 : 9) + x;
    }

    public static int TarAsync(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m, true);
        var e = new GnuTarEntry(TarEntryType.Directory, "dir");
        w.WriteEntryAsync(e).GetAwaiter().GetResult();
        w.DisposeAsync().GetAwaiter().GetResult();
        m.Position = 0;
        var r = new TarReader(m, false);
        var f = r.GetNextEntry(true);
        r.Dispose();
        return (int)f.EntryType + (int)f.Mode * 7 + (int)f.Format * 9 + x;
    }

    public static int TarSharedData(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m, true);
        var file = new UstarTarEntry(TarEntryType.RegularFile, "doc");
        var input = new MemoryStream(new byte[] {4, (byte)x, 23, 1});
        input.Position = 1;
        file.DataStream = input;
        w.WriteEntry(file);
        w.WriteEntry(new UstarTarEntry(TarEntryType.Directory, "root/"));
        w.Dispose();
        m.Position = 0;
        var reader = new TarReader(m, true);
        var first = reader.GetNextEntry();
        var data = first.DataStream;
        int result = (int)first.Length + (data.CanWrite ? 1000 : 0) + (int)m.Position;
        result = result * 3 + data.ReadByte() * 7 + (int)m.Position;
        var second = reader.GetNextEntry();
        result = result * 3 + (int)second.EntryType * 9 + (int)m.Position;
        result = result * 3 + data.ReadByte() * 11 + (int)m.Position;
        data.Position = 0;
        var bytes = new byte[3];
        int n = data.Read(bytes, 0, 3);
        reader.Dispose();
        return result * 3 + n + bytes[0] + bytes[1] + bytes[2] + (int)m.Position;
    }

    public static int TarPaxRoundtrip(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m, true);
        var file = new PaxTarEntry(TarEntryType.RegularFile, "alpha/你好.txt");
        file.ModificationTime = DateTimeOffset.FromUnixTimeMilliseconds((x & 255) + 12345678);
        file.DataStream = new MemoryStream(new byte[] {9, 8, (byte)x});
        w.WriteEntry(file);
        w.Dispose();
        m.Position = 0;
        var reader = new TarReader(m, true);
        var e = reader.GetNextEntry(true);
        reader.Dispose();
        return (int)e.Format + e.Name.Length * 11 + (int)e.DataOffset * 7 + (int)e.Length * 5 +
            (int)e.ModificationTime.ToUnixTimeMilliseconds() + e.DataStream.ReadByte();
    }

    public static int TarGnuBytes(int x)
    {
        var e = new GnuTarEntry(TarEntryType.RegularFile, "doc");
        e.Uid = 10;
        e.Gid = 15;
        e.UserName = "user";
        e.GroupName = "team";
        e.ModificationTime = DateTimeOffset.FromUnixTimeSeconds(123456789);
        e.AccessTime = e.ModificationTime;
        e.ChangeTime = e.ModificationTime;
        e.DataStream = new MemoryStream(new byte[] {21, (byte)x, 23});
        var m = new MemoryStream();
        var w = new TarWriter(m, TarEntryFormat.Gnu, true);
        w.WriteEntry(e);
        w.Dispose();
        var bytes = m.ToArray();
        int hash = 17;
        for (int i = 0; i < bytes.Length; ++i) hash = unchecked(hash * 31 + bytes[i]);
        return hash ^ e.Checksum ^ (int)e.DataOffset ^ (int)e.DataStream.Position;
    }

    public static int TarWrongType(int x)
    {
        try
        {
            var e = new V7TarEntry(TarEntryType.RegularFile, "x");
            return (int)e.Mode;
        }
        catch (ArgumentException) { return 19 + x; }
    }

    public static int TarDeviceGuard(int x)
    {
        try
        {
            var e = new UstarTarEntry(TarEntryType.Directory, "dir");
            e.DeviceMajor = x;
            return 1;
        }
        catch (InvalidOperationException) { return 47 + x; }
    }

    public static int TarModeGuard(int x)
    {
        try
        {
            var e = new UstarTarEntry(TarEntryType.Directory, "dir");
            e.Mode = (UnixFileMode)x;
            return (int)e.Mode;
        }
        catch (ArgumentOutOfRangeException) { return 29 + x; }
    }

    public static int TarUsing(int x)
    {
        var m = new MemoryStream();
        using (var w = new TarWriter(m, true))
        {
            var e = new UstarTarEntry(TarEntryType.HardLink, "shortcut");
            e.LinkName = x > 0 ? "alpha/file" : "beta";
            w.WriteEntry(e);
        }
        m.Position = 0;
        using var reader = new TarReader(m, false);
        var item = reader.GetNextEntry();
        return (int)item.EntryType + item.Name.Length * 7 + item.LinkName.Length * 11 + (int)m.Length;
    }

    public static int TarEmpty(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m, true);
        w.Dispose();
        w.Dispose();
        var r = new TarReader(m, true);
        var e = r.GetNextEntry();
        r.Dispose();
        return (e == null ? 123 : 456) + (int)m.Length + x;
    }

    public static int TarShortRecord(int x)
    {
        var data = new MemoryStream(new byte[] { (byte)x, 9, 1 });
        var r = new TarReader(data, true);
        try
        {
            var e = r.GetNextEntry();
            return e == null ? 0 : 1;
        }
        catch (EndOfStreamException) { return 3 + x; }
    }

    public static int TarV7Bytes(int x)
    {
        var e = new V7TarEntry(TarEntryType.V7RegularFile, "doc");
        e.Uid = 10;
        e.Gid = 15;
        e.ModificationTime = DateTimeOffset.FromUnixTimeSeconds(123456789);
        e.DataStream = new MemoryStream(new byte[] {21, (byte)x, 23});
        var m = new MemoryStream();
        using (var w = new TarWriter(m, TarEntryFormat.V7, true)) w.WriteEntry(e);
        var bytes = m.ToArray();
        int hash = 17;
        for (int i = 0; i < bytes.Length; ++i) hash = unchecked(hash * 31 + bytes[i]);
        return hash ^ e.Checksum ^ (int)e.DataOffset ^ (int)e.DataStream.Position;
    }

    public static int TarLongPrefix(int x)
    {
        var e = new UstarTarEntry(TarEntryType.RegularFile,
            "parent/abcdefghijklmnopqrstuvwxyabcdefghijklmnopqrstuvwxyabcdefghijklmnopqrstuvwxyabcdefghijklmnopqrstuvwxy");
        e.ModificationTime = DateTimeOffset.FromUnixTimeSeconds(123456789);
        using var m = new MemoryStream();
        using (var w = new TarWriter(m, TarEntryFormat.Ustar, true)) w.WriteEntry(e);
        m.Position = 0;
        using var reader = new TarReader(m, true);
        var item = reader.GetNextEntry();
        return item.Name.Length * 13 + item.Name[6] + item.Checksum + x;
    }

    public static int TarClosedWriter(int x)
    {
        var m = new MemoryStream();
        var w = new TarWriter(m, true);
        w.Dispose();
        try
        {
            w.WriteEntry(new UstarTarEntry(TarEntryType.Directory, "d"));
            return (int)m.Position;
        }
        catch (ObjectDisposedException) { return x + 43; }
    }
}
