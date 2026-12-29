using System;
using A = System.TimeZoneInfo.AdjustmentRule;
using T = System.TimeZoneInfo.TransitionTime;
using Z = System.TimeZoneInfo;

public static class DateExtra32Cases
{
    public static int TransitionFields(int x)
    {
        var t = new DateTime(1, 1, 1, 1, 30, 5, 127);
        var fixedTime = T.CreateFixedDateRule(t, 4, 28 + (x & 3));
        var floating = T.CreateFloatingDateRule(t, 9, (x & 1) == 0 ? 2 : 5, DayOfWeek.Monday);
        return fixedTime.TimeOfDay.Millisecond + fixedTime.Month * 31 + fixedTime.Day * 947
            + (int)fixedTime.DayOfWeek + fixedTime.Week + (fixedTime.IsFixedDateRule ? 67 : 0)
            + floating.TimeOfDay.Second + floating.Day + floating.Month + floating.Week * 123
            + (int)floating.DayOfWeek + (floating.IsFixedDateRule ? 1 : 0);
    }

    public static int TransitionEquality(int x)
    {
        var a = T.CreateFixedDateRule(DateTime.MinValue, 4, 20);
        var b = T.CreateFixedDateRule(DateTime.MinValue, 4, 20 + (x & 1));
        var c = T.CreateFloatingDateRule(DateTime.MinValue, 4, 5, DayOfWeek.Friday);
        return (a == b ? 1 : 2) + (a != c ? 8 : 0) + (b.Equals(a) ? 32 : 0)
            + c.GetHashCode() + a.GetHashCode();
    }

    public static int RuleFields(int x)
    {
        var begin = T.CreateFixedDateRule(DateTime.MinValue, 4, 1);
        var end = T.CreateFixedDateRule(DateTime.MinValue, 9, 1);
        var a = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), DateTime.MaxValue,
            TimeSpan.FromMinutes((x & 1) == 0 ? 90 : -45), begin, end, TimeSpan.FromMinutes(30));
        var b = A.CreateAdjustmentRule(a.DateStart, a.DateEnd, a.DaylightDelta, begin, end);
        return a.DateStart.Year + a.DateEnd.Minute + (int)a.DaylightDelta.TotalMinutes * 7
            + (int)a.BaseUtcOffsetDelta.TotalMinutes + (a.DaylightTransitionStart == begin ? 64 : 0)
            + (a.DaylightTransitionEnd.Equals(end) ? 128 : 0) + (a.Equals(b) ? 256 : 0)
            + (a.Equals(a) ? 1024 : 0) + a.GetHashCode();
    }

    public static int RuleCopies(int x)
    {
        var a = T.CreateFixedDateRule(DateTime.MinValue, 4, 1);
        var b = T.CreateFixedDateRule(DateTime.MinValue, 10, 1);
        var r = A.CreateAdjustmentRule(new DateTime(2010, 1, 1), new DateTime(2020, 12, 31), TimeSpan.FromHours(1), a, b);
        var s = A.CreateAdjustmentRule(new DateTime(2021, 1, 1), DateTime.MaxValue, TimeSpan.FromMinutes(30), a, b);
        A[] values = { r, s };
        var z = Z.CreateCustomTimeZone("Test", TimeSpan.Zero, "Test", "T", "D", values);
        values[0] = s;
        var copy = z.GetAdjustmentRules();
        copy[1] = r;
        var current = z.GetAdjustmentRules();
        return copy.Length + current[x & 1].DateStart.Year + current[0].DateStart.Year
            + (int)current[1].DaylightDelta.TotalMinutes * 111 + Z.Utc.GetAdjustmentRules().Length
            + (current[0].Equals(r) ? 1 : 0) + z.DaylightName.Length;
    }

    public static int Spring(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var origin = new DateTime(2024, 3, 10, 1, 59, 59);
        int result = x;
        for (int i = 0; i < 62; i++)
        {
            var d = origin.AddMinutes(i);
            result = result * 31 + (z.IsInvalidTime(d) ? 64 : 0) + (z.IsAmbiguousTime(d) ? 512 : 0)
                + (z.IsDaylightSavingTime(d) ? 128 : 0) + (int)z.GetUtcOffset(d).TotalMinutes;
        }
        return result;
    }

    public static int Autumn(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var d = new DateTime(2024, 11, 3, 1, 0, 0).AddMinutes((x & 3) * 30);
        var u = Z.ConvertTimeToUtc(d, z);
        return u.Hour * 100 + u.Minute + (int)u.Kind + (z.IsAmbiguousTime(d) ? 4096 : 0)
            + (z.IsDaylightSavingTime(d) ? 512 : 0) + (int)z.GetUtcOffset(d).TotalMinutes;
    }

    public static int FromUtc(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var d = new DateTime(2024, 11, 3, 4, 30, 0, DateTimeKind.Utc).AddMinutes((x & 3) * 30);
        var local = Z.ConvertTimeFromUtc(d, z);
        var other = Z.ConvertTime(d, Z.Utc, z);
        return local.Hour * 100 + local.Minute * 41 + (int)local.Kind + (local == other ? 512 : 0)
            + (z.IsAmbiguousTime(d) ? 64 : 0) + (z.IsDaylightSavingTime(d) ? 16 : 0)
            + (z.IsInvalidTime(d) ? 1 : 0) + (int)z.GetUtcOffset(d).TotalMinutes;
    }

    public static int Instant(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var d = new DateTimeOffset(2024, 11, 3, 9, 30, 0, TimeSpan.FromHours(5)).AddMinutes((x & 3) * 30);
        var local = Z.ConvertTime(d, z);
        return local.Hour * 100 + local.Minute + (int)local.Offset.TotalMinutes * 3
            + (z.IsAmbiguousTime(d) ? 256 : 0) + (z.IsDaylightSavingTime(d) ? 512 : 0)
            + (int)z.GetUtcOffset(d).TotalMinutes;
    }

    public static int RuleRange(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        int result = x;
        for (int year = 2019; year <= 2031; year++)
        {
            var d = new DateTime(year, 8, 31, 13, 55, 0);
            var u = Z.ConvertTime(d, z, Z.Utc);
            result = result * 31 + u.Hour * 100 + u.Minute + (int)z.GetUtcOffset(d).TotalMinutes;
        }
        return result;
    }

    public static int Compare(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var other = Z.CreateCustomTimeZone("custom", z.BaseUtcOffset, "C", "C", "C", z.GetAdjustmentRules(), (x & 1) != 0);
        var d = new DateTime(2025, 7, 1);
        return (z.Equals(other) ? 4 : 0) + (z.HasSameRules(other) ? 16 : 0)
            + (z.SupportsDaylightSavingTime ? 64 : 0) + (other.SupportsDaylightSavingTime ? 256 : 0)
            + other.DaylightName.Length + other.GetAdjustmentRules().Length + (int)other.GetUtcOffset(d).TotalMinutes
            + (other.IsDaylightSavingTime(d) ? 2048 : 0);
    }

    public static int Gap(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var d = new DateTime(2024, 3, 10, 2, 0, 0).AddMinutes(x & 31);
        try { return Z.ConvertTimeToUtc(d, z).Hour; }
        catch (ArgumentException e) { return e.ParamName == "dateTime" ? 5 : 3; }
    }

    public static int Southern(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 10, 5, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 3, 5, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(11), "D", "S", "L", new[] { r });
        int result = x;
        for (int month = 1; month <= 12; month++)
        {
            var d = new DateTime(2024, month, 1);
            var shifted = Z.ConvertTimeToUtc(d, z);
            result = result * 31 + (z.IsDaylightSavingTime(d) ? 4096 : 0) + shifted.DayOfYear
                + (int)z.GetUtcOffset(d).TotalMinutes + shifted.Hour;
        }
        return result;
    }

    public static int Negative(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromMinutes(-30), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        int result = x;
        for (int i = 0; i < 6; i++)
        {
            var d = new DateTime(2024, 3, 10, 1, 0, 0).AddMinutes(i * 15);
            var e = new DateTime(2024, 11, 3, 1, 30, 0).AddMinutes(i * 15);
            result = result * 31 + (z.IsAmbiguousTime(d) ? 32 : 0) + (z.IsInvalidTime(e) ? 128 : 0)
                + (int)z.GetUtcOffset(d).TotalMinutes + (int)z.GetUtcOffset(e).TotalMinutes;
        }
        return result;
    }

    public static int LeapClamp(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFixedDateRule(t, 2, 31);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var d = new DateTime(2023 + (x & 1), 2, 28, 12, 0, 0);
        return (int)z.GetUtcOffset(d).TotalMinutes + (int)z.GetUtcOffset(d.AddDays(1)).TotalMinutes * 100;
    }

    public static int Invalid(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        int result = x;
        try { T.CreateFixedDateRule(t, 13, 1); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == "month" ? 1 : 0; }
        try { T.CreateFloatingDateRule(t, 1, 6, DayOfWeek.Monday); }
        catch (ArgumentOutOfRangeException e) { result += e.ParamName == "week" ? 2 : 0; }
        try { T.CreateFixedDateRule(t.AddTicks(1), 3, 10); }
        catch (ArgumentException e) { result += e.ParamName == "timeOfDay" ? 4 : 0; }
        try { A.CreateAdjustmentRule(DateTime.MinValue, DateTime.MaxValue, TimeSpan.Zero, a, a); }
        catch (ArgumentException e) { result += e.ParamName == "daylightTransitionEnd" ? 8 : 0; }
        try { A.CreateAdjustmentRule(DateTime.MinValue, DateTime.MaxValue, TimeSpan.FromSeconds(10), a, b); }
        catch (ArgumentException e) { result += e.ParamName == "daylightDelta" ? 16 : 0; }
        return result;
    }

    public static int OverlapOffsets(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var wall = new DateTime(2024, 11, 3, 1, x & 31, 0);
        var offsets = z.GetAmbiguousTimeOffsets(wall);
        var instant = new DateTimeOffset(2024, 11, 3, 9, x & 31, 0, TimeSpan.FromHours(4));
        var pair = z.GetAmbiguousTimeOffsets(instant);
        var selected = offsets[x & 1];
        offsets[1] = TimeSpan.Zero;
        return offsets.Length + (int)selected.TotalMinutes + (int)offsets[0].TotalMinutes * 101
            + (int)pair[1].TotalMinutes * 989 + (int)offsets[1].TotalMinutes;
    }

    public static int NegativeOffsets(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromMinutes(-45), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var wall = new DateTime(2024, 3, 10, 1, 15 + (x & 31), 0);
        var pair = z.GetAmbiguousTimeOffsets(wall);
        var copy = new TimeSpan[2];
        copy[1] = pair[0];
        return (int)copy[1].TotalMinutes * 31 + (int)pair[1].TotalMinutes;
    }

    public static int OffsetErrors(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        int result = x;
        try { z.GetAmbiguousTimeOffsets(new DateTime(2024, 1, 1)); }
        catch (ArgumentException e) { result += e.ParamName == "dateTime" ? 1 : 0; }
        try { Z.Utc.GetAmbiguousTimeOffsets(DateTimeOffset.MinValue); }
        catch (ArgumentException e) { result += e.ParamName == "dateTimeOffset" ? 2 : 0; }
        try { Z.CreateCustomTimeZone("dup", TimeSpan.Zero, "d", "s", "dst", new[] { r, r }); }
        catch (InvalidTimeZoneException) { result += 4; }
        try { Z.CreateCustomTimeZone("x", TimeSpan.Zero, "d", "s", "dst", new A[1]); }
        catch (InvalidTimeZoneException) { result += 8; }
        try { Z.CreateCustomTimeZone("y", TimeSpan.FromHours(13), "d", "s", "dst", new[] { r }); }
        catch (InvalidTimeZoneException) { result += 16; }
        return result;
    }

    public static int Serialized(int x)
    {
        var t = new DateTime(1, 1, 1, 1, 2, 3, (x & 1) == 0 ? 120 : 4);
        var f = T.CreateFixedDateRule(t, 2, 31);
        var e = T.CreateFloatingDateRule(t, 11, 5, DayOfWeek.Wednesday);
        var r1 = A.CreateAdjustmentRule(DateTime.MinValue, new DateTime(2023, 12, 31), TimeSpan.FromMinutes(-45), f, e);
        var r2 = A.CreateAdjustmentRule(new DateTime(2024, 1, 1), new DateTime(9999, 12, 31),
            TimeSpan.FromMinutes(60), e, f, TimeSpan.FromMinutes(-20));
        var z = Z.CreateCustomTimeZone("Z;[x]", TimeSpan.FromHours(2), "disp", "std", "day", new[] { r1, r2 });
        string text = z.ToSerializedString();
        var copy = Z.FromSerializedString(text);
        int sum = (z.Equals(copy) ? 1024 : 0) + copy.GetAdjustmentRules().Length;
        for (int i = 0; i < text.Length; i++) sum = sum * 31 + text[i];
        return sum;
    }

    public static int ObjectCalls(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        var other = Z.CreateCustomTimeZone("CUSTOM", z.BaseUtcOffset, "XYZ", "S", "L", z.GetAdjustmentRules());
        var copy = z.GetAdjustmentRules()[0];
        return (z.Equals((object)other) ? 1 : 0) + (r.Equals((object)copy) ? 2 : 0)
            + (z.GetHashCode() == other.GetHashCode() ? 4 : 0) + other.ToString().Length * 16 + x;
    }

    public static int BoxedTransition(int x)
    {
        var time = new DateTime(1, 1, 1, 22, 45, 12, 999);
        var a = T.CreateFloatingDateRule(time, 10, 5, DayOfWeek.Saturday);
        var b = T.CreateFloatingDateRule(time, 10, 5, (x & 1) == 0 ? DayOfWeek.Saturday : DayOfWeek.Friday);
        object boxed = b;
        var restored = (T)boxed;
        object empty = default(T);
        return (a.Equals(boxed) ? 1 : 0) + (restored == b ? 4 : 0)
            + (a.Equals((object)42) ? 16 : 0) + (((T)empty).Equals(empty) ? 64 : 0)
            + restored.TimeOfDay.Millisecond + (int)restored.DayOfWeek * 2000;
    }

    public static int FractionalBase(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFixedDateRule(t, 3, 1);
        var b = T.CreateFixedDateRule(t, 11, 1);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(-1), a, b, TimeSpan.FromSeconds((x & 1) == 0 ? -59 : 30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.Zero, "D", "S", "L", new[] { r });
        var d = new DateTime(2024, 6, 3, 12, 0, 0, DateTimeKind.Utc);
        int result = (int)z.GetUtcOffset(d).TotalSeconds + Z.ConvertTimeFromUtc(d, z).Second * 100;
        try { Z.ConvertTime(new DateTimeOffset(d), z); }
        catch (ArgumentException e) { result += e.ParamName == "offset" ? 65536 : 0; }
        return result;
    }

    public static int RuleArrayErrors(int x)
    {
        var t = new DateTime(1, 1, 1, 2, 0, 0);
        var a = T.CreateFloatingDateRule(t, 3, 2, DayOfWeek.Sunday);
        var b = T.CreateFloatingDateRule(t, 11, 1, DayOfWeek.Sunday);
        var r = A.CreateAdjustmentRule(new DateTime(2020, 1, 1), new DateTime(2030, 12, 31),
            TimeSpan.FromHours(1), a, b, TimeSpan.FromMinutes(30));
        var z = Z.CreateCustomTimeZone("Custom", TimeSpan.FromHours(-5), "D", "S", "L", new[] { r });
        int result = x;
        var rules = z.GetAdjustmentRules();
        try { result += rules[1].DateStart.Year; }
        catch (IndexOutOfRangeException) { result += 1; }
        try { rules[-1 + (x & 1) * 2] = r; }
        catch (IndexOutOfRangeException) { result += 2; }
        var d = new DateTime(2024, 11, 3, 1, 30, 0);
        var pair = z.GetAmbiguousTimeOffsets(d);
        try { result += pair[2].Hours; }
        catch (IndexOutOfRangeException) { result += 4; }
        try { pair[2] = TimeSpan.Zero; }
        catch (IndexOutOfRangeException) { result += 8; }
        return result;
    }
}
