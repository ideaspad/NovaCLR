using System;
using System.IO;

public static class FdView32Cases
{
    public static int RedirectRead(int x)
    {
        var before = Console.In;
        var input = new StringReader(x < 0 ? "ab\r\ncd\nef" : "x123\ryz\nw");
        Console.SetIn(input);
        try
        {
            int prefix = Console.Read();
            string first = Console.ReadLine();
            string second = Console.In.ReadLine();
            return prefix + first.Length * 5 + second.Length * 7 + Console.Read() + Console.In.ReadToEnd().Length;
        }
        finally { Console.SetIn(before); }
    }

    public static int RedirectError(int x)
    {
        var before = Console.Error;
        var error = new StringWriter();
        error.NewLine = "\n";
        Console.SetError(error);
        try
        {
            Console.Error.Write("!");
            Console.Error.WriteLine(x);
            return error.ToString().Length + error.ToString()[1];
        }
        finally { Console.SetError(before); }
    }

    public static int RedirectIntegers(int x)
    {
        var before = Console.Out;
        var output = new StringWriter();
        output.NewLine = "\n";
        Console.SetOut(output);
        try
        {
            Console.Write(x);
            Console.Write((uint)x);
            Console.Write((long)x);
            Console.Write((ulong)x);
            Console.WriteLine(x);
            Console.WriteLine((uint)x);
            Console.WriteLine((long)x);
            Console.WriteLine((ulong)x);
            string s = output.ToString();
            int hash = 17;
            for (int i = 0; i < s.Length; i++) hash = unchecked(hash * 31 + s[i]);
            return hash;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectPrimitive(int x)
    {
        var before = Console.Out;
        var output = new StringWriter();
        output.NewLine = "|";
        Console.SetOut(output);
        try
        {
            Console.Write(x < 0);
            Console.Write((float)(x & 255) + 0.5f);
            Console.Write((double)(x & 127) + 0.25);
            Console.Write((decimal)x);
            Console.WriteLine(x != 0);
            Console.WriteLine((float)(x & 127) + 0.5f);
            Console.WriteLine((double)(x & 255) + 0.25);
            Console.WriteLine((decimal)x);
            string s = output.ToString();
            int hash = 17;
            for (int i = 0; i < s.Length; i++) hash = unchecked(hash * 31 + s[i]);
            return hash;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectChars(int x)
    {
        var before = Console.Out;
        var output = new StringWriter();
        output.NewLine = "\n";
        var letters = new char[] {'x', (char)('a' + (x & 15)), 'z'};
        Console.SetOut(output);
        try
        {
            Console.Write("abc");
            Console.Write(letters[1]);
            Console.Write(letters);
            Console.Write(letters, 1, 2);
            Console.Write("xyz".AsSpan(0, 2));
            Console.WriteLine("123");
            Console.WriteLine(letters[2]);
            Console.WriteLine(letters);
            Console.WriteLine(letters, 0, 2);
            Console.WriteLine("xyz".AsSpan(1));
            Console.WriteLine();
            string s = output.ToString();
            int hash = 17;
            for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
            return hash;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectFormat(int x)
    {
        var before = Console.Out;
        var output = new StringWriter();
        output.NewLine = "\n";
        Console.SetOut(output);
        try
        {
            Console.Write((object)x);
            Console.Write("[{0}]", x);
            Console.Write("{1}:{0}", x, 5);
            Console.Write("{1}_{2}_{0}", x, 5, "q");
            Console.WriteLine((object)x);
            Console.WriteLine("[{0}]", x);
            Console.WriteLine("{1}:{0}", x, 5);
            Console.WriteLine("{1}_{2}_{0}", x, 5, "q");
            string s = output.ToString();
            int hash = 17;
            for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
            return hash;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectArray(int x)
    {
        var before = Console.Out;
        var output = new StringWriter();
        output.NewLine = "\n";
        var values = new object[] {x, 7, "u", 5};
        Console.SetOut(output);
        try
        {
            Console.Write("{2}{1}:{0}{3}", values);
            Console.WriteLine("{3}{1}:{0}{2}", values);
            Console.Write("{1}:{0}", (ReadOnlySpan<object>)values);
            Console.WriteLine("{0}:{1}", (ReadOnlySpan<object>)values);
            return output.ToString().Length;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectNested(int x)
    {
        var before = Console.Out;
        var first = new StringWriter();
        var second = new StringWriter();
        Console.SetOut(first);
        try
        {
            Console.Write(x);
            var saved = Console.Out;
            Console.SetOut(second);
            Console.Write(123);
            saved.Write('!');
            Console.SetOut(saved);
            Console.Write('a');
            return first.ToString().Length * 5 + second.ToString().Length;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectStream(int x)
    {
        var before = Console.Out;
        var memory = new MemoryStream();
        var output = new StreamWriter(memory);
        output.NewLine = "\n";
        Console.SetOut(output);
        try
        {
            Console.Write("val:");
            Console.WriteLine(x);
            Console.Out.Flush();
            var bytes = memory.ToArray();
            int hash = 17;
            for (int i = 0; i < bytes.Length; i++) hash = unchecked(hash * 31 + bytes[i]);
            return hash;
        }
        finally { Console.SetOut(before); }
    }

    public static int RedirectStreamInput(int x)
    {
        var before = Console.In;
        var memory = new MemoryStream(new byte[] { (byte)(65 + (x & 15)), 66, 13, 10, 67 });
        var input = new StreamReader(memory);
        Console.SetIn(input);
        try
        {
            int first = Console.In.Peek();
            var line = Console.ReadLine();
            return first + line[1] * 19 + Console.Read() * 5 + Console.Read();
        }
        finally { Console.SetIn(before); }
    }

    public static int RedirectNullInput(int x)
    {
        var before = Console.In;
        try
        {
            Console.SetIn(null);
            return 0;
        }
        catch (ArgumentNullException e) { return e.ParamName.Length + x; }
        finally { Console.SetIn(before); }
    }

    public static int RedirectNullOutput(int x)
    {
        var before = Console.Out;
        try
        {
            Console.SetOut(null);
            return 0;
        }
        catch (ArgumentNullException e) { return e.ParamName.Length + x; }
        finally { Console.SetOut(before); }
    }

    public static int RedirectNullError(int x)
    {
        var before = Console.Error;
        try
        {
            Console.SetError(null);
            return 0;
        }
        catch (ArgumentNullException e) { return e.ParamName.Length + x; }
        finally { Console.SetError(before); }
    }

    public static int RedirectBadSlice(int x)
    {
        var before = Console.Out;
        var output = new StringWriter();
        Console.SetOut(output);
        try
        {
            Console.Write(new char[] {'a','b'}, x, 1);
            return output.ToString()[0];
        }
        catch (ArgumentOutOfRangeException) { return 31; }
        catch (ArgumentException) { return 37; }
        finally { Console.SetOut(before); }
    }
}
