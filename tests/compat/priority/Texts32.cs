#nullable disable
using System;
using System.ComponentModel;
using System.Globalization;

public static class Texts32Cases
{
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int result = 17;
        for (int i = 0; i < value.Length; ++i) result = unchecked(result * 31 + value[i]);
        return result;
    }

    public static int BaseCapabilities(int x)
    {
        var c = new TypeConverter();
        return x + (c.CanConvertFrom(typeof(string)) ? 1 : 0)
            + (c.CanConvertFrom(null, typeof(int)) ? 2 : 0)
            + (c.CanConvertTo(typeof(string)) ? 4 : 0)
            + (c.CanConvertTo(null, typeof(int)) ? 8 : 0)
            + (c.IsValid("12") ? 16 : 0) + (c.IsValid(null, null) ? 32 : 0);
    }

    public static int BaseDefaults(int x)
    {
        var c = new TypeConverter();
        return x + (c.GetCreateInstanceSupported() ? 1 : 0)
            + (c.GetCreateInstanceSupported(null) ? 2 : 0)
            + (c.CreateInstance(null) == null ? 4 : 0)
            + (c.CreateInstance(null, null) == null ? 8 : 0)
            + (c.GetProperties(x) == null ? 16 : 0)
            + (c.GetProperties(null, x) == null ? 32 : 0)
            + (c.GetProperties(null, x, null) == null ? 64 : 0)
            + (c.GetPropertiesSupported() ? 128 : 0)
            + (c.GetPropertiesSupported(null) ? 256 : 0);
    }

    public static int BaseValues(int x)
    {
        var c = new TypeConverter();
        return x + (c.GetStandardValuesSupported() ? 1 : 0)
            + (c.GetStandardValuesSupported(null) ? 2 : 0)
            + (c.GetStandardValuesExclusive() ? 4 : 0)
            + (c.GetStandardValuesExclusive(null) ? 8 : 0)
            + (c.GetStandardValues() == null ? 16 : 0)
            + (c.GetStandardValues(null) == null ? 32 : 0);
    }

    public static int BaseFailures(int x)
    {
        var c = new TypeConverter();
        try { c.ConvertFrom(x); }
        catch (NotSupportedException) { x += 7; }
        try { c.ConvertTo(x, typeof(int)); }
        catch (NotSupportedException) { x += 13; }
        try { c.ConvertTo(x, null); }
        catch (ArgumentNullException) { x += 17; }
        return x;
    }

    public static int BaseText(int x)
    {
        var c = new TypeConverter();
        return Hash(c.ConvertToString(x)) + 3 * Hash(c.ConvertToString(null, x))
            + 5 * Hash(c.ConvertToString(null, CultureInfo.InvariantCulture, x))
            + 7 * Hash(c.ConvertToInvariantString(x)) + 11 * Hash(c.ConvertToInvariantString(null, x))
            + 13 * Hash(c.ConvertToString(null)) + 17 * Hash((string)c.ConvertTo(x, typeof(string)));
    }

    public static int StringValues(int x)
    {
        TypeConverter c = new StringConverter();
        var s = x < 0 ? "  hi  " : x == 0 ? null : "YES";
        return Hash((string)c.ConvertFromString(s)) + Hash((string)c.ConvertFromInvariantString(s))
            + Hash((string)c.ConvertFrom(null, CultureInfo.InvariantCulture, s))
            + (c.IsValid(s) ? 7 : 0) + (c.CanConvertFrom(null, typeof(string)) ? 3 : 0);
    }

    public static int NumberAliases(int x)
    {
        var c = new Int32Converter();
        var s = x < 0 ? "&Hff" : x == 0 ? "#10" : " +23 ";
        return (int)c.ConvertFromString(s) + 3 * (int)c.ConvertFromString(null, s)
            + 5 * (int)c.ConvertFromString(null, CultureInfo.InvariantCulture, s)
            + 7 * (int)c.ConvertFromInvariantString(s) + 11 * (int)c.ConvertFromInvariantString(null, s)
            + 13 * (int)c.ConvertFrom(s) + 17 * (int)c.ConvertFrom(null, CultureInfo.InvariantCulture, s);
    }

    public static int NumericWidths(int x)
    {
        var s = x == 0 ? "0xFF" : "7";
        return (sbyte)new SByteConverter().ConvertFrom(s) + (byte)new ByteConverter().ConvertFrom(s)
            + (short)new Int16Converter().ConvertFrom(s) + (ushort)new UInt16Converter().ConvertFrom(s)
            + (int)(uint)new UInt32Converter().ConvertFrom(s) + (int)(long)new Int64Converter().ConvertFrom(s)
            + (int)(ulong)new UInt64Converter().ConvertFrom(s);
    }

    public static int UnsignedRoundTrip(int x)
    {
        var c = new UInt64Converter();
        object data = c.ConvertFromString("18446744073709551615");
        return Hash(c.ConvertToInvariantString(data)) + x;
    }

    public static int NumericValidity(int x)
    {
        var c = new ByteConverter();
        var s = x < 0 ? "-1" : x == 0 ? "255" : "256";
        return (c.IsValid(s) ? 1 : 0) + (c.IsValid(null, "#10") ? 2 : 0)
            + (c.IsValid(null) ? 4 : 0) + (c.IsValid(123) ? 8 : 0)
            + (c.IsValid("1,200") ? 16 : 0) + (c.IsValid("3.5") ? 32 : 0);
    }

    public static int NumericErrors(int x)
    {
        var c = new Int32Converter();
        try { c.ConvertFromString("2147483648"); }
        catch (ArgumentException) { x += 9; }
        try { c.ConvertFromString(""); }
        catch (ArgumentException) { x += 3; }
        try { c.ConvertFrom(x); }
        catch (NotSupportedException) { x += 19; }
        try { c.ConvertTo(null, typeof(byte)); }
        catch (InvalidCastException) { x += 31; }
        return x;
    }

    public static int NumericDestinations(int x)
    {
        var c = new DoubleConverter();
        object input = x < 0 ? -3.5 : x == 0 ? 0 : 4.5;
        return (int)c.ConvertTo(input, typeof(int))
            + (int)c.ConvertTo(null, CultureInfo.InvariantCulture, input, typeof(int))
            + ((bool)c.ConvertTo(input, typeof(bool)) ? 8 : 0)
            + (c.CanConvertTo(typeof(char)) ? 16 : 0)
            + (c.CanConvertTo(null, typeof(double)) ? 32 : 0)
            + (c.CanConvertFrom(typeof(double)) ? 64 : 0);
    }

    public static int FloatingPoint(int x)
    {
        var source = x < 0 ? "-13.5" : "12.5e2";
        var a = new SingleConverter();
        var b = new DoubleConverter();
        return (int)((float)a.ConvertFromInvariantString(source) * 2)
            + (int)((double)b.ConvertFromString(source) * 3)
            + (b.IsValid("1,000") ? 7 : 0) + (a.IsValid("NaN") ? 11 : 0);
    }

    public static int Booleans(int x)
    {
        var c = new BooleanConverter();
        var s = x < 0 ? " True " : " false ";
        return ((bool)c.ConvertFromString(s) ? 1 : 0)
            + (c.CanConvertFrom(null, typeof(string)) ? 2 : 0)
            + (c.GetStandardValuesSupported(null) ? 4 : 0)
            + (c.GetStandardValuesExclusive(null) ? 8 : 0)
            + (c.IsValid("0") ? 16 : 0) + Hash(c.ConvertToString(x != 0));
    }

    public static int BooleanChoices(int x)
    {
        var values = new BooleanConverter().GetStandardValues(null);
        return values.Count + ((bool)values[x & 1] ? 7 : 13);
    }

    public static int Characters(int x)
    {
        var c = new CharConverter();
        var s = x < 0 ? " x " : x == 0 ? "" : " ";
        return (char)c.ConvertFromInvariantString(s) + Hash(c.ConvertToString('\0'))
            + (c.IsValid("ab") ? 123 : 0);
    }

    public static int TextExceptions(int x)
    {
        try { new CharConverter().ConvertFrom("abc"); }
        catch (FormatException) { x += 3; }
        try { new BooleanConverter().ConvertFrom("1"); }
        catch (FormatException) { x += 17; }
        return x;
    }

    public static int Guids(int x)
    {
        var c = new GuidConverter();
        var s = x == 0 ? "00000000-0000-0000-0000-000000000000" : "35ed1e10-a106-4402-b218-a9856e632b79";
        var value = c.ConvertFrom(s);
        return Hash(c.ConvertToString(value)) + ((Guid)value == Guid.Empty ? 5 : 0) + (c.IsValid("oops") ? 7 : 0);
    }

    public static int Durations(int x)
    {
        var c = new TimeSpanConverter();
        var s = x < 0 ? "-01:23:45" : "1.02:03:04";
        var value = c.ConvertFromString(s);
        return Hash(c.ConvertToInvariantString(value)) + ((TimeSpan)value).Minutes;
    }

    public static int Dates(int x)
    {
        var c = new DateTimeConverter();
        var s = x < 0 ? "2024-02-29" : x == 0 ? "" : "04/05/2020 15:42:00";
        var value = c.ConvertFromInvariantString(s);
        return Hash(c.ConvertToInvariantString(value)) + ((DateTime)value).Year
            + (c.IsValid("bad date") ? 7 : 0);
    }

    public static int Properties(int x)
    {
        var a = new ArrayConverter();
        var b = new ExpandableObjectConverter();
        var c = new CollectionConverter();
        var d = new MultilineStringConverter();
        return (a.GetPropertiesSupported() ? 1 : 0) + (b.GetPropertiesSupported(null) ? 2 : 0)
            + (c.GetPropertiesSupported() ? 4 : 0) + (d.GetPropertiesSupported(null) ? 8 : 0)
            + Hash(c.ConvertToString(new int[x & 3])) + Hash(a.ConvertToString(new int[2]))
            + Hash(d.ConvertToString("a\nb"));
    }

    public static int TypeResolution(int x)
    {
        var a = TypeDescriptor.GetConverter(typeof(int));
        var b = TypeDescriptor.GetConverter(x);
        var c = TypeDescriptor.GetConverter(x, true);
        return (int)a.ConvertFromString("125") + (int)b.ConvertFromString("#FF") + (int)c.ConvertFrom("42")
            + (a == b ? 3 : 0) + (b == c ? 7 : 0);
    }

public static int NullableIdentity(int x)
    {
        var c = new NullableConverter(typeof(int?));
        return (c.NullableType == typeof(int?) ? 1 : 0) + (c.UnderlyingType == typeof(int) ? 2 : 0)
            + (c.UnderlyingTypeConverter == TypeDescriptor.GetConverter(typeof(int)) ? 4 : 0)
            + (int)c.UnderlyingTypeConverter.ConvertFrom(x < 0 ? "#FA" : "72");
    }

    public static int NullableConversion(int x)
    {
        TypeConverter c = TypeDescriptor.GetConverter(typeof(int?));
        var value = c.ConvertFrom(x < 0 ? "" : "0x40");
        return (value == null ? -1 : (int)value) + Hash(c.ConvertToString(value))
            + (int)c.ConvertFrom(x) + (c.ConvertFrom(null) == null ? 2 : 0);
    }

    public static int NullableValidity(int x)
    {
        var c = new NullableConverter(typeof(int?));
        return (c.IsValid(x) ? 1 : 0) + (c.IsValid(null) ? 2 : 0) + (c.IsValid("") ? 4 : 0)
            + (c.IsValid("32") ? 8 : 0) + (c.CanConvertFrom(typeof(int)) ? 16 : 0)
            + (c.CanConvertTo(typeof(bool)) ? 32 : 0) + (c.CanConvertTo(typeof(int?)) ? 64 : 0)
            + ((bool)c.ConvertTo(x, typeof(bool)) ? 128 : 0);
    }

    public static int NullableErrors(int x)
    {
        int n = 0;
        try { _ = new NullableConverter(typeof(int)); }
        catch (ArgumentException) { n = 1; }
        try { _ = new NullableConverter(null); }
        catch (ArgumentNullException) { n += 2; }
        try { _ = new NullableConverter(typeof(int?)).ConvertFrom(" "); }
        catch (ArgumentException) { n += 4; }
        return n + x;
    }

    public static int DateOnlyRoundTrip(int x)
    {
        var c = new DateOnlyConverter();
        var s = x < 0 ? "2024-02-29" : x == 0 ? "" : "04/05/2020";
        var value = c.ConvertFromInvariantString(s);
        return Hash(c.ConvertToInvariantString(value)) + ((DateOnly)value).Month
            + (c.IsValid("2024-02-28 12:34") ? 3 : 0);
    }

    public static int ClockRoundTrip(int x)
    {
        var c = new TimeOnlyConverter();
        var s = x < 0 ? "19:34:28" : x == 0 ? "" : "00:06";
        var value = c.ConvertFromInvariantString(s);
        return Hash(c.ConvertToInvariantString(value)) + ((TimeOnly)value).Second
            + (c.IsValid("29:01") ? 7 : 0);
    }

    public static int OffsetRoundTrip(int x)
    {
        var c = new DateTimeOffsetConverter();
        var s = x < 0 ? "2020-02-29 00:00:00 +03:15" : x == 0 ? "" : "2021-04-05T16:00:45-06:00";
        var value = c.ConvertFromInvariantString(s);
        return Hash(c.ConvertToInvariantString(value)) + ((DateTimeOffset)value).Hour
            + (c.IsValid("2021-04-05T16:00:45+15:00") ? 2 : 0);
    }

    public static int CalendarBoxes(int x)
    {
        var value = new DateOnly(2000, 1, 1 + (x & 7));
        var time = new TimeOnly(0, 0, x & 31);
        return Hash(TypeDescriptor.GetConverter(value).ConvertToString(value))
            + Hash(TypeDescriptor.GetConverter(time).ConvertToString(time));
    }
}
