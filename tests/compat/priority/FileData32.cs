using System;
using System.IO;
using System.Text;
using Microsoft.VisualBasic.FileIO;

public static class FileData32Cases
{
    public static int CsvRows(int x)
    {
        var f = new TextFieldParser(new StringReader("  # head\n\n hello , \"a,b\",,\"he\"\"re\"\r\nnext,z, \n"));
        f.CommentTokens = new[] { "#" };
        f.SetDelimiters(",");
        int n = f.PeekChars(3)!.Length + (int)f.LineNumber + f.CommentTokens[0].Length;
        var row = f.ReadFields()!;
        n += row.Length + row[0].Length + row[1].Length + row[2].Length + row[3].Length;
        n += (int)f.LineNumber * 20 + f.ReadFields()![2].Length;
        return n + (f.EndOfData ? 7 : 0) + (int)f.LineNumber + (f.ReadFields() == null ? 3 : 0) + (x & 1);
    }

    public static int MultiLine(int x)
    {
        var f = new TextFieldParser(new StringReader("\"row\r\nwrap\"||field|x\r\nlast"));
        f.Delimiters = new[] { "||", "|" };
        var row = f.ReadFields()!;
        int n = row[0].Length + row[1].Length + row[2].Length + f.Delimiters[0].Length;
        n += (int)f.LineNumber + f.ReadLine()!.Length;
        f.Dispose();
        return n + (f.EndOfData ? 16 : 0) + (x & 1);
    }

    public static int NoQuote(int x)
    {
        var f = new TextFieldParser(new StringReader(" \"a,b\" , x\n raw row \nnext\n"));
        f.SetDelimiters(",");
        int n = (f.TrimWhiteSpace ? 1 : 0) + (f.HasFieldsEnclosedInQuotes ? 2 : 0);
        f.TrimWhiteSpace = false;
        f.HasFieldsEnclosedInQuotes = false;
        var a = f.ReadFields()!;
        n += a.Length + a[0].Length + a[1].Length + a[2].Length;
        n += f.ReadLine()!.Length + f.ReadToEnd()!.Length + (int)f.LineNumber;
        f.Close();
        return n + (x & 3);
    }

    public static int FixedRows(int x)
    {
        var f = new TextFieldParser(new StringReader(" a  bc   def\nsecond line\n"));
        f.TextFieldType = FieldType.FixedWidth;
        int[] sizes = new[] { 3, 4, -1 };
        f.SetFieldWidths(sizes);
        GC.Collect();
        var row = f.ReadFields()!;
        int n = row[0].Length + row[1].Length + row[2].Length + (int)f.TextFieldType + f.FieldWidths![1];
        f.FieldWidths = new[] { 6, 0 };
        var tail = f.ReadFields()!;
        return n + tail[0].Length + tail[1].Length + (x & 1);
    }

    public static int Malformed(int x)
    {
        var f = new TextFieldParser(new StringReader("\n\"a\"z,b\nagain,ok\n"));
        f.SetDelimiters(",");
        int n = (int)f.ErrorLineNumber + f.ErrorLine.Length;
        try { f.ReadFields(); }
        catch (MalformedLineException) { n += (int)f.ErrorLineNumber * 2 + f.ErrorLine.Length; }
        n += f.ReadFields()![0].Length;
        var g = new TextFieldParser(new StringReader("12"));
        g.SetFieldWidths(2, 1);
        g.TextFieldType = FieldType.FixedWidth;
        try { g.ReadFields(); }
        catch (MalformedLineException) { n += 16 + g.ErrorLine.Length; }
        return n + (x & 1);
    }

    public static int ConfigurationErrors(int x)
    {
        var f = new TextFieldParser(new StringReader("abc"));
        int n = 0;
        try { f.ReadFields(); }
        catch (ArgumentException) { n++; }
        try { f.SetDelimiters(""); }
        catch (ArgumentException) { n += 2; }
        try { f.PeekChars(-1); }
        catch (ArgumentException) { n += 4; }
        try { f.SetFieldWidths(-1, 3); }
        catch (ArgumentException) { n += 8; }
        try { f.CommentTokens = new[] { "a b" }; }
        catch (ArgumentException) { n += 16; }
        return n + (x & 1);
    }

    public static int ByteInputs(int x)
    {
        var first = new MemoryStream(Encoding.UTF8.GetBytes("a,é"));
        var a = new TextFieldParser(first);
        a.SetDelimiters(",");
        int n = a.ReadFields()![1].Length;
        a.Close();
        var b = new TextFieldParser(new MemoryStream(Encoding.Unicode.GetBytes("first")), Encoding.Unicode);
        var c = new TextFieldParser(new MemoryStream(Encoding.ASCII.GetBytes("other")), Encoding.ASCII, false);
        byte[] data = new byte[6];
        data[0] = 255;
        data[1] = 254;
        data[2] = 65;
        data[4] = (byte)(66 + (x & 1));
        var last = new MemoryStream(data);
        var d = new TextFieldParser(last, Encoding.UTF8, true, true);
        n += b.ReadToEnd()!.Length + c.ReadLine()!.Length + d.ReadLine()!.Length;
        d.Dispose();
        return n + (first.CanRead ? 1 : 2) + (last.CanRead ? 4 : 8) + (x & 1);
    }

    public static int StaticByteInput(int x)
    {
        var stream = new MemoryStream(new byte[] { 255, 254, 65, 0, 66, 0 });
        var parser = new TextFieldParser(stream, Encoding.UTF8, true, true);
        string value = parser.ReadLine()!;
        parser.Dispose();
        return value[0] + value[1] + value.Length + (stream.CanRead ? 4 : 8) + (x & 1);
    }

    public static int WidthAliases(int x)
    {
        var parser = new TextFieldParser(new StringReader("abcdef\n123456"));
        parser.TextFieldType = FieldType.FixedWidth;
        var widths = new int[] { 3, -1 };
        parser.FieldWidths = widths;
        widths[0] = 2;
        int n = parser.ReadFields()![0].Length;
        parser.FieldWidths![0] = 5;
        return n * 10 + parser.ReadFields()![1].Length + widths[0] + (x & 1);
    }
}
