// Ordinary user assembly. No startup switches or host-provided culture values.
using System;
using System.Globalization;

namespace CultureProbe;

public static class Cases
{
    public static int Marker(int value) => value + 1;

    public static int DataName(int index) => Read(CultureInfo.CurrentCulture.Name, index);

    public static int UiName(int index) => Read(CultureInfo.CurrentUICulture.Name, index);

    private static int Read(string text, int index) => index < 0 ? text.Length : text[index];

    public static int DataParent(int depth)
    {
        CultureInfo culture = CultureInfo.CurrentCulture;
        for (int i = 0; i < depth; ++i) culture = culture.Parent;
        return culture.Name.Length;
    }

    public static int UiParent(int depth)
    {
        CultureInfo culture = CultureInfo.CurrentUICulture;
        for (int i = 0; i < depth; ++i) culture = culture.Parent;
        return culture.Name.Length;
    }

    public static int ReadOnly(int index)
    {
        CultureInfo selected = index == 0 ? CultureInfo.CurrentCulture : CultureInfo.CurrentUICulture;
        return (selected.IsReadOnly ? 1 : 0) + (selected.Parent.IsReadOnly ? 2 : 0);
    }

    public static int Kind(int index)
    {
        var item = index == 0 ? CultureInfo.GetCultureInfo("fr-CA") : new CultureInfo("fr-CA");
        return (item.IsReadOnly ? 1 : 0) + (item.Parent.IsReadOnly ? 2 : 0) +
            (item.UseUserOverride ? 4 : 0) + (item.Parent.UseUserOverride ? 8 : 0);
    }

    public static int Swap(int mode)
    {
        var data = CultureInfo.CurrentCulture;
        var ui = CultureInfo.CurrentUICulture;
        var date = new CultureInfo("fr-CA", false);
        var language = CultureInfo.GetCultureInfo("de-AT");
        int result = 0;
        try
        {
            if ((mode & 1) != 0) CultureInfo.CurrentCulture = date;
            if ((mode & 2) != 0) CultureInfo.CurrentUICulture = language;
            if (ReferenceEquals(CultureInfo.CurrentCulture, date)) result |= 1;
            if (ReferenceEquals(CultureInfo.CurrentUICulture, language)) result |= 2;
            if (ReferenceEquals(CultureInfo.CurrentCulture, data)) result |= 4;
            if (ReferenceEquals(CultureInfo.CurrentUICulture, ui)) result |= 8;
        }
        finally
        {
            CultureInfo.CurrentUICulture = ui;
            CultureInfo.CurrentCulture = data;
        }
        if (ReferenceEquals(CultureInfo.CurrentCulture, data)) result |= 16;
        if (ReferenceEquals(CultureInfo.CurrentUICulture, ui)) result |= 32;
        return result;
    }

    public static int RejectNull(int mode)
    {
        var saved = mode == 0 ? CultureInfo.CurrentCulture : CultureInfo.CurrentUICulture;
        try
        {
            if (mode == 0) CultureInfo.CurrentCulture = null;
            else CultureInfo.CurrentUICulture = null;
            return -1;
        }
        catch (ArgumentNullException exception)
        {
            var current = mode == 0 ? CultureInfo.CurrentCulture : CultureInfo.CurrentUICulture;
            return (ReferenceEquals(saved, current) ? 1 : 0) + (exception.ParamName == "value" ? 2 : 0);
        }
    }

    public static ArgumentOutOfRangeException RangeFailure(int index, int[] array, ref int order)
    {
        try
        {
            order = 1;
            Array.Fill(array, 7, index, 2);
        }
        catch (ArgumentOutOfRangeException exception) when (Observe(ref order))
        {
            order = order * 10 + 3;
            return exception;
        }
        finally
        {
            order = order * 10 + 4;
        }
        return null;
    }

    private static bool Observe(ref int order)
    {
        order = order * 10 + 2;
        return true;
    }

    public static int Fill(int index)
    {
        var array = new int[2];
        array[0] = 3;
        array[1] = 5;
        int order = 0;
        var error = RangeFailure(index, array, ref order);
        if (error != null)
        {
            if (error.ParamName != (index < 0 ? "startIndex" : "count")) return -1;
            if (error.HResult != unchecked((int)0x80131502)) return -2;
        }
        return order * 100 + array[0] * 10 + array[1];
    }

    public static int FailMessage(int index)
    {
        int order = 0;
        return RangeFailure(index, new int[2], ref order).Message.Length;
    }

    public static int FormattedException(int mode)
    {
        var previous = CultureInfo.CurrentCulture;
        var current = new CultureInfo("en-US", false);
        var error = new ArgumentOutOfRangeException("number", 12.5, "range");
        try
        {
            CultureInfo.CurrentCulture = current;
            int before = error.Message.Length;
            current.NumberFormat.NumberDecimalSeparator = mode == 0 ? "," : "##";
            return error.Message.Length - before;
        }
        finally
        {
            CultureInfo.CurrentCulture = previous;
        }
    }
}
