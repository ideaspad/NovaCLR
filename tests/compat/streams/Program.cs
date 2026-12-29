using System;
using System.Globalization;
using System.IO;
using System.Linq;

static class Program
{
    static MemoryStream stream = new();
    static MemoryStream peer;
    static byte[] external = new byte[32];
    static byte[] scratch = new byte[16];

    static string Apply(string[] parts)
    {
        int N(int i) => int.Parse(parts[i]);
        long L(int i) => long.Parse(parts[i]);
        MemoryStream Destination() => N(1) switch
        {
            0 => null, 1 => peer, 2 => stream, _ => throw new FormatException()
        };
        switch (parts[0])
        {
            case "reset":
                stream.Dispose();
                peer?.Dispose();
                peer = null;
                stream = new MemoryStream();
                external = Enumerable.Range(1, 32).Select(i => (byte)i).ToArray();
                scratch = Enumerable.Range(129, 16).Select(i => (byte)i).ToArray();
                break;
            case "grow": stream = new MemoryStream(N(1)); break;
            case "fixed": stream = new MemoryStream(external, N(1), N(2), N(3) != 0, N(4) != 0); break;
            case "null": stream = new MemoryStream(null, N(1), N(2), true, false); break;
            case "position": stream.Position = L(1); break;
            case "size": stream.SetLength(L(1)); break;
            case "capacity": stream.Capacity = N(1); break;
            case "seek": return stream.Seek(L(1), (SeekOrigin)N(2)).ToString();
            case "getpos": return stream.Position.ToString();
            case "getsize": return stream.Length.ToString();
            case "getcap": return stream.Capacity.ToString();
            case "byte": stream.WriteByte((byte)N(1)); break;
            case "next": return stream.ReadByte().ToString();
            case "read": return stream.Read(scratch, N(1), N(2)).ToString();
            case "read-null": return stream.Read(null, N(1), N(2)).ToString();
            case "read-own": return stream.Read(external, N(1), N(2)).ToString();
            case "exact": stream.ReadExactly(scratch, N(1), N(2)); break;
            case "exact-own": stream.ReadExactly(external, N(1), N(2)); break;
            case "exact-null": stream.ReadExactly(null, N(1), N(2)); break;
            case "minimum":
            case "minimum-own":
                byte[] array = parts[0] == "minimum" ? scratch : external;
                return stream.ReadAtLeast(array.AsSpan(N(1), N(2)), N(3), N(4) != 0).ToString();
            case "write": stream.Write(scratch, N(1), N(2)); break;
            case "write-null": stream.Write(null, N(1), N(2)); break;
            case "write-own": stream.Write(external, N(1), N(2)); break;
            case "split": peer = stream; stream = new MemoryStream(); break;
            case "swap": (stream, peer) = (peer, stream); break;
            case "copy": stream.CopyTo(Destination(), N(2)); break;
            case "copy-default": stream.CopyTo(Destination()); break;
            case "transfer": stream.WriteTo(Destination()); break;
            case "buffer": return Convert.ToHexString(stream.GetBuffer());
            case "segment":
                return stream.TryGetBuffer(out var view) ? $"{view.Offset},{view.Count}" : "hidden";
            case "flush": stream.Flush(); break;
            case "close": stream.Close(); break;
            default: throw new FormatException();
        }
        return "ok";
    }

    static string Snapshot(MemoryStream item)
    {
        string state = item.CanSeek ? $"{item.Position},{item.Length},{item.Capacity}" : "-";
        return $"{(item.CanRead ? 1 : 0)}{(item.CanSeek ? 1 : 0)}{(item.CanWrite ? 1 : 0)}|{state}|{Convert.ToHexString(item.ToArray())}";
    }

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        string line;
        while ((line = Console.ReadLine()) != null)
        {
            string value;
            try { value = Apply(line.Split(' ')); }
            catch (Exception ex) when (ex is ArgumentException or IOException or
                NotSupportedException or ObjectDisposedException or UnauthorizedAccessException
                or IndexOutOfRangeException)
            {
                value = ex.GetType().Name + ":" + (ex as ArgumentException)?.ParamName;
            }
            string other = peer == null ? "" : "|" + Snapshot(peer);
            Console.WriteLine($"{value}|{Snapshot(stream)}|{Convert.ToHexString(external)}|{Convert.ToHexString(scratch)}{other}");
        }
        stream.Dispose();
        peer?.Dispose();
    }
}
