using System;
using System.IO;
using System.Globalization;
using System.Reflection;
using System.Resources;

public static class StringsExtra32Cases
{
    private static int Mix(int h, int n) => unchecked(h * 31 + n);
    private static string Text(int x) => x == 0 ? "" : x < 0 ? "A\u0000\u03b1\U0001F605" : "ascii\u00e9";

    public static int BinaryFormat(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        byte[] raw = new byte[3];
        raw[0] = 1;
        raw[1] = (byte)x;
        raw[2] = 3;
        writer.AddResource("Null", (string)null);
        writer.AddResource("Byte", raw);
        writer.AddResource("\u00e9", Text(x));
        writer.AddResource("z", x);
        raw[2] = 77;
        writer.Generate();
        int h = (int)output.Position;
        writer.Dispose();
        byte[] bytes = output.ToArray();
        for (int i = 0; i < bytes.Length; ++i) h = Mix(h, bytes[i]);
        return h;
    }

    public static int ResourceStrings(int x)
    {
        MemoryStream output = new MemoryStream();
        IResourceWriter writer = new ResourceWriter(output);
        writer.AddResource("Name", Text(x));
        writer.AddResource("id", x);
        writer.AddResource("bytes", new byte[5]);
        writer.AddResource("null", (string)null);
        writer.Generate();
        output.Position = 0;
        ResourceSet set = new ResourceSet(output);
        int h = (int)set.GetObject("id");
        h = Mix(h, (int)set.GetObject("Id", true));
        if (set.GetString("name") == null) h += 3;
        if (set.GetString("null") == null) h += 7;
        if (set.GetString("name", true) == Text(x)) h += 11;
        if (set.GetObject("other") == null) h += 13;
        try { h += set.GetString("bytes").Length; }
        catch (InvalidOperationException) { h += 17; }
        set.Dispose();
        if (!output.CanRead) h += 19;
        writer.Close();
        try { h += set.GetString("Name").Length; }
        catch (ObjectDisposedException) { h += 23; }
        return h;
    }

    public static int ResourceData(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        byte[] input = new byte[4];
        input[0] = (byte)x;
        writer.AddResourceData("number", "ResourceTypeCode.Int32", input);
        writer.AddResource("word", Text(x));
        writer.AddResource("empty", (byte[])null);
        writer.Close();
        MemoryStream stream = new MemoryStream(output.ToArray());
        ResourceReader reader = new ResourceReader(stream);
        int h = (int)stream.Position;
        reader.GetResourceData("number", out string kind, out byte[] data);
        h = Mix(h, kind == "ResourceTypeCode.Int32" ? 3 : 7);
        h = Mix(h, data[0]);
        reader.GetResourceData("word", out kind, out data);
        h = Mix(h, kind == "ResourceTypeCode.String" ? 11 : 17);
        for (int i = 0; i < data.Length; ++i) h = Mix(h, data[i]);
        reader.GetResourceData("empty", out kind, out data);
        h = Mix(h, kind == "ResourceTypeCode.Null" ? data.Length : 9);
        try { reader.GetResourceData("None", out kind, out data); }
        catch (ArgumentException) { h += 29; }
        ResourceSet set = new ResourceSet(reader);
        h = Mix(h, (int)set.GetObject("number"));
        IResourceReader close = reader;
        close.Close();
        h = Mix(h, set.GetString("word").Length);
        set.Close();
        reader.Dispose();
        return h;
    }

    public static int StreamResource(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        byte[] input = new byte[4];
        input[0] = (byte)x;
        MemoryStream open = new MemoryStream(input);
        MemoryStream other = new MemoryStream(input);
        open.Position = 2;
        writer.AddResource("file", open);
        writer.AddResource("other", other, x < 0);
        writer.Generate();
        int h = (int)open.Position + (other.CanRead ? 3 : 5);
        output.Position = 0;
        ResourceReader reader = new ResourceReader(output);
        reader.GetResourceData("file", out string code, out byte[] raw);
        if (code == "ResourceTypeCode.Stream") h += 11;
        for (int i = 0; i < raw.Length; ++i) h = Mix(h, raw[i]);
        reader.Close();
        try { reader.GetResourceData("other", out code, out raw); }
        catch (InvalidOperationException) { h += 13; }
        return h;
    }

    public static int WriterFailures(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        int h = x;
        writer.AddResource("key", "one");
        try { writer.AddResource("Key", "two"); }
        catch (ArgumentException) { h += 3; }
        try { writer.AddResource(null, "three"); }
        catch (ArgumentNullException) { h += 5; }
        writer.Generate();
        try { writer.AddResource("key", "again"); }
        catch (InvalidOperationException) { h += 7; }
        try { writer.Generate(); }
        catch (InvalidOperationException) { h += 11; }
        try { new ResourceWriter(new MemoryStream(new byte[5], false)); }
        catch (ArgumentException) { h += 13; }
        try { new ResourceReader(new MemoryStream(new byte[4])); }
        catch (ArgumentException) { h += 17; }
        return h;
    }

    public static int ResourceManagerState(int x)
    {
        ResourceManager manager = new ResourceManager(typeof(StringsExtra32Cases));
        int h = manager.BaseName == "StringsExtra32Cases" ? 3 : 7;
        if (manager.IgnoreCase) h = 13;
        manager.IgnoreCase = x < 0;
        if (manager.IgnoreCase) h += 17;
        manager.ReleaseAllResources();
        if (manager.IgnoreCase) h += 19;
        h = Mix(h, ResourceManager.MagicNumber);
        return Mix(h, ResourceManager.HeaderVersionNumber);
    }

    public static int MissingNeutral(int x)
    {
        ResourceManager manager = new ResourceManager("Absent", Assembly.GetExecutingAssembly());
        int h = manager.BaseName.Length;
        if (manager.GetResourceSet(CultureInfo.InvariantCulture, true, false) == null) h += 3;
        try { manager.GetResourceSet(CultureInfo.InvariantCulture, false, true); }
        catch (MissingManifestResourceException) { h += 5; }
        try { h += manager.GetString("x").Length; }
        catch (MissingManifestResourceException) { h += 7; }
        try { h += manager.GetString("y", CultureInfo.InvariantCulture).Length; }
        catch (MissingManifestResourceException) { h += 11; }
        try { h += (int)manager.GetObject("x"); }
        catch (MissingManifestResourceException) { h += 13; }
        try { h += (int)manager.GetObject("x", CultureInfo.InvariantCulture); }
        catch (MissingManifestResourceException) { h += 17; }
        return Mix(h, x);
    }

    public static int ResourceManagerValidation(int x)
    {
        ResourceManager manager = new ResourceManager("Absent", Assembly.GetExecutingAssembly(), null);
        int h = manager.BaseName.Length;
        try { manager.GetString(null); }
        catch (ArgumentNullException) { h += 3; }
        try { manager.GetObject(null, CultureInfo.InvariantCulture); }
        catch (ArgumentNullException) { h += 5; }
        try { manager.GetResourceSet(null, x != 0, false); }
        catch (ArgumentNullException) { h += 7; }
        try { new ResourceManager((Type)null); }
        catch (ArgumentNullException) { h += 11; }
        try { new ResourceManager(null, Assembly.GetExecutingAssembly()); }
        catch (ArgumentNullException) { h += 13; }
        try { new ResourceManager("x", null); }
        catch (ArgumentNullException) { h += 17; }
        return h;
    }

    public static int SynchronizedResource(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        MemoryStream input = new MemoryStream(new byte[7]);
        Stream stream = Stream.Synchronized(input);
        stream.Position = 2;
        writer.AddResource("data", stream, x < 0);
        writer.Generate();
        int h = input.CanRead ? (int)input.Position : 31;
        writer.Close();
        return Mix(h, output.ToArray().Length);
    }

    public static int ResourceUsing(int x)
    {
        MemoryStream output = new MemoryStream();
        using (ResourceWriter writer = new ResourceWriter(output))
        {
            writer.AddResource("name", Text(x));
            writer.AddResource("id", x);
        }
        MemoryStream input = new MemoryStream(output.ToArray());
        int h = 5;
        using (ResourceReader reader = new ResourceReader(input))
        {
            using (ResourceSet resources = new ResourceSet(reader))
            {
                h = Mix(h, resources.GetString("name").Length);
                h = Mix(h, (int)resources.GetObject("ID", true));
            }
        }
        return Mix(h, input.CanRead ? 7 : 13);
    }

    public static int ResourceIdentity(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        writer.AddResource("text", Text(x));
        writer.AddResource("value", x);
        writer.AddResource("array", new byte[7]);
        writer.Generate();
        output.Position = 0;
        ResourceSet set = new ResourceSet(output);
        int h = (string)set.GetObject("text") == Text(x) ? 5 : 11;
        if (set.GetObject("text") == set.GetObject("text")) h += 17;
        object first = set.GetObject("value");
        GC.Collect();
        if (first == set.GetObject("value")) h += 19;
        byte[] bytes = (byte[])set.GetObject("array");
        bytes[3] = (byte)x;
        byte[] again = (byte[])set.GetObject("ARRAY", true);
        if (again == bytes) h += 23;
        return Mix(h, again[3]);
    }

    public static int ResourceByteData(int x)
    {
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        byte[] buffer = new byte[4];
        buffer[2] = 7;
        writer.AddResourceData("id", "ResourceTypeCode.Int32", buffer);
        buffer[1] = (byte)x;
        writer.AddResource("empty", "");
        writer.Generate();
        output.Position = 0;
        ResourceReader reader = new ResourceReader(output);
        reader.GetResourceData("id", out string code, out byte[] data);
        int h = Mix(code.Length, data[1]);
        h = Mix(h, (int)output.Position);
        reader.GetResourceData("empty", out code, out data);
        h = Mix(h, data.Length);
        h = Mix(h, (int)output.Position);
        reader.Close();
        return h;
    }

    public static int ResourceMalformed(int x)
    {
        int h = x;
        try { new ResourceReader(new MemoryStream()); }
        catch (BadImageFormatException) { h += 3; }
        try { new ResourceReader((Stream)null); }
        catch (ArgumentNullException) { h += 5; }
        try { new ResourceWriter((Stream)null); }
        catch (ArgumentNullException) { h += 7; }
        try { new ResourceSet((IResourceReader)null); }
        catch (ArgumentNullException) { h += 11; }
        MemoryStream closed = new MemoryStream();
        closed.Close();
        try { new ResourceReader(closed); }
        catch (ArgumentException) { h += 13; }
        try { new ResourceWriter(closed); }
        catch (ArgumentException) { h += 17; }
        return h;
    }

    public static int LongResourceName(int x)
    {
        string name = new string('\u7879', 71);
        string value = new string('\u03c0', 129);
        MemoryStream output = new MemoryStream();
        ResourceWriter writer = new ResourceWriter(output);
        writer.AddResource(name, value);
        writer.AddResource("ap", x);
        writer.AddResource("g6", "hash collision");
        writer.Generate();
        int h = (int)output.Length;
        byte[] encoded = output.ToArray();
        for (int i = 0; i < encoded.Length; ++i) h = Mix(h, encoded[i]);
        output.Position = 0;
        ResourceSet set = new ResourceSet(output);
        if (set.GetString(name) == value) h += 17;
        return Mix(h, (int)set.GetObject("ap"));
    }
}
