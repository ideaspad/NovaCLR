#nullable disable
using System;
using Microsoft.VisualBasic;
using Microsoft.VisualBasic.CompilerServices;
using Loop = Microsoft.VisualBasic.CompilerServices.ObjectFlowControl.ForLoopControl;

public static class Component532Cases
{
    private static int Hash(string text)
    {
        if (text == null) return -1;
        int n = 17;
        for (int i = 0; i < text.Length; ++i) n = unchecked(n * 31 + text[i]);
        return n;
    }

    public static int Generic(int x)
    {
        object value = x < 0 ? "1.5" : "18";
        return Conversion.CTypeDynamic<int>(value) + Conversions.ToGenericParameter<int>(value)
            + Hash(Conversion.CTypeDynamic<string>(x)) + (Conversions.ToGenericParameter<bool>(x) ? 7 : 0);
    }

    public static int Change(int x)
    {
        object boxed = x;
        return (int)Conversion.CTypeDynamic(x < 0 ? "-2.5" : "2.5", typeof(int))
            + ((bool)Conversions.ChangeType(boxed, typeof(bool)) ? 17 : 0)
            + Hash((string)Conversions.ChangeType(boxed, typeof(string)))
            + (Conversions.ChangeType(boxed, typeof(object)) == boxed ? 31 : 0);
    }

    public static int ChangeNull(int x)
    {
        return (int)Conversions.ChangeType(null, typeof(int)) + x
            + ((bool)Conversion.CTypeDynamic(null, typeof(bool)) ? 1 : 0)
            + (Conversion.CTypeDynamic(null, typeof(string)) == null ? 2 : 0);
    }

    public static int ChangeBad(int x)
    {
        try { _ = Conversions.ChangeType("abc", typeof(int)); }
        catch (InvalidCastException) { return 12 + x; }
        return -5;
    }

    public static int Sync(int x)
    {
        ObjectFlowControl.CheckForSyncLockOnValueType(null);
        ObjectFlowControl.CheckForSyncLockOnValueType("abc");
        ObjectFlowControl.CheckForSyncLockOnValueType(new object());
        try { ObjectFlowControl.CheckForSyncLockOnValueType(x); }
        catch (ArgumentException) { return 15; }
        return 0;
    }

    public static int NextFloat(int x)
    {
        float n = x & 7;
        return (Loop.ForNextCheckR4(n, 1, x < 0 ? -1 : 1) ? 1 : 0)
            + (Loop.ForNextCheckR4(n, 1, 0) ? 2 : 0)
            + (Loop.ForNextCheckR8(n, 2, x < 0 ? 1 : -1) ? 4 : 0)
            + (Loop.ForNextCheckR8(1, 1, 0) ? 8 : 0);
    }

    public static int NextDecimal(int x)
    {
        decimal n = (x & 3) + 0.75m;
        return (Loop.ForNextCheckDec(n, 1.75m, 0.2m) ? 3 : 0)
            + (Loop.ForNextCheckDec(n, 1.75m, -0.2m) ? 5 : 0)
            + (Loop.ForNextCheckDec(n, 1.75m, 0m) ? 7 : 0);
    }

    public static int IntegralDecimal(int x)
    {
        decimal value = x < 0 ? -12.75m : x == 0 ? 0m : 34.25m;
        return (int)Conversion.Fix(value) + (int)Conversion.Int(value) * 37;
    }

    public static int MidStatement(int x)
    {
        string value = "012345";
        StringType.MidStmtStr(ref value, 1 + (x & 3), 4, "xyz");
        StringType.MidStmtStr(ref value, 5, 9, "ABC");
        return Hash(value);
    }

    public static int MidInvalid(int x)
    {
        string value = "test";
        try { StringType.MidStmtStr(ref value, x < 0 ? 0 : 2, -1, "XY"); }
        catch (ArgumentException) { return Hash(value); }
        return 0;
    }

    public static int RndSeed(int x)
    {
        float n = VBMath.Rnd(x < 0 ? -7 : -1);
        float same = VBMath.Rnd(0);
        return (int)(n * 16777216) + (n == same ? 3 : 0) + (int)(VBMath.Rnd() * 16777216);
    }

    public static int Randomize(int x)
    {
        _ = VBMath.Rnd(-1);
        VBMath.Randomize(x < 0 ? -21.5 : 1234.0);
        return (int)(VBMath.Rnd(1) * 16777216) + (int)(VBMath.Rnd() * 16777216);
    }

    public static int ErrorState(int x)
    {
        var e = Information.Err();
        e.Clear();
        e.Number = x < 0 ? 6 : 9;
        e.Description = "description";
        e.HelpContext = x;
        e.HelpFile = "help";
        e.Source = "source";
        int n = e.Number + Hash(Conversion.ErrorToString()) + Hash(e.Source) + Hash(e.HelpFile)
            + e.HelpContext + Hash(e.Description) + e.Erl + (e == Information.Err() ? 1 : 0);
        ProjectData.ClearProjectError();
        return n + Information.Erl() + e.Number + Hash(e.Description) + (e.GetException() == null ? 7 : 0);
    }

    public static int NullProperties(int x)
    {
        var e = Information.Err();
        e.Clear();
        e.Source = null;
        e.Description = null;
        e.HelpFile = null;
        int n = Hash(e.Source) + Hash(e.Description) + Hash(e.HelpFile) + x;
        e.Clear();
        return n;
    }

    public static int Messages(int x)
    {
        return Hash(Conversion.ErrorToString(x < 0 ? 11 : 13))
            + Hash(Conversion.ErrorToString(x == 0 ? 0 : 9)) + Hash(Conversion.ErrorToString(53))
            + Hash(Conversion.ErrorToString(123)) + Hash(Conversion.ErrorToString(unchecked((int)0x800a0006)));
    }

    public static int ErrorBound(int x)
    {
        try { return Hash(Conversion.ErrorToString(65535)); }
        catch (ArgumentException) { return 23 + x; }
    }

    public static int SetProjectError(int x)
    {
        var error = new InvalidOperationException("problem");
        ProjectData.SetProjectError(error, x);
        var e = Information.Err();
        int n = e.Erl + Information.Erl() + e.Number + Hash(e.Description) + (error == e.GetException() ? 3 : 0);
        ProjectData.SetProjectError(new FormatException("other"));
        n += e.Erl + 31 * e.Number + Hash(Conversion.ErrorToString());
        ProjectData.ClearProjectError();
        return n;
    }

    public static int CreateProjectError(int x)
    {
        ProjectData.ClearProjectError();
        var ex = ProjectData.CreateProjectError(x < 0 ? 11 : 6);
        var e = Information.Err();
        int n = e.Number + Hash(ex.Message) + (e.GetException() == null ? 1 : 0);
        ProjectData.SetProjectError(ex, 71);
        n += Hash(e.Description) + e.Erl + 23 * e.Number;
        e.Clear();
        return n;
    }

    public static int Raise(int x)
    {
        var e = Information.Err();
        e.Clear();
        try { e.Raise(11, "source", "bad value", "help", 17); }
        catch (DivideByZeroException ex)
        {
            int n = e.Number + Hash(ex.Message) + Hash(e.Description) + Hash(e.HelpFile) + e.HelpContext;
            ProjectData.SetProjectError(ex, x);
            n += Information.Erl() + e.Number + Hash(e.Source) + (ex == e.GetException() ? 1 : 0);
            e.Clear();
            return n;
        }
        return 0;
    }

    public static int RaiseDefault(int x)
    {
        var e = Information.Err();
        e.Clear();
        try { e.Raise(13); }
        catch (InvalidCastException ex)
        {
            int n = x + e.Number + Hash(ex.Message) + Hash(e.Description);
            e.Clear();
            return n;
        }
        return 0;
    }

public static int GenericWidths(int x)
    {
        object text = x < 0 ? "17" : "128";
        return Conversions.ToGenericParameter<byte>(text) + (int)Conversion.CTypeDynamic<long>(text)
            + (int)Conversion.CTypeDynamic<float>("2.25") + (int)Conversions.ToGenericParameter<double>("3.5")
            + Conversion.CTypeDynamic<char>("xyz");
    }

    public static int GenericObject(int x)
    {
        object value = x;
        return (Conversions.ToGenericParameter<object>(value) == value ? 1 : 0)
            + (Conversion.CTypeDynamic<object>(null) == null ? 2 : 0)
            + (Conversions.ToGenericParameter<string>(null) == null ? 4 : 0)
            + (Conversions.ToGenericParameter<int>(null) == 0 ? 8 : 0);
    }

    public static int ChangeWide(int x)
    {
        object value = x < 0 ? "123" : "240";
        return (int)(long)Conversions.ChangeType(value, typeof(long))
            + (byte)Conversions.ChangeType(value, typeof(byte))
            + (int)(double)Conversion.CTypeDynamic(value, typeof(double));
    }

    public static int BadObject(int x)
    {
        try { _ = Conversion.CTypeDynamic(new object(), typeof(int)); }
        catch (InvalidCastException) { return x - 13; }
        return 0;
    }

    public static int Identity(int x)
    {
        object n = x;
        return (n == Conversions.ChangeType(n, typeof(int)) ? 7 : 0) +
            (n == Conversion.CTypeDynamic(n, typeof(object)) ? 19 : 0);
    }

    public static int ForLimits(int x)
    {
        double n = x < 0 ? double.NaN : 1;
        return (Loop.ForNextCheckR8(n, 2, double.NaN) ? 1 : 0) + (Loop.ForNextCheckR8(3, n, double.NaN) ? 2 : 0)
            + (Loop.ForNextCheckR4(1, 2, float.PositiveInfinity) ? 4 : 0) + (Loop.ForNextCheckR4(2, 1, -0f) ? 8 : 0);
    }

    public static int ErrorResource(int x)
    {
        int code = x < 0 ? 14 : x > 0 ? 457 : 3;
        var ex = ProjectData.CreateProjectError(code);
        ProjectData.SetProjectError(ex, 9);
        var e = Information.Err();
        int n = e.Number + e.Erl + Hash(e.Description) + Hash(ex.Message);
        e.Clear();
        return n;
    }

    public static int ErrorNumber(int x)
    {
        var e = Information.Err();
        e.Clear();
        try { e.Number = x < 0 ? unchecked((int)0x800A000B) : x; }
        catch (FormatException) { e.Clear(); return -4; }
        int n = e.Number;
        e.Clear();
        return n;
    }

    public static int ClearProject(int x)
    {
        var e = Information.Err();
        ProjectData.SetProjectError(new OverflowException(), x);
        int n = e.Number + Hash(e.Description) + e.Erl;
        ProjectData.SetProjectError(null);
        return n * 17 + e.Number + Hash(e.Description);
    }

    public static int ErrorZero(int x)
    {
        try { _ = ProjectData.CreateProjectError(0); }
        catch (ArgumentException) { return x + 11; }
        return -1;
    }
}
