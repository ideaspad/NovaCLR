using System;
using System.Globalization;
using System.Threading;
using CultureProbe;

internal static class Oracle
{
    private static void Check(bool value, string reason)
    {
        if (!value) throw new InvalidOperationException(reason);
    }

    private static void Show(string field, params object[] values)
    {
        Console.WriteLine(field + "\t" + string.Join("\t", values));
    }

    private static string Hex(string text)
    {
        string value = "";
        foreach (char c in text) value += ((int)c).ToString("X4", CultureInfo.InvariantCulture);
        return value;
    }

    private static void Trace(string kind, CultureInfo culture)
    {
        for (int i = 0; i < 12; ++i)
        {
            var next = culture.Parent;
            Show("culture", kind, i, culture.Name, culture.IsReadOnly, culture.UseUserOverride, next.Name,
                ReferenceEquals(culture, next), ReferenceEquals(culture, CultureInfo.InvariantCulture));
            if (culture.Name == "")
            {
                Check(ReferenceEquals(culture, next), "invariant parent");
                return;
            }
            culture = next;
        }
        throw new InvalidOperationException("parent cycle");
    }

    private static void ReportFailure(int index)
    {
        int order = 0;
        var numbers = new int[] { 3, 5 };
        var error = Cases.RangeFailure(index, numbers, ref order);
        string key = index < 0 ? "startIndex" : "count";
        Check(error.GetType() == typeof(ArgumentOutOfRangeException) && error.ParamName == key &&
            error.HResult == unchecked((int)0x80131502), "range identity");
        Check(numbers[0] == 3 && numbers[1] == 5 && order == 1234, "range effects");
        Show("fill", index, error.GetType().FullName, error.HResult.ToString("X8"), error.ParamName,
            order, numbers[0], numbers[1], Hex(error.Message));
    }

    private static void Row(string method, int input, int value, string image = "Cases")
    {
        Show("entry", image, method, input, value);
    }

    private static void ObserveDefault()
    {
        Row("Marker", 40, Cases.Marker(40));
        for (int i = -1; i < CultureInfo.CurrentCulture.Name.Length; ++i)
            Row("DataName", i, Cases.DataName(i));
        for (int i = -1; i < CultureInfo.CurrentUICulture.Name.Length; ++i)
            Row("UiName", i, Cases.UiName(i));
        for (int i = 0; i <= 4; ++i)
        {
            Row("DataParent", i, Cases.DataParent(i));
            Row("UiParent", i, Cases.UiParent(i));
        }
        for (int i = 0; i < 2; ++i)
        {
            Row("ReadOnly", i, Cases.ReadOnly(i));
            Row("Kind", i, Cases.Kind(i));
        }
        foreach (int index in new[] { -1, 0, 1 })
        {
            Row("Fill", index, Cases.Fill(index));
            if (index != 0) Row("FailMessage", index, Cases.FailMessage(index));
        }
        Row("Marker", 41, Cases.Marker(41));
    }

    private static void ObserveExplicit()
    {
        Row("Marker", 45, Cases.Marker(45));
        Row("Marker", 48, ThreadCases.Marker(48), "ThreadCases");
        for (int i = 0; i < 4; ++i) Row("Swap", i, Cases.Swap(i));
        for (int i = 0; i < 2; ++i)
        {
            Row("RejectNull", i, Cases.RejectNull(i));
            Row("FormattedException", i, Cases.FormattedException(i));
            Row("Transfer", i, ThreadCases.Transfer(i), "ThreadCases");
        }
        Row("Marker", 49, ThreadCases.Marker(49), "ThreadCases");
        Row("Marker", 46, Cases.Marker(46));
    }

    private static void Observe(Exception error)
    {
        Show("constructed", error.GetType().FullName, error.HResult.ToString("X8"), Hex(error.Message));
    }

    private static void ObserveContext(ArgumentOutOfRangeException prior)
    {
        Trace("data", CultureInfo.CurrentCulture);
        Trace("ui", CultureInfo.CurrentUICulture);
        Show("identity", ReferenceEquals(CultureInfo.CurrentCulture, CultureInfo.CurrentUICulture));
        ReportFailure(-1);
        ReportFailure(1);
        Observe(new ThreadInterruptedException());
        Observe(new OutOfMemoryException());
        Show("existing", Hex(prior.Message));
        Check(prior.Message.Contains(12.5.ToString(CultureInfo.CurrentCulture)), "current formatting");
        string origin = Labels.Select("origin");
        string fallback = Labels.Select("inherited");
        Check(Labels.Select("root") == "shared" && Labels.Select("missing") == null, "missing resource");
        Check(Labels.Select("origin", CultureInfo.InvariantCulture) == "invariant", "explicit invariant");
        Show("resource", origin, fallback, Labels.Select("origin", CultureInfo.CurrentCulture));
        Labels.Drop();
        Check(origin == Labels.Select("origin") && fallback == Labels.Select("inherited"), "cache reset");
    }

    private static void ObserveSwitches()
    {
        var original = CultureInfo.CurrentUICulture;
        try
        {
            CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo("zh-CN");
            var first = Labels.Error();
            string frozen = first.Message;
            foreach (var language in new[] { "zh-CN", "fr-CA", "de-AT", "fr-CA", "zh-CN" })
            {
                CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo(language);
                string origin = Labels.Select("origin");
                string inherited = Labels.Select("inherited");
                string currentMessage = Labels.Error().Message;
                Check(currentMessage.StartsWith(origin, StringComparison.Ordinal), "localized constructor");
                Check(frozen == first.Message, "constructed message changed");
                Show("warm", language, origin, inherited, Hex(currentMessage), Hex(first.Message));
            }
        }
        finally
        {
            CultureInfo.CurrentUICulture = original;
        }
    }

    private static void Main(string[] args)
    {
        Check(args.Length == 1, "mode");
        Check(OperatingSystem.IsWindows() && Environment.Is64BitProcess, "Windows x64 required");
        var data = CultureInfo.CurrentCulture;
        var ui = CultureInfo.CurrentUICulture;
        Show("version", Environment.Version, args[0], data.Name, ui.Name);
        var prior = new ArgumentOutOfRangeException("number", 12.5, "range");
        Show("initial", Hex(prior.Message));
        if (args[0] == "default")
        {
            ObserveDefault();
            ObserveContext(prior);
        }
        else if (args[0] == "explicit")
        {
            ObserveExplicit();
            ObserveSwitches();
        }
        else
        {
            try
            {
                if (args[0] == "data" || args[0] == "both")
                    CultureInfo.CurrentCulture = new CultureInfo("fr-CA", false);
                if (args[0] == "ui") CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo("fr-CA");
                if (args[0] == "both") CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo("de-AT");
                if (args[0] == "script") CultureInfo.CurrentUICulture = CultureInfo.GetCultureInfo("zh-CN");
                ObserveContext(prior);
            }
            finally
            {
                CultureInfo.CurrentUICulture = ui;
                CultureInfo.CurrentCulture = data;
            }
        }
        Check(ReferenceEquals(CultureInfo.CurrentCulture, data) &&
            ReferenceEquals(CultureInfo.CurrentUICulture, ui), "restoration");
        Show("restored", data.Name, ui.Name, Hex(prior.Message));
        foreach (var assembly in AppDomain.CurrentDomain.GetAssemblies())
        {
            var name = assembly.GetName();
            if (name.Name == "Labels.resources")
            {
                Show("satellite", name.CultureName, assembly.FullName);
            }
        }
    }
}
