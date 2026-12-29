using System;
using System.Collections.Specialized;
using System.Net;

public static class Headers32Cases
{
    private static int Mix(int value, string s)
    {
        if (s == null) return value ^ 139;
        for (int i = 0; i < s.Length; ++i) value = unchecked(value * 31 + s[i]);
        return value ^ 41;
    }

    private static int List(int value, string[] items)
    {
        if (items == null) return value ^ 727;
        for (int i = 0; i < items.Length; ++i) value = Mix(value, items[i]);
        return value ^ items.Length;
    }

    public static int Names(int x)
    {
        var names = new NameValueCollection(x & 3);
        names.Add(null, null);
        int h = names.HasKeys() ? 1 : 0;
        names.Add("City", x < 0 ? "  hill " : "lake");
        names.Add("city", "port");
        names.Add("CITY", null);
        names.Add("", "empty");
        h = Mix(Mix(h + names.Count, names[1]), names["cIty"]);
        h = Mix(Mix(h, names.Get("CITY")), names.Get(2));
        h = List(List(h, names.GetValues(0)), names.GetValues("City"));
        h = List(List(h, names.GetValues(1)), names.AllKeys);
        return Mix(h + (names.HasKeys() ? 17 : 3), names.GetKey(1));
    }

    public static int Replace(int x)
    {
        var names = new NameValueCollection();
        names.Set("Date", null);
        int h = List(x, names.GetValues(0));
        names.Add("Date", "today");
        h = Mix(h, names[0]);
        names["date"] = x < 0 ? "" : "tomorrow";
        names[null] = "other";
        h = Mix(Mix(h, names[null]), names["DATE"]);
        names.Remove("DATE");
        h = List(h + names.Count, names.AllKeys);
        names.Clear();
        return Mix(h + names.Count, names[null]);
    }

    public static int Merge(int x)
    {
        var names = new NameValueCollection();
        names.Add("A", x < 0 ? "red" : "blue");
        names.Add("a", "green");
        names.Add(null, null);
        var other = new NameValueCollection(names);
        other.Add(other);
        var target = new NameValueCollection(1, other);
        other.Clear();
        target.Add(names);
        names.Remove("a");
        return List(List(x + target.Count, target.AllKeys), target.GetValues(0));
    }

    public static int Views(int x)
    {
        var names = new NameValueCollection();
        var keys = names.Keys;
        names.Add("Left", "one");
        names.Add("Right", x < 0 ? "two" : "three");
        string[] cached = names.AllKeys;
        cached[0] = "edit";
        string[] values = names.GetValues(0);
        values[0] = "changed";
        int h = Mix(List(keys.Count, names.AllKeys), names.Get(0));
        h = Mix(Mix(h, keys.Get(0)), keys[1]);
        names.Remove("LEFT");
        return Mix(List(h + keys.Count, names.AllKeys), keys[0]);
    }

    public static int CapacityFailure(int x)
    {
        try { return new NameValueCollection(-1 - (x & 3)).Count; }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
    }

    public static int MergeFailure(int x)
    {
        var names = new NameValueCollection();
        try
        {
            if (x < 0) return new NameValueCollection((NameValueCollection)null).Count;
            names.Add((NameValueCollection)null);
            return 0;
        }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
    }

    public static int IndexFailure(int x)
    {
        var names = new NameValueCollection();
        try
        {
            if (x < 0) return Mix(x, names.Get(x));
            if (x == 0) return Mix(x, names.GetKey(x));
            return List(x, names.GetValues(x));
        }
        catch (ArgumentOutOfRangeException ex) { return Mix(x, ex.ParamName); }
    }

    public static int Lines(int x)
    {
        var web = new WebHeaderCollection();
        int h = Mix(x, web.ToString());
        web.Add(x < 0 ? "X-Id: one:two" : "X-Id:\t three  ");
        web.Add("x-id", "  next ");
        web.Set("X-Empty", null);
        web.Add("X-Text", "caf\u00e9");
        h = Mix(Mix(h + web.Count, web.GetKey(0)), web.Get("X-ID"));
        h = Mix(List(h, web.AllKeys), web.Get(1));
        h = List(List(h, web.GetValues(0)), web.GetValues("missing"));
        h = Mix(h, web.ToString());
        byte[] bytes = web.ToByteArray();
        for (int i = 0; i < bytes.Length; ++i) h = unchecked(h * 31 + bytes[i]);
        web.Remove("X-Id");
        h = Mix(h, web.ToString());
        web.Clear();
        return h + web.Count;
    }

    public static int Lists(int x)
    {
        var web = new WebHeaderCollection();
        web.Add("Accept", x < 0 ? "a,b,c" : "x, \"a,b\",,");
        web.Add("accept", "d , e");
        web.Add("X-Custom", "a, b");
        int h = List(List(x, web.GetValues(0)), web.GetValues("AcCePt"));
        return List(Mix(h, web["Accept"]), web.GetValues("X-Custom"));
    }

    public static int Virtual(int x)
    {
        var web = new WebHeaderCollection();
        NameValueCollection names = web;
        var view = web.Keys;
        names.Add("X-First", x < 0 ? " one " : " two ");
        names["x-SECOND"] = " inside ";
        int h = Mix(Mix(view.Count, view[0]), names["X-FIRST"]);
        h = List(h + (names.HasKeys() ? 1 : 0), names.AllKeys);
        names.Remove("x-first");
        return Mix(Mix(h, names[0]), web.ToString());
    }

    public static int Request(int x)
    {
        var web = new WebHeaderCollection();
        web.Add(HttpRequestHeader.UserAgent, " alpha ");
        web.Add(HttpRequestHeader.UserAgent, x < 0 ? "beta" : "gamma");
        web.Set(HttpRequestHeader.ContentType, "text/plain");
        web[HttpRequestHeader.Host] = "example.invalid";
        int h = Mix(Mix(x, web[HttpRequestHeader.UserAgent]), web.ToString());
        web.Remove(HttpRequestHeader.UserAgent);
        return Mix(h, web.ToString());
    }

    public static int Response(int x)
    {
        var web = new WebHeaderCollection();
        web.Add(HttpResponseHeader.ETag, x < 0 ? "A" : "B");
        web.Set(HttpResponseHeader.Server, "  test  ");
        web[HttpResponseHeader.ContentLength] = "17";
        int h = Mix(Mix(x, web[HttpResponseHeader.Server]), web.ToString());
        web.Remove(HttpResponseHeader.ETag);
        return Mix(h, web.ToString());
    }

    public static int Modes(int x)
    {
        var web = new WebHeaderCollection();
        try
        {
            if (x < 0) web.Remove(HttpResponseHeader.Age);
            else web.Set(HttpResponseHeader.Date, "now");
            web.Clear();
            return Mix(x, web[HttpRequestHeader.Date]);
        }
        catch (InvalidOperationException) { return x ^ 967; }
    }

    public static int InvalidEnum(int x)
    {
        var web = new WebHeaderCollection();
        try { return Mix(x, web[(HttpRequestHeader)(100 + (x & 7))]); }
        catch (IndexOutOfRangeException) { return x ^ 826; }
    }

    public static int InvalidLine(int x)
    {
        var web = new WebHeaderCollection();
        try { web.Add(x < 0 ? "bad name:v" : "missing"); }
        catch (ArgumentException ex) { return Mix(x, ex.ParamName); }
        return web.Count;
    }

    public static int InvalidValue(int x)
    {
        var web = new WebHeaderCollection();
        web.Add("X-Lines", "left\r\n right");
        try { web.Add("X-Lines", x < 0 ? "a\nb" : "a\u0001b"); }
        catch (ArgumentException ex) { return Mix(Mix(x, ex.ParamName), web.ToString()); }
        return web.Count;
    }

    public static int Copy(int x)
    {
        var source = new NameValueCollection();
        source.Add("first", x < 0 ? "red" : "green");
        source.Add("FIRST", "blue");
        source.Add(null, null);
        var dest = new string[4];
        dest[0] = "old";
        dest[2] = "replaced";
        source.CopyTo(dest, x & 1);
        return List(x, dest);
    }

    public static int CopyFailures(int x)
    {
        var names = new NameValueCollection();
        names.Add("", "item");
        try
        {
            if (x < 0) names.CopyTo(new string[2], x);
            else if (x == 0) names.CopyTo(null, 1);
            else names.CopyTo(new string[1], x);
        }
        catch (ArgumentOutOfRangeException ex) { return Mix(x + 1, ex.ParamName); }
        catch (ArgumentNullException ex) { return Mix(x + 2, ex.ParamName); }
        catch (ArgumentException ex) { return Mix(x + 3, ex.ParamName); }
        return 0;
    }

    public static int Enumerate(int x)
    {
        var names = new NameValueCollection();
        names.Add(x < 0 ? "left" : "right", "one");
        names.Add(null, "missing");
        names.Add("last", "three");
        var iter = names.GetEnumerator();
        int h = x;
        while (iter.MoveNext()) h = Mix(h, (string)iter.Current);
        iter.Reset();
        if (iter.MoveNext()) h = Mix(h, (string)iter.Current);
        var keys = names.Keys.GetEnumerator();
        while (keys.MoveNext()) h = Mix(h, (string)keys.Current);
        return h;
    }

    public static int Mutation(int x)
    {
        var web = new WebHeaderCollection();
        web.Add("A:one");
        web.Add("B:two");
        var iter = web.GetEnumerator();
        if (!iter.MoveNext()) return 0;
        web.Add("a", "more");
        if (!iter.MoveNext()) return 1;
        int h = Mix(x, (string)iter.Current);
        if (x < 0) web.Remove("missing");
        else if (x == 0) web.Set("A", "changed");
        else web.Add("C", "new");
        h = Mix(h, (string)iter.Current);
        try
        {
            if (x < 0) iter.Reset();
            else if (iter.MoveNext()) return 2;
        }
        catch (InvalidOperationException) { return h ^ 173; }
        return h;
    }

    public static int CursorBounds(int x)
    {
        var names = new NameValueCollection();
        names.Add("A", "item");
        var cursor = names.Keys.GetEnumerator();
        if (x >= 0)
        {
            if (!cursor.MoveNext() || cursor.MoveNext()) return 1;
        }
        try { return Mix(x, (string)cursor.Current); }
        catch (InvalidOperationException) { return x ^ 111; }
    }

    public static int Unicode(int x)
    {
        var web = new WebHeaderCollection();
        web.Add("X", "caf\u00e9");
        try { web.Add("X", x < 0 ? "\u0101" : "\u0120"); }
        catch (ArgumentException ex) { return Mix(x, ex.ParamName); }
        return Mix(x, web.Get("x"));
    }

    public static int KeyKinds(int x)
    {
        var names = new NameValueCollection();
        names.Add(null, "item");
        int h = Mix(x, names.ToString());
        h = Mix(h, names.Keys.ToString());
        h = List(h, names.GetValues((string)null));
        names.Add("", "value");
        return h + (names.HasKeys() ? 1 : 0);
    }

    public static int EnumNames(int x)
    {
        var req = new WebHeaderCollection();
        var res = new WebHeaderCollection();
        int h = x;
        for (int i = 0; i < 41; i++)
        {
            req[(HttpRequestHeader)i] = "a,b";
            h = Mix(h, req.GetKey(i));
        }
        for (int i = 0; i < 30; i++)
        {
            res[(HttpResponseHeader)i] = "a,b";
            h = Mix(h, res.GetKey(i));
        }
        return h;
    }

    public static int HeaderLimits(int x)
    {
        var web = new WebHeaderCollection();
        web.Add(":item");
        web.Add("X-Id", "one");
        int h = List(x, web.GetValues(""));
        try
        {
            if (x < 0) return List(h, web.GetValues(null));
            if (x == 0) web.Add("", "missing");
            else web.Remove("a'b");
        }
        catch (ArgumentNullException ex) { return Mix(h ^ 17, ex.ParamName); }
        catch (ArgumentException ex) { return Mix(h ^ 18, ex.ParamName); }
        return h;
    }

    public static int NullNames(int x)
    {
        var web = new WebHeaderCollection();
        try
        {
            if (x < 0) web.Set("", "");
            else if (x == 0) web.Add((string)null);
            else web.Remove((string)null);
        }
        catch (ArgumentNullException ex) { return Mix(x, ex.ParamName); }
        return web.Count;
    }
}
