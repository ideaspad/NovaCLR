using System;
using System.Diagnostics;
using System.Diagnostics.Metrics;

public static class Metrics32Cases
{
    public static int DuplicateTags(int x)
    {
        var metric = new Activity("work");
        object first = x;
        object next = x ^ 1;
        metric.AddTag("key", first).AddTag("key", next);
        int mask = metric.GetTagItem("key") == first ? 1 : 0;
        metric.SetTag("key", 10);
        GC.Collect();
        if ((int)metric.GetTagItem("key") == 10) mask |= 2;
        metric.SetTag("key", null);
        if (metric.GetTagItem("key") == next) mask |= 4;
        metric.SetTag("key", null);
        if (metric.GetTagItem("key") == null) mask |= 8;
        metric.AddTag(null, x).SetTag(null, 15);
        return mask | ((int)metric.GetTagItem(null) == 15 ? 16 : 0);
    }

    public static int TextTags(int x)
    {
        var metric = new Activity("text");
        string id = x < 0 ? "one" : "two";
        metric.AddTag("item", id);
        int mask = metric.GetTagItem("item") == (object)id ? 1 : 0;
        metric.AddTag("missing", (string)null).AddTag("missing", id);
        if (metric.GetTagItem("missing") == null) mask |= 2;
        metric.SetTag("missing", null);
        if (metric.GetTagItem("missing") == (object)id) mask |= 4;
        if (metric.GetTagItem("ITEM") == null) mask |= 8;
        return mask;
    }

    public static int Properties(int x)
    {
        var a = new Activity("one");
        var b = new Activity("two");
        int mask = a.GetCustomProperty(null) == null ? 1 : 0;
        a.AddTag("k", x + 1);
        a.SetCustomProperty("k", x);
        b.SetCustomProperty("k", 12);
        GC.Collect();
        if ((int)a.GetCustomProperty("k") == x) mask |= 2;
        if ((int)a.GetTagItem("k") == x + 1) mask |= 4;
        if ((int)b.GetCustomProperty("k") == 12) mask |= 8;
        a.SetCustomProperty("k", null);
        if (a.GetCustomProperty("k") == null) mask |= 16;
        try { b.SetCustomProperty(null, 7); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") mask |= 32; }
        return mask;
    }

    public static int Collection(int x)
    {
        var tags = new ActivityTagsCollection();
        tags.Add("one", x);
        tags.Add("null", null);
        int mask = !tags.IsReadOnly && tags.Count == 2 && tags.ContainsKey("null") ? 1 : 0;
        if ((int)tags["one"] == x && tags["missing"] == null) mask |= 2;
        tags["one"] = 42;
        tags["null"] = null;
        if ((int)tags["one"] == 42 && !tags.ContainsKey("null")) mask |= 4;
        tags["two"] = x;
        tags.Add("null-again", null);
        var copy = new ActivityTagsCollection(tags);
        tags.Clear();
        if (tags.Count == 0 && copy.Count == 2 && !copy.ContainsKey("null-again") &&
            (int)copy["two"] == x) mask |= 8;
        if (copy.Remove("one") && !copy.Remove("one")) mask |= 16;
        return mask;
    }

    public static int Missing(int x)
    {
        var tags = new ActivityTagsCollection();
        tags.Add("one", x);
        int mask = 0;
        object item = 99;
        if (tags.TryGetValue("one", out item) && (int)item == x) mask |= 1;
        if (!tags.TryGetValue(null, out item) && item == null) mask |= 2;
        if (!tags.ContainsKey(null) && tags[null] == null) mask |= 4;
        tags.Add("other", null);
        if (tags.TryGetValue("other", out item) && item == null) mask |= 8;
        return mask;
    }

    public static int DuplicateKeys(int x)
    {
        var tags = new ActivityTagsCollection();
        tags.Add("same", x);
        int mask = 0;
        try { tags.Add("same", 10); }
        catch (InvalidOperationException) { mask |= 1; }
        try { tags.Add(null, 10); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") mask |= 2; }
        try { tags.Remove(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") mask |= 4; }
        try { _ = new ActivityTagsCollection(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "list") mask |= 8; }
        if (tags.Count == 1 && (int)tags["same"] == x) mask |= 16;
        return mask;
    }

    public static int Instruments(int x)
    {
        var meter = new Meter("worker", "1.1");
        var counter = meter.CreateCounter<int>("frames", "ms", "batch");
        var same = meter.CreateCounter<int>("frames", "ms", "batch");
        var other = meter.CreateCounter<int>("frames", "ms", "other");
        var balance = meter.CreateUpDownCounter<int>("frames", "ms", "batch");
        var elapsed = meter.CreateHistogram<int>("timer");
        var sizes = meter.CreateHistogram<int>("sizes", "bytes", "data");
        var ratio = meter.CreateGauge<int>("gauge");
        int mask = counter == same && counter != other ? 1 : 0;
        if (counter.Name == "frames" && counter.Unit == "ms" && counter.Description == "batch") mask |= 2;
        if (balance.Meter == meter && sizes.Unit == "bytes" && ratio.Name == "gauge") mask |= 4;
        if (!elapsed.IsObservable && !counter.Enabled && elapsed.Description == null) mask |= 8;
        if (sizes.Name == "sizes" && balance.Name == counter.Name && ratio.Unit == null) mask |= 16;
        meter.Dispose();
        return x ^ mask;
    }

    public static int Listeners(int x)
    {
        var meter = new Meter("stats");
        var counter = meter.CreateCounter<int>("counter");
        var other = meter.CreateUpDownCounter<int>("counter");
        var first = new MeterListener();
        var second = new MeterListener();
        first.EnableMeasurementEvents(counter, x ^ 2);
        int mask = counter.Enabled && !other.Enabled ? 1 : 0;
        first.EnableMeasurementEvents(counter, x);
        second.EnableMeasurementEvents(counter, 10);
        GC.Collect();
        if ((int)first.DisableMeasurementEvents(counter) == x && counter.Enabled) mask |= 2;
        if (first.DisableMeasurementEvents(counter) == null && counter.Enabled) mask |= 4;
        if ((int)second.DisableMeasurementEvents(counter) == 10 && !counter.Enabled) mask |= 8;
        first.EnableMeasurementEvents(other);
        if (other.Enabled && first.DisableMeasurementEvents(other) == null && !other.Enabled) mask |= 16;
        first.Dispose();
        second.Dispose();
        meter.Dispose();
        return mask;
    }

    public static int Cleanup(int x)
    {
        var left = new Meter("same");
        var right = new Meter("same");
        var a = left.CreateGauge<int>("value");
        var b = right.CreateGauge<int>("value");
        var listener = new MeterListener();
        listener.EnableMeasurementEvents(a, x);
        listener.EnableMeasurementEvents(b, 9);
        left.Dispose();
        int mask = !a.Enabled && b.Enabled ? 1 : 0;
        var newer = left.CreateGauge<int>("value");
        if (a != newer && newer == left.CreateGauge<int>("value") && a.Name == newer.Name) mask |= 32;
        if (listener.DisableMeasurementEvents(a) == null) mask |= 2;
        listener.EnableMeasurementEvents(a, x);
        if (!a.Enabled) mask |= 4;
        listener.Dispose();
        if (!b.Enabled && listener.DisableMeasurementEvents(b) == null) mask |= 8;
        listener.EnableMeasurementEvents(b, x);
        if (!b.Enabled) mask |= 16;
        right.Dispose();
        return mask;
    }

    public static int InvalidInstrument(int x)
    {
        var meter = new Meter("test");
        try { _ = meter.CreateCounter<int>(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") x ^= 1; }
        if (meter.CreateCounter<int>("").Name == "") x ^= 2;
        meter.Dispose();
        return x;
    }
}
